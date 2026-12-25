#include "lookup.h"

#include <windowsx.h>

#include <algorithm>

#include "engine.h"
#include "globals.h"
#include "placement.h"
#include "text.h"

namespace {

const wchar_t kClass[] = L"QuickIME.Lookup";
constexpr UINT kLoad = WM_APP + 1;
// 96 DPI 下的版面
constexpr int kWidth = 468, kHeight = 340, kTitle = 28, kPad = 8, kCanvas = 256, kRows = 8;

const wchar_t* wide(const std::u16string& s) { return reinterpret_cast<const wchar_t*>(s.c_str()); }

std::u16string fromCodePoint(char32_t c) {
    if (c < 0x10000) return std::u16string(1, (char16_t)c);
    c -= 0x10000;
    return {(char16_t)(0xD800 + (c >> 10)), (char16_t)(0xDC00 + (c & 0x3FF))};
}

}  // namespace

void LookupWindow::open(HWND owner, const RECT* text) {
    if (hwnd_ && owner != owner_) destroy();
    if (!hwnd_) {
        WNDCLASSW c = {};
        c.lpfnWndProc = wndProc;
        c.hInstance = g_dll;
        c.lpszClassName = kClass;
        RegisterClassW(&c);
        owner_ = owner;
        hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, kClass, L"", WS_POPUP, 0, 0, 10, 10,
                                owner, nullptr, g_dll, this);
        if (!hwnd_) return;
    }
    dpi_ = dpiFor(owner_ ? owner_ : hwnd_);
    ink_.clear();
    recognize();

    const int w = px(kWidth), h = px(kHeight), gap = px(4);
    MONITORINFO m = {};
    m.cbSize = sizeof m;
    GetMonitorInfoW(text ? MonitorFromRect(text, MONITOR_DEFAULTTONEAREST)
                         : MonitorFromWindow(owner_ ? owner_ : GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &m);
    const RECT& r = m.rcWork;
    const Box screen = {r.left, r.top, r.right, r.bottom};
    Pos p = {(r.left + r.right - w) / 2, (r.top + r.bottom - h) / 2};
    if (text) {
        // 查到碼之後就會接着打字，所以連選字表的位置也預先避開
        const Settings::Size& s = cfg_.size[cfg_.single];
        Box used = {text->left, text->top, text->right, text->bottom};
        const Pos c = placeBeside(used, px(s.w), px(s.h), screen, gap);
        used = {std::min(used.left, c.x), std::min(used.top, c.y), std::max(used.right, c.x + px(s.w)), std::max(used.bottom, c.y + px(s.h))};
        p = placeBeside(used, w, h, screen, gap);
        const Box box = {p.x, p.y, p.x + w, p.y + h}, t = {text->left, text->top, text->right, text->bottom};
        if (box.left < t.right && t.left < box.right && box.top < t.bottom && t.top < box.bottom)
            p = placeBeside(t, w, h, screen, gap);  // 畫面太小，兩者不能兼顧時，至少不遮住文字
    }
    SetWindowPos(hwnd_, HWND_TOPMOST, p.x, p.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(hwnd_, nullptr, FALSE);
    if (!data_.loaded()) PostMessageW(hwnd_, kLoad, 0, 0);  // 先顯示方框再載入
}

void LookupWindow::close() {
    if (!hwnd_) return;
    if (pressed_) ReleaseCapture();
    ShowWindow(hwnd_, SW_HIDE);
}

void LookupWindow::destroy() {
    if (hwnd_) DestroyWindow(hwnd_);
    data_ = Handwriting();
    if (view_) UnmapViewOfFile(view_);
    view_ = nullptr;
}

void LookupWindow::unregisterClass() { UnregisterClassW(kClass, g_dll); }

// 資料放在 DLL 旁邊的獨立檔案，不查碼的程式就不必負擔它
void LookupWindow::loadData() {
    if (data_.loaded()) return;
    wchar_t path[MAX_PATH + 20];
    const DWORD n = GetModuleFileNameW(g_dll, path, MAX_PATH);
    wchar_t* name = path + n;
    while (name > path && name[-1] != L'\\') --name;
    lstrcpyW(name, L"handwriting.dat");
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        const DWORD size = GetFileSize(f, nullptr);
        HANDLE map = CreateFileMappingW(f, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (map) {
            if (!view_) view_ = MapViewOfFile(map, FILE_MAP_READ, 0, 0, 0);
            CloseHandle(map);
        }
        CloseHandle(f);
        if (view_) data_.load({(const char*)view_, size});
    }
    missing_ = !data_.loaded();
}

void LookupWindow::recognize() {
    rows_.clear();
    std::wstring summary = L"手寫查碼";
    if (!ink_.empty()) {
        loadData();
        for (char32_t c : data_.recognize(ink_, kRows)) {
            Row row;
            row.ch = fromCodePoint(c);
            int shown = 0;
            for (auto& code : engine_.codesFor(row.ch)) {
                if (++shown > 2) break;  // 極少數字有多個碼，列出兩個便夠
                if (shown > 1) { row.radicals += u"／"; row.letters += L" / "; }
                row.radicals += Engine::radicalsOf(code);
                for (char k : code) row.letters += (wchar_t)(k - 'a' + 'A');
            }
            summary += L"|" + std::wstring(wide(row.ch)) + L" " + wide(row.radicals) + L" " + row.letters;
            rows_.push_back(std::move(row));
        }
    }
    if (hwnd_) {
        SetWindowTextW(hwnd_, summary.c_str());  // 供螢幕閱讀器及測試使用
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

// ---------------------------------------------------------------- 版面與繪圖

RECT LookupWindow::area(Hit part) const {
    const int top = kTitle + kPad, buttons = top + kCanvas + kPad;
    switch (part) {
        case Title: return {0, 0, px(kWidth), px(kTitle)};
        case Close: return {px(kWidth - 36), 0, px(kWidth), px(kTitle)};
        case Canvas: return {px(kPad), px(top), px(kPad + kCanvas), px(top + kCanvas)};
        case Undo: return {px(kPad), px(buttons), px(kPad + 124), px(buttons + 32)};
        case Clear: return {px(kPad + 132), px(buttons), px(kPad + kCanvas), px(buttons + 32)};
        case None: break;
    }
    return {};
}

LookupWindow::Hit LookupWindow::hitTest(POINT p) const {
    for (Hit h : {Close, Canvas, Undo, Clear, Title}) {
        const RECT r = area(h);
        if (PtInRect(&r, p)) return h;
    }
    return None;
}

void LookupWindow::paint(HDC dc, int w, int h) const {
    const Theme& th = themeFor(cfg_);
    const HBRUSH brush = (HBRUSH)GetStockObject(DC_BRUSH);
    auto fill = [&](const RECT& r, COLORREF c) { SetDCBrushColor(dc, c); FillRect(dc, &r, brush); };
    auto frame = [&](const RECT& r, COLORREF c) { SetDCBrushColor(dc, c); FrameRect(dc, &r, brush); };
    auto write = [&](const wchar_t* s, RECT r, int size, COLORREF c, UINT flags) {
        HFONT f = makeFont(px(size));
        HGDIOBJ old = SelectObject(dc, f);
        SetTextColor(dc, c);
        DrawTextW(dc, s, -1, &r, flags | DT_NOPREFIX);
        SelectObject(dc, old);
        DeleteObject(f);
    };
    const UINT line = DT_SINGLELINE | DT_VCENTER;
    const RECT all = {0, 0, w, h};
    fill(all, th.bg);
    RECT title = area(Title);
    fill(title, th.head);
    SetBkMode(dc, TRANSPARENT);
    write(L"×", area(Close), 22, th.headText, line | DT_CENTER);
    title.left = px(kPad);
    title.right = area(Close).left;
    write(L"手寫查碼", title, 15, th.headText, line);
    write(L"Esc 關閉", title, 13, th.headText, line | DT_RIGHT);
    for (Hit b : {Undo, Clear}) {
        fill(area(b), th.hover);
        frame(area(b), th.line);
        write(b == Undo ? L"復原一筆" : L"清除", area(b), 15, th.text, line | DT_CENTER);
    }

    const RECT c = area(Canvas);
    HPEN guide = CreatePen(PS_DOT, 1, th.line);
    HGDIOBJ oldPen = SelectObject(dc, guide);
    const int cx = (c.left + c.right) / 2, cy = (c.top + c.bottom) / 2;
    MoveToEx(dc, cx, c.top, nullptr); LineTo(dc, cx, c.bottom);
    MoveToEx(dc, c.left, cy, nullptr); LineTo(dc, c.right, cy);
    LOGBRUSH lb = {BS_SOLID, th.text, 0};
    HPEN pen = ExtCreatePen(PS_GEOMETRIC | PS_ENDCAP_ROUND | PS_JOIN_ROUND, px(5), &lb, 0, nullptr);
    SelectObject(dc, pen);
    for (auto& s : ink_) {
        MoveToEx(dc, (int)s[0].x, (int)s[0].y, nullptr);
        if (s.size() == 1) LineTo(dc, (int)s[0].x + 1, (int)s[0].y);
        for (size_t i = 1; i < s.size(); ++i) LineTo(dc, (int)s[i].x, (int)s[i].y);
    }
    SelectObject(dc, oldPen);
    DeleteObject(pen);
    DeleteObject(guide);
    frame(c, th.line);

    const int left = c.right + px(12), rowH = (h - c.top - px(kPad)) / kRows;
    if (rows_.empty()) {
        const RECT hint = {left, c.top, w - px(kPad), h - px(kPad)};
        write(missing_ ? L"找不到手寫資料，請重新安裝速成輸入法。" : L"用滑鼠在左邊方格寫字，這裡會列出相似的字和速成碼。\n\n不用理會筆順，連筆也可以。",
              hint, 15, th.text, DT_WORDBREAK);
    }
    for (size_t i = 0; i < rows_.size(); ++i) {
        const int y = c.top + (int)i * rowH;
        const Row& r = rows_[i];
        write(wide(r.ch), {left, y, left + px(36), y + rowH}, 26, th.text, line);
        const bool two = r.letters.size() > 2;  // 有兩個碼的要縮小才放得下
        write(wide(r.radicals), {left + px(42), y, left + px(120), y + rowH}, two ? 15 : 20, th.num, line);
        write(r.letters.c_str(), {left + px(120), y, w - px(kPad), y + rowH}, two ? 13 : 17, th.text, line | DT_RIGHT);
    }
    frame(all, th.line);
}

// ---------------------------------------------------------------- 滑鼠

void LookupWindow::addPoint(POINT p) {
    const RECT c = area(Canvas);
    const float x = (float)std::max(c.left, std::min(p.x, c.right - 1)), y = (float)std::max(c.top, std::min(p.y, c.bottom - 1));
    InkStroke& s = ink_.back();
    if (!s.empty() && s.back().x == x && s.back().y == y) return;
    s.push_back({x, y});
    InvalidateRect(hwnd_, &c, FALSE);
}

LRESULT CALLBACK LookupWindow::wndProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* self = (LookupWindow*)((CREATESTRUCTW*)lp)->lpCreateParams;
        SetWindowLongPtrW(w, GWLP_USERDATA, (LONG_PTR)self);
        self->hwnd_ = w;
    }
    auto* self = (LookupWindow*)GetWindowLongPtrW(w, GWLP_USERDATA);
    if (!self) return DefWindowProcW(w, msg, wp, lp);
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(w, GWLP_USERDATA, 0);
        self->hwnd_ = self->owner_ = nullptr;
        self->pressed_ = None;
        return DefWindowProcW(w, msg, wp, lp);
    }
    return self->handle(msg, wp, lp);
}

