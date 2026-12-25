// 繁體轉簡體。逐字送出時記住前一個字，用來分辨一字多譯（看著→看着、顯著→显著）。
#pragma once
#include <string>
#include <string_view>

class Simplifier {
public:
    // 格式見 tools/build_simplified.py；資料必須一直有效
    void setTable(std::string_view utf8) { table_ = utf8; }
    // text 為剛送出的繁體文字，回傳簡體。不論要不要轉換都應呼叫，才能記住前文。
    std::u16string convert(const std::u16string& text);
    // 游標移到別處，或中間打了別的東西：前文不再有效
    void forget() { previous_.clear(); }

private:
    std::string_view table_;
    std::u16string previous_;  // 前一個字（繁體）
};
