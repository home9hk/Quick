// UTF-8／UTF-16 轉換與內建表的搜尋。
#pragma once
#include <algorithm>
#include <string>
#include <string_view>

// 從 s[i] 讀一個 UTF-8 字元並前進；格式錯誤時略過一個位元組並回傳空字串。
inline std::u16string nextChar(std::string_view s, size_t& i) {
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

// 結束於 end 的那個字元從哪裡開始（處理代理對）。end 必須大於 0。
inline size_t charStart(const std::u16string& s, size_t end) {
    return end > 1 && s[end - 1] >= 0xDC00 && s[end - 1] <= 0xDFFF ? end - 2 : end - 1;
}

inline std::string toUtf8(const std::u16string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        char32_t c = s[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < s.size()) c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00);
        if (c < 0x80) { out += (char)c; continue; }
        if (c < 0x800) out += (char)(0xC0 | c >> 6);
        else {
            if (c < 0x10000) out += (char)(0xE0 | c >> 12);
            else { out += (char)(0xF0 | c >> 18); out += (char)(0x80 | (c >> 12 & 63)); }
            out += (char)(0x80 | (c >> 6 & 63));
        }
        out += (char)(0x80 | (c & 63));
    }
    return out;
}

inline std::u16string fromUtf8(std::string_view s) {
    std::u16string out;
    for (size_t i = 0; i < s.size();) out += nextChar(s, i);
    return out;
}

// 在依位元組排序的「鍵<TAB>內容」文字中二分搜尋，回傳內容；找不到回傳空字串。
inline std::string_view findLine(std::string_view text, std::string_view key) {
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
