#include "engine.h"

#include <algorithm>
#include <cstring>

namespace {

// 從 s[i] 讀一個 UTF-8 字元並前進；格式錯誤時略過一個位元組並回傳空字串。
std::u16string nextChar(std::string_view s, size_t& i) {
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

std::string lastCharUtf8(const std::u16string& s) {
    char32_t c = s.back();
    if (c >= 0xDC00 && c <= 0xDFFF && s.size() > 1) c = 0x10000 + ((s[s.size() - 2] - 0xD800) << 10) + (c - 0xDC00);
    if (c < 0x80) return {(char)c};
    if (c < 0x800) return {(char)(0xC0 | c >> 6), (char)(0x80 | (c & 63))};
    if (c < 0x10000) return {(char)(0xE0 | c >> 12), (char)(0x80 | (c >> 6 & 63)), (char)(0x80 | (c & 63))};
    return {(char)(0xF0 | c >> 18), (char)(0x80 | (c >> 12 & 63)), (char)(0x80 | (c >> 6 & 63)), (char)(0x80 | (c & 63))};
}

// 在依位元組排序的「鍵<TAB>內容」文字中二分搜尋，回傳內容；找不到回傳空字串。
std::string_view findLine(std::string_view text, std::string_view key) {
    size_t lo = 0, hi = text.size();
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        size_t begin = mid;
        while (begin > lo && text[begin - 1] != '\n') --begin;
        size_t end = std::min(text.find('\n', mid), text.size());
        std::string_view line = text.substr(begin, end - begin);
        size_t tab = std::min(line.find('\t'), line.size());
        int c = line.substr(0, tab).compare(key);
        if (c == 0) return tab < line.size() ? line.substr(tab + 1) : std::string_view();
        if (c < 0) lo = std::min(end + 1, hi);
        else hi = begin;
    }
    return {};
}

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
    std::string_view line = findLine(phrases_, lastCharUtf8(s));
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
            return composing;  // 組字中不讓方向鍵等移走游標
    }
    return false;
}
