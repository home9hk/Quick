// 速成輸入引擎：與平台無關，不碰任何 Windows API，方便單獨測試。
#pragma once
#include <memory>
#include <string>
#include <string_view>
#include <vector>

struct Key {
    enum Type { Letter, Digit, Punct, Space, Enter, Back, Esc, PageUp, PageDown, Other };
    Type type;
    char ch = 0;  // Letter: a-z, Digit: 0-9, Punct: 美式鍵盤上的 ASCII 字元
};

class Engine {
public:
    static constexpr int kPageSize = 9;

    // 內建表直接在原文上二分搜尋，不複製也不解析：呼叫者須保證資料一直有效。
    // 碼表每行「碼<TAB>字字字…」、關聯詞表每行「字<TAB>後續字詞 後續字詞…」，
    // 皆為 UTF-8、LF 換行、依位元組排序。
    void setTable(std::string_view utf8) { table_ = utf8; }
    void setPhrases(std::string_view utf8) { phrases_ = utf8; }
    // 自訂字庫：每行「碼 字字字…」，次序不限；排在內建字之後。
    void setUserTable(std::string utf8);

    // Engine 可以便宜地複製；要預先知道按鍵會不會被吃掉，就用副本試一次。
    // 回傳 true 表示按鍵已被吃掉；commit 為要送出的文字（可為空）。
    bool handle(Key key, std::u16string& commit);
    bool pick(int indexOnPage, std::u16string& commit);
    void turnPage(int delta);
    void reset();

    const std::string& code() const { return code_; }
    // 剛送出一個字，候選清單顯示的是可以接在後面的關聯字
    bool associating() const { return assoc_; }
    bool active() const { return assoc_ || !code_.empty(); }
    std::u16string radicals() const { return radicalsOf(code_); }
    static std::u16string radicalsOf(const std::string& code);
    // 反查：這個字的所有速成碼（內建碼表）
    std::vector<std::string> codesFor(const std::u16string& ch) const;
    std::vector<std::u16string> pageItems() const;
    const std::vector<std::u16string>& candidates() const { return cands_; }
    int page() const { return page_; }
    int pageCount() const { return ((int)cands_.size() + kPageSize - 1) / kPageSize; }

    bool spacePages = true;     // 空白鍵：true = 下一頁（傳統速成），false = 選第一個字
    bool fullWidthPunct = true; // 中文模式下輸出全形標點
    bool associate = true;      // 出字後顯示關聯字，Shift+數字選取

private:
    void lookup();
    void takeFirst(std::u16string& commit);
    void suggest(const std::u16string& committed);

    std::string_view table_, phrases_;
    std::shared_ptr<const std::string> user_;
    std::string code_;
    bool assoc_ = false;
    std::vector<std::u16string> cands_;
    int page_ = 0;
};
