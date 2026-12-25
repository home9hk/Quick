// 選字表視窗：只負責畫面與滑鼠，不認識 TSF。永不取得焦點。
#pragma once
#include <windows.h>

#include <string>
#include <vector>

struct Settings {
    // 大小與位置以 96 DPI 為單位，不同縮放比例的程式才能共用
    struct Size { int w, h; } size[2];  // [0] 雙直排、[1] 單直排
    int single, dark, associate, spacePages, punct, shiftToggle;
    int simplified;  // 輸出簡體字；選字表仍是繁體
    int x, y;  // 程式沒有提供文字位置時用的固定位置；kNoPos = 未設定

    static constexpr int kNoPos = -100000;
    Settings();
    void load();
    void save() const;
    void resetUi();
};

struct Theme { COLORREF bg, head, headText, text, num, hover, line; };
const Theme& themeFor(const Settings& s);
int dpiFor(HWND w);
HFONT makeFont(int size);

struct CandidateView {
    std::u16string title;
    std::vector<std::u16string> items;
    int page = 0, pageCount = 0;
    bool associating = false;
};

class CandidateHost {
public:
    virtual void onPick(int indexOnPage) = 0;
    virtual void onTurnPage(int delta) = 0;
    virtual void onMenu(POINT screen) = 0;
};

class CandidateWindow {
public:
    CandidateWindow(CandidateHost& host, Settings& settings) : host_(host), cfg_(settings) {}
    ~CandidateWindow() { destroy(); }
    // text：輸入中文字的螢幕範圍，選字表會貼着它但不遮住；nullptr = 程式沒有提供
    void show(HWND owner, const CandidateView& view, const RECT* text);
    void hide();
    void destroy();
    HWND hwnd() const { return hwnd_; }
    static void unregisterClass();

private:
    struct Layout;
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);
    int px(int v) const { return MulDiv(v, dpi_, 96); }
    int unpx(int v) const { return MulDiv(v, 96, dpi_); }
    Layout layout(int w, int h) const;
    int cellAt(POINT p) const;
    int edgesAt(POINT p) const;
    void paint(HDC dc, int w, int h) const;
    void place();
    void drag();
    void endDrag();

    CandidateHost& host_;
    Settings& cfg_;
    CandidateView view_;
    HWND hwnd_ = nullptr, owner_ = nullptr;
    int dpi_ = 96;
    RECT text_ = {};
    bool hasText_ = false;
    int edges_ = 0, hover_ = -1;
    bool pressed_ = false, moving_ = false;
    POINT down_ = {};
    RECT start_ = {};
};
