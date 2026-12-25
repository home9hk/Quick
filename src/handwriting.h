// 手寫辨識：與平台無關、完全離線。不要求筆順或筆劃數正確，連筆也可以。
#pragma once
#include <cstdint>
#include <string_view>
#include <vector>

struct InkPoint { float x, y; };
typedef std::vector<InkPoint> InkStroke;

class Handwriting {
public:
    // data 為 tools/build_strokes.py 產生的內容，必須一直有效。格式不對時回傳 false。
    bool load(std::string_view data);
    bool loaded() const { return !entries_.empty(); }
    // 依相似程度排列，最多 limit 個不同的字
    std::vector<char32_t> recognize(const std::vector<InkStroke>& ink, size_t limit) const;

private:
    struct Entry { char32_t ch; const uint8_t* strokes; int count; };
    std::vector<Entry> entries_;
    std::vector<int8_t> features_;
};
