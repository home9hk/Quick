#include "../src/engine.h"
#include "../src/handwriting.h"
#include "../src/simplify.h"
#include "../src/text.h"
#include "../src/placement.h"

#include <algorithm>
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
    e.setTable(table);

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
    e.setUserTable("\xEF\xBB\xBFxz \xF0\xA0\xAE\xB7\xE6\x98\x8E\r\n# note\r\nabc x\r\nxw");
    CHECK(type(e, "xz1") == u"𠮷");
    CHECK(type(e, "xz2") == u"明");

    // 關聯字
    Engine a;
    a.setTable(table);
    CHECK(type(a, "ha") == u"" && a.active());
    a.reset();
    std::string phrases = slurp(argv[2]);
    a.setPhrases(phrases);
    CHECK(type(a, "of2") == u"你" && a.associating() && a.code().empty());
    Engine b;
    b.setTable(table);
    b.setPhrases("\xE6\x98\x8E\t\xE6\x97\xA5 \xE6\x97\xA5\xE6\x98\x8E \xF0\xA0\xAE\xB7\n");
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

    // 每一個碼、每一個字都要能用二分搜尋找到（資料若未排序會在這裡露餡）
    size_t lines = 0;
    for (size_t i = 0; i < table.size(); ++lines) {
        size_t tab = table.find('\t', i), end = table.find('\n', i);
        Engine c = a;
        for (char k : table.substr(i, tab - i)) c.handle(toKey(k), out);
        CHECK(!c.candidates().empty());
        i = end + 1;
    }
    CHECK(lines > 600);
    // 試鍵用的副本不影響原本的狀態
    a.reset();
    type(a, "a");
    Engine probe = a;
    probe.handle(toKey('b'), out);
    CHECK(a.code() == "a" && probe.code() == "ab");
    CHECK(a.handle({Key::Other}, out) && a.code() == "a");
    a.reset();
    CHECK(!a.handle({Key::Other}, out));

    // 定位：無論文字在畫面哪裡、選字表多大，都不能蓋住文字，也不能跑出畫面
    const Box screen = {-1920, 0, 0, 1080};
    for (int w : {120, 300, 700})
        for (int h : {135, 430, 700})
            for (int x = -1920; x < 0; x += 37)
                for (int y = 0; y < 1060; y += 29) {
                    Box text = {x, y, x + 40, y + 20};
                    Pos p = placeBeside(text, w, h, screen, 4);
                    Box win = {p.x, p.y, p.x + w, p.y + h};
                    CHECK(win.left >= screen.left && win.right <= screen.right && win.top >= screen.top && win.bottom <= screen.bottom);
                    CHECK(win.right <= text.left || win.left >= std::min(text.right, screen.right) || win.bottom <= text.top || win.top >= text.bottom);
                }
    Pos below = placeBeside({-1000, 100, -960, 120}, 180, 270, screen, 4);
    CHECK(below.x == -1000 && below.y == 124);          // 平常貼在文字下方
    Pos above = placeBeside({-1000, 1000, -960, 1020}, 180, 270, screen, 4);
    CHECK(above.x == -1000 && above.y == 1000 - 4 - 270);  // 下方不夠就改到上方

    // 簡體輸出
    const std::string pairs = slurp(argv[3]);
    auto simple = [&](std::vector<std::u16string> commits) {
        Simplifier s;
        s.setTable(pairs);
        std::u16string r;
        for (auto& c : commits) r += s.convert(c);
        return r;
    };
    CHECK(simple({u"繁", u"體", u"轉", u"換"}) == u"繁体转换");
    CHECK(simple({u"裏", u"裡", u"衞", u"衛", u"說", u"説", u"臺", u"滙"}) == u"里里卫卫说说台汇");
    CHECK(simple({u"你", u"嗰", u"啲", u"，", u"abc"}) == u"你嗰啲，abc");  // 沒有通用簡體的字保留
    CHECK(simple({u"看", u"著"}) == u"看着" && simple({u"顯", u"著"}) == u"显著" && simple({u"著", u"名"}) == u"著名");
    CHECK(simple({u"藉", u"口"}) == u"借口" && simple({u"慰", u"藉"}) == u"慰藉");
    CHECK(simple({u"餅", u"乾"}) == u"饼干" && simple({u"乾隆"}) == u"乾隆" && simple({u"回", u"覆"}) == u"回复");
    size_t keys = 0;
    for (size_t i = 0; i < pairs.size(); ++keys) {  // 每一列都要搜尋得到
        size_t tab = pairs.find('\t', i), end = pairs.find('\n', i);
        std::string key = pairs.substr(i, tab - i), prev;
        if (size_t p = key.find('<'); p != std::string::npos) { prev = key.substr(0, p); key = key.substr(p + 1); }
        Simplifier s;
        s.setTable(pairs);
        s.convert(fromUtf8(prev));
        CHECK(toUtf8(s.convert(fromUtf8(key))) == pairs.substr(tab + 1, end - tab - 1));
        i = end + 1;
    }
    CHECK(keys > 3000);

    // 反查速成碼
    e.setTable(table);
    CHECK(e.codesFor(u"明") == std::vector<std::string>{"ab"} && Engine::radicalsOf("ab") == u"日月");
    CHECK(e.codesFor(u"日") == std::vector<std::string>{"a"} && e.codesFor(u"x").empty() && e.codesFor(u"").empty());
    CHECK(e.codesFor(u"咗").size() == 1);

    // 手寫辨識：座標是手寫的大概位置
    const std::string shapes = slurp(argv[4]);
    Handwriting hw;
    CHECK(hw.recognize({{{0, 0}, {9, 9}}}, 8).empty());  // 未載入
    CHECK(!hw.load("abcd") && !hw.load("") && !hw.load(shapes.substr(0, 1000)) && !hw.loaded());
    CHECK(hw.load(shapes));
    auto sees = [&](std::vector<InkStroke> ink, char32_t want, size_t within) {
        auto r = hw.recognize(ink, 8);
        auto at = std::find(r.begin(), r.end(), want);
        return r.size() == 8 && at < r.begin() + within;
    };
    std::vector<InkStroke> ming = {{{20, 40}, {22, 120}}, {{20, 42}, {70, 38}, {68, 118}}, {{24, 78}, {66, 76}}, {{24, 116}, {68, 114}},
        {{110, 25}, {108, 100}, {90, 150}}, {{110, 27}, {170, 25}, {168, 145}, {150, 138}}, {{112, 60}, {166, 58}}, {{110, 95}, {166, 92}}};
    CHECK(sees(ming, U'明', 1));
    std::swap(ming[0], ming[6]);
    std::swap(ming[2], ming[5]);
    CHECK(sees(ming, U'明', 3));                                      // 筆順錯亂
    CHECK(sees({{{10, 50}, {190, 46}}}, U'一', 3));
    CHECK(sees({{{100, 10}, {60, 110}, {10, 180}}, {{95, 60}, {140, 130}, {195, 180}}}, U'人', 3));
    CHECK(sees({{{100, 10}}, {{50, 50}}}, U'\0', 0) == false && hw.recognize({{}, {}}, 8).empty());  // 只有點、空筆劃都不可出錯

    puts(failures ? "FAILED" : "all engine tests passed");
    return failures != 0;
}
