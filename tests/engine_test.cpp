#include "../src/engine.h"

#include <cstdio>
#include <fstream>
#include <iterator>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { ++failures; printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)

static Key toKey(char c) {
    if (c >= 'a' && c <= 'z') return {Key::Letter, c};
    if (c >= '0' && c <= '9') return {Key::Digit, c};
    if (c == ' ') return {Key::Space};
    if (c == '\b') return {Key::Back};
    if (c == '\x1b') return {Key::Esc};
    if (c == '\n') return {Key::Enter};
    return {Key::Punct, c};
}

static std::u16string type(Engine& e, const char* keys) {
    std::u16string out;
    for (; *keys; ++keys) {
        std::u16string commit;
        e.handle(toKey(*keys), commit);
        out += commit;
    }
    return out;
}

static std::string slurp(const char* path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

static std::u16string item(const Engine& e, size_t i) {
    auto v = e.pageItems();
    return i < v.size() ? v[i] : std::u16string();
}

int main(int, char** argv) {
    std::string table = slurp(argv[1]);
    Engine e;
    e.loadTable(table);

    CHECK(type(e, "of2") == u"你");
    CHECK(type(e, "ab1") == u"明");
    CHECK(type(e, "a1") == u"日");
    CHECK(type(e, "a ") == u"日");           // 只有一頁：空白 = 第一個字
    CHECK(e.code().empty());

    // 傳統模式空白鍵翻頁，到尾頁後繞回第一頁
    type(e, "hi ");
    CHECK(e.page() == 1);
    CHECK(type(e, "1") == u"待");
    type(e, "hi-");
    CHECK(e.page() == e.pageCount() - 1);
    type(e, "=");
    CHECK(e.page() == 0);
    CHECK(e.radicals() == u"竹戈");
    type(e, "\x1b");
    CHECK(e.code().empty());

    e.spacePages = false;
    CHECK(type(e, "hi ") == u"凡");
    e.spacePages = true;

    CHECK(type(e, "abar1") == u"明昭");       // 連打自動送出首字
    CHECK(type(e, "ab,") == u"明，");
    CHECK(type(e, "?") == u"？");
    CHECK(type(e, "ab\br1") == u"昭");
    CHECK(type(e, "ab\n").empty());

    e.fullWidthPunct = false;
    CHECK(type(e, "ab,") == u"明,");
    std::u16string out;
    CHECK(!e.handle(toKey(','), out) && out.empty());
    // 沒有輸入碼時一律放行
    for (char c : {' ', '\b', '\n', '\x1b', '5', '-'}) CHECK(!e.handle(toKey(c), out));

    // 超出候選範圍的數字、0、無字的碼：吃掉但不出字也不當機
    CHECK(type(e, "ab  0").empty());
    e.reset();
    CHECK(type(e, "a9").empty() && e.code() == "a");
    e.reset();
    CHECK(type(e, "xz1 ").empty());
    CHECK(e.code().empty());

    // 自訂字庫：BOM、CRLF、註解、增補平面字
    e.loadTable("\xEF\xBB\xBFxz \xF0\xA0\xAE\xB7\xE6\x98\x8E\r\n# note\r\nabc x\r\nxw");
    CHECK(type(e, "xz1") == u"𠮷");
    CHECK(type(e, "xz2") == u"明");

    // 關聯字
    Engine a;
    a.loadTable(table);
    CHECK(type(a, "ha") == u"" && a.active());
    a.reset();
    a.loadPhrases(slurp(argv[2]));
    CHECK(type(a, "of2") == u"你" && a.associating() && a.code().empty());
    Engine b;
    b.loadTable(table);
    b.loadPhrases("\xE6\x98\x8E\t\xE6\x97\xA5 \xE6\x97\xA5\xE6\x98\x8E \xF0\xA0\xAE\xB7\n");
    CHECK(type(b, "ab1") == u"明" && b.pageItems().size() == 3);
    CHECK(item(b, 1) == u"日明" && item(b, 2) == u"𠮷");
    CHECK(type(b, "@") == u"日明" && b.associating());   // 選詞後以最後一字繼續關聯
    CHECK(type(b, "!") == u"日" && !b.active());        // 「日」沒有關聯字
    type(b, "ab1");
    CHECK(!b.handle(toKey('1'), out) && !b.active());    // 普通數字照常輸入並關閉關聯字表
    type(b, "ab1");
    CHECK(!b.handle(toKey(' '), out) && !b.active());
    type(b, "ab1");
    CHECK(!b.handle(toKey('\b'), out) && !b.active());
    type(b, "ab1");
    CHECK(b.handle(toKey('\x1b'), out) && !b.active());
    type(b, "ab1");
    CHECK(type(b, "of2") == u"你" && !b.active());
    CHECK(type(b, "abof") == u"明" && !b.associating() && b.code() == "of");
    b.reset();
    CHECK(type(b, "ab,") == u"明，" && !b.active());
    CHECK(type(b, "ab1&") == u"明" && !b.active());      // 超出範圍：當一般按鍵
    CHECK(type(b, "!") == u"！");
    b.associate = false;
    CHECK(type(b, "ab1") == u"明" && !b.active());

    puts(failures ? "FAILED" : "all engine tests passed");
    return failures != 0;
}
