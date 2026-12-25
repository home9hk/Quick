#include "engine.h"

#include <algorithm>
#include <cstring>

namespace {

// 從 s[i] 讀一個 UTF-8 字元並前進；格式錯誤時略過一個位元組並回傳空字串。
std::u16string nextChar(const std::string& s, size_t& i) {
    unsigned char c = s[i];
    int len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
    if (!len || i + len > s.size()) { ++i; return {}; }
    char32_t cp = len == 1 ? c : c & (0xFF >> (len + 1));
    for (int k = 1; k < len; ++k) {
        unsigned char t = s[i + k];
        if ((t & 0xC0) != 0x80) { ++i; return {}; }
        cp = (cp << 6) | (t & 0x3F);
    }
    i += len;
    if (cp > 0x10FFFF) return {};
    if (cp < 0x10000) return std::u16string(1, (char16_t)cp);
    cp -= 0x10000;
    return {(char16_t)(0xD800 + (cp >> 10)), (char16_t)(0xDC00 + (cp & 0x3FF))};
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

void Engine::loadTable(const std::string& s) {
    size_t i = s.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;  // 記事本會加 BOM
    while (i < s.size()) {
        size_t end = std::min(s.find('\n', i), s.size());
        std::string code;
        while (i < end && isalpha((unsigned char)s[i])) code += (char)tolower(s[i++]);
        bool separated = i < end && (s[i] == ' ' || s[i] == '\t');
        if (separated && (code.size() == 1 || code.size() == 2)) {
            auto& list = table_[code];
            while (i < end) {
                auto ch = nextChar(s, i);
                if (ch.empty() || ch[0] <= u' ') continue;
                if (std::find(list.begin(), list.end(), ch) == list.end()) list.push_back(ch);
            }
        }
        i = end + 1;
    }
}

void Engine::loadPhrases(const std::string& s) {
    size_t i = 0;
    while (i < s.size()) {
        size_t end = std::min(s.find('\n', i), s.size());
        auto& list = phrases_[nextChar(s, i)];
        std::u16string word;
        while (i < end) {
            auto ch = nextChar(s, i);
            if (!ch.empty() && ch[0] > u' ') { word += ch; continue; }
            if (!word.empty()) list.push_back(std::move(word));
            word.clear();
        }
        if (!word.empty()) list.push_back(std::move(word));
        i = end + 1;
    }
}

// 依剛送出文字的最後一個字找關聯字；沒有就維持清空狀態。
void Engine::suggest(const std::u16string& s) {
    if (!associate || s.empty()) return;
    bool pair = s.size() > 1 && s.back() >= 0xDC00 && s.back() <= 0xDFFF;
    auto it = phrases_.find(s.substr(s.size() - (pair ? 2 : 1)));
    if (it == phrases_.end()) return;
    cands_ = it->second;
    assoc_ = true;
}

void Engine::reset() {
    assoc_ = false;
    code_.clear();
    cands_.clear();
    page_ = 0;
}

void Engine::lookup() {
    page_ = 0;
    auto it = table_.find(code_);
    cands_ = it == table_.end() ? std::vector<std::u16string>() : it->second;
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

std::u16string Engine::radicals() const {
    std::u16string r;
    for (char c : code_) r += kRadicals[c - 'a'];
    return r;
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
            reset();
            return false;
    }
    return false;
}
