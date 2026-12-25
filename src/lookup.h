// 手寫查碼方框：用滑鼠寫字，列出相似的字和速成碼。永不取得焦點，所以不影響正在輸入的程式。
#pragma once
#include <windows.h>

#include <string>
#include <vector>

#include "handwriting.h"
#include "ui.h"

class Engine;

class LookupWindow {
public:
    LookupWindow(const Engine& engine, const Settings& settings) : engine_(engine), cfg_(settings) {}
    ~LookupWindow() { destroy(); }
    // text：輸入位置的螢幕範圍。方框會避開它，也盡量避開其下的選字表；nullptr = 不知道
    void open(HWND owner, const RECT* text);
    void close();
    void destroy();
    void refresh() { if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }
    bool visible() const { return hwnd_ && IsWindowVisible(hwnd_); }
    static void unregisterClass();

private:
    enum Hit { None, Canvas, Undo, Clear, Close, Title };
    struct Row { std::u16string ch, radicals; std::wstring letters; };
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);
    int px(int v) const { return MulDiv(v, dpi_, 96); }
    RECT area(Hit part) const;
    Hit hitTest(POINT p) const;
    void addPoint(POINT p);
    void loadData();
    void recognize();
    void paint(HDC dc, int w, int h) const;

    const Engine& engine_;
    const Settings& cfg_;
    HWND hwnd_ = nullptr, owner_ = nullptr;
    int dpi_ = 96;
    Handwriting data_;
    const void* view_ = nullptr;  // 對映到記憶體的筆劃資料
    bool missing_ = false;
    std::vector<InkStroke> ink_;
    std::vector<Row> rows_;
    Hit pressed_ = None;
    POINT grab_ = {};
};
