#include "engine.h"

#include <algorithm>
#include <cstring>

#include "text.h"

namespace {

void addChars(std::string_view s, std::vector<std::u16string>& out) {
    for (size_t i = 0; i < s.size();) {
        auto ch = nextChar(s, i);
        // U+3000 全形空格是正常的候選字
        if (!ch.empty() && ch[0] > u' ' && std::find(out.begin(), out.end(), ch) == out.end()) out.push_back(ch);
    }
}

const char16_t* fullWidth(char c) {
    switch (c) {
        case ',': return u"，";
        case '.': return u"。";
        case '?': return u"？";
        case '!': return u"！";
        case ':': return u"：";
        case ';': return u"；";
        case '(': return u"（";
        case ')': return u"）";
        case '[': return u"「";
        case ']': return u"」";
        case '{': return u"『";
        case '}': return u"』";
        case '<': return u"《";
        case '>': return u"》";
        case '\'':
        case '\\': return u"、";
    }
    return nullptr;
}

const char16_t kRadicals[] = u"日月金木水火土竹戈十大中一弓人心手口尸廿山女田難卜符";

}  // namespace

void Engine::setUserTable(std::string s) {
    user_ = std::make_shared<const std::string>(std::move(s));
}

// 依剛送出文字的最後一個字找關聯字；沒有就維持清空狀態。
void Engine::suggest(const std::u16string& s) {
    if (!associate || s.empty()) return;
    std::string_view line = findLine(phrases_, toUtf8(s.substr(charStart(s, s.size()))));
    std::u16string word;
    for (size_t i = 0; i < line.size();) {
        auto ch = nextChar(line, i);
        if (!ch.empty() && ch[0] > u' ') { word += ch; continue; }
        if (!word.empty()) cands_.push_back(std::move(word));
        word.clear();
    }
    if (!word.empty()) cands_.push_back(std::move(word));
    assoc_ = !cands_.empty();
}

void Engine::reset() {
    assoc_ = false;
    code_.clear();
    cands_.clear();
    page_ = 0;
}

void Engine::lookup() {
    page_ = 0;
    cands_.clear();
    if (code_.empty()) return;
    addChars(findLine(table_, code_), cands_);
    if (!user_) return;
    std::string_view s = *user_;
    size_t i = s.substr(0, 3) == "\xEF\xBB\xBF" ? 3 : 0;  // 記事本會加 BOM
    while (i < s.size()) {
        size_t end = std::min(s.find('\n', i), s.size());
        std::string_view line = s.substr(i, end - i);
        i = end + 1;
        size_t n = 0;
        while (n < line.size() && n < code_.size() && (line[n] | 0x20) == code_[n]) ++n;
        if (n == code_.size() && n < line.size() && (line[n] == ' ' || line[n] == '\t'))
            addChars(line.substr(n), cands_);
    }
}

void Engine::takeFirst(std::u16string& commit) {
    if (!pick(0, commit)) reset();
}

bool Engine::pick(int i, std::u16string& commit) {
    size_t n = (size_t)page_ * kPageSize + i;
    if (i < 0 || i >= kPageSize || n >= cands_.size()) return false;
    const std::u16string text = cands_[n];
    commit += text;
    reset();
    suggest(text);
    return true;
}

void Engine::turnPage(int delta) {
    int n = pageCount();
    if (n) page_ = ((page_ + delta) % n + n) % n;
}

std::u16string Engine::radicalsOf(const std::string& code) {
    std::u16string r;
    for (char c : code) r += kRadicals[c - 'a'];
    return r;
}

std::vector<std::string> Engine::codesFor(const std::u16string& ch) const {
    std::vector<std::string> codes;
    const std::string key = toUtf8(ch);
    for (size_t i = 0; !key.empty() && (i = table_.find(key, i)) != std::string_view::npos;) {
        const size_t line = i ? table_.rfind('\n', i) + 1 : 0;  // npos + 1 = 0
        const size_t tab = table_.find('\t', line);
        if (tab < i) codes.emplace_back(table_.substr(line, tab - line));
        i = std::min(table_.find('\n', i), table_.size());
    }
    return codes;
}

std::vector<std::u16string> Engine::pageItems() const {
    size_t a = std::min((size_t)page_ * kPageSize, cands_.size());
    size_t b = std::min(a + kPageSize, cands_.size());
    return {cands_.begin() + a, cands_.begin() + b};
}

bool Engine::handle(Key key, std::u16string& commit) {
    if (assoc_) {
        // 與原版相同：Shift+數字選關聯字，其餘按鍵關閉關聯字表後照常處理
        static const char kShiftDigits[] = "!@#$%^&*(";
        const char* d = key.type == Key::Punct ? strchr(kShiftDigits, key.ch) : nullptr;
        if (d && pick((int)(d - kShiftDigits), commit)) return true;
        if ((key.type == Key::PageUp || key.type == Key::PageDown) && pageCount() > 1) {
            turnPage(key.type == Key::PageUp ? -1 : 1);
            return true;
        }
        reset();
        if (key.type == Key::Esc) return true;
    }
    const bool composing = !code_.empty();
    switch (key.type) {
        case Key::Letter:
            // 已有兩碼又打下一個字：自動送出第一個候選字，接著打
            if (code_.size() == 2) { takeFirst(commit); reset(); }
            code_ += key.ch;
            lookup();
            return true;
        case Key::Digit:
            if (!composing) return false;
            pick(key.ch - '1', commit);
            return true;
        case Key::Space:
            if (!composing) return false;
            if (spacePages && pageCount() > 1) turnPage(1);
            else takeFirst(commit);
            return true;
        case Key::Back:
            if (!composing) return false;
            code_.pop_back();
            lookup();
            return true;
        case Key::Enter:
        case Key::Esc:
            if (!composing) return false;
            reset();
            return true;
        case Key::PageUp:
        case Key::PageDown:
            if (!composing) return false;
            turnPage(key.type == Key::PageUp ? -1 : 1);
            return true;
        case Key::Punct: {
            if (composing && (key.ch == '-' || key.ch == '=')) {
                turnPage(key.ch == '-' ? -1 : 1);
                return true;
            }
            const char16_t* fw = fullWidthPunct ? fullWidth(key.ch) : nullptr;
            if (composing) { takeFirst(commit); reset(); }
            if (fw) commit += fw;
            else if (!commit.empty()) commit += (char16_t)key.ch;  // 一併送出以保持次序
            return !commit.empty();
        }
        case Key::Other:
            return composing;  // 組字中不讓方向鍵等移走游標
    }
    return false;
}