LRESULT LookupWindow::handle(UINT msg, WPARAM wp, LPARAM lp) {
    const POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    switch (msg) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd_, &ps);
            RECT r;
            GetClientRect(hwnd_, &r);
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, r.right, r.bottom);
            HGDIOBJ old = SelectObject(mem, bmp);
            paint(mem, r.right, r.bottom);
            BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case kLoad:
            loadData();
            if (missing_) refresh();
            return 0;
        case WM_SETCURSOR: {
            POINT c;
            GetCursorPos(&c);
            ScreenToClient(hwnd_, &c);
            SetCursor(LoadCursorW(nullptr, hitTest(c) == Canvas ? IDC_CROSS : IDC_ARROW));
            return TRUE;
        }
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            pressed_ = hitTest(p);
            if (pressed_ == None) return 0;
            SetCapture(hwnd_);
            if (pressed_ == Canvas) { ink_.emplace_back(); addPoint(p); }
            if (pressed_ == Title) {
                RECT r;
                GetCursorPos(&grab_);
                GetWindowRect(hwnd_, &r);
                grab_ = {grab_.x - r.left, grab_.y - r.top};
            }
            return 0;
        case WM_MOUSEMOVE:
            if (pressed_ == Canvas) addPoint(p);
            if (pressed_ == Title) {
                POINT c;
                GetCursorPos(&c);
                SetWindowPos(hwnd_, nullptr, c.x - grab_.x, c.y - grab_.y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
            }
            return 0;
        case WM_LBUTTONUP: {
            const Hit was = pressed_;
            if (was == Canvas) addPoint(p);
            ReleaseCapture();  // -> WM_CAPTURECHANGED
            if (was != hitTest(p)) return 0;
            if (was == Close) close();
            if (was == Undo && !ink_.empty()) { ink_.pop_back(); recognize(); }
            if (was == Clear) { ink_.clear(); recognize(); }
            return 0;
        }
        case WM_CAPTURECHANGED: {
            const Hit was = pressed_;
            pressed_ = None;
            if (was == Canvas) recognize();
            return 0;
        }
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}
