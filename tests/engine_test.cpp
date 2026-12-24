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
    for (; *keys; ++keys) e.handle(toKey(*keys), out);
    return out;
}

int main(int, char** argv) {
    std::ifstream f(argv[1], std::ios::binary);
    std::string table((std::istreambuf_iterator<char>(f)), {});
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

    puts(failures ? "FAILED" : "all engine tests passed");
    return failures != 0;
}
