// 速成輸入引擎：與平台無關，不碰任何 Windows API，方便單獨測試。
#pragma once
#include <map>
#include <string>
#include <vector>

struct Key {
    enum Type { Letter, Digit, Punct, Space, Enter, Back, Esc, PageUp, PageDown, Other };
    Type type;
    char ch = 0;  // Letter: a-z, Digit: 0-9, Punct: 美式鍵盤上的 ASCII 字元
};

class Engine {
public:
    static constexpr int kPageSize = 9;

    // 每行「碼<空白>字字字…」，UTF-8。後載入的字排在既有的字之後。
    void loadTable(const std::string& utf8);
    void clearTable() { table_.clear(); reset(); }

    // 回傳 true 表示按鍵已被吃掉；commit 為要送出的文字（可為空）。
    bool handle(Key key, std::u16string& commit);
    bool pick(int indexOnPage, std::u16string& commit);
    void turnPage(int delta);
    void reset();

    const std::string& code() const { return code_; }
    std::u16string radicals() const;
    std::vector<std::u16string> pageItems() const;
    int page() const { return page_; }
    int pageCount() const { return ((int)cands_.size() + kPageSize - 1) / kPageSize; }

    bool spacePages = true;     // 空白鍵：true = 下一頁（傳統速成），false = 選第一個字
    bool fullWidthPunct = true; // 中文模式下輸出全形標點

private:
    void lookup();
    void takeFirst(std::u16string& commit);

    std::map<std::string, std::vector<std::u16string>> table_;
    std::string code_;
    std::vector<std::u16string> cands_;
    int page_ = 0;
};
