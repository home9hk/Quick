#include "ui.h"

#include <windowsx.h>

#include <algorithm>
#include <cstdlib>

#include "engine.h"
#include "globals.h"
#include "placement.h"

namespace {

const wchar_t kClass[] = L"QuickIME.Candidates";
const wchar_t kSettingsKey[] = L"Software\\QuickIME";
const Settings::Size kDefaultSize[2] = {{180, 270}, {120, 430}};
const Settings::Size kMinSize[2] = {{110, 135}, {90, 215}};

struct Theme { COLORREF bg, head, headText, text, num, hover, line; };
const Theme kLight = {RGB(255, 255, 255), RGB(38, 50, 70), RGB(255, 255, 255), RGB(25, 25, 25),
                      RGB(200, 60, 30), RGB(222, 234, 252), RGB(120, 135, 160)};
const Theme kDark = {RGB(45, 45, 48), RGB(30, 30, 32), RGB(235, 235, 235), RGB(255, 255, 255),
                     RGB(255, 150, 100), RGB(75, 80, 92), RGB(105, 105, 110)};

enum { EdgeL = 1, EdgeR = 2, EdgeT = 4, EdgeB = 8 };

const wchar_t* wide(const std::u16string& s) { return reinterpret_cast<const wchar_t*>(s.c_str()); }

struct Field { const wchar_t* name; int Settings::*value; };
const Field kFields[] = {
    {L"single_column", &Settings::single}, {L"dark", &Settings::dark},
    {L"association", &Settings::associate}, {L"space_pages", &Settings::spacePages},
    {L"fullwidth_punct", &Settings::punct}, {L"shift_toggle", &Settings::shiftToggle},
    {L"simplified", &Settings::simplified},
    {L"x", &Settings::x}, {L"y", &Settings::y},
};
const wchar_t* const kSizeNames[2][2] = {{L"width", L"height"}, {L"single_width", L"single_height"}};

int dpiFor(HWND w) {
    typedef UINT(WINAPI * Fn)(HWND);  // Windows 10 1607 起才有
    static const Fn get = (Fn)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    if (get)
        if (UINT d = get(w)) return (int)d;
    HDC dc = GetDC(nullptr);
    int d = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(nullptr, dc);
    return d;
}

HFONT makeFont(int size) {
    return CreateFontW(-size, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                       L"Microsoft JhengHei UI");
}

int charCount(const std::u16string& s) {
    return (int)std::count_if(s.begin(), s.end(), [](char16_t c) { return c < 0xDC00 || c > 0xDFFF; });
}

// 排版用的字數。最多算兩個字：三字詞只縮小自己，不拖累整頁。
int layoutChars(const std::vector<std::u16string>& items) {
    int n = 1;
    for (auto& s : items) n = std::max(n, charCount(s));
    return std::min(n, 2);
}

LPCWSTR edgeCursor(int e) {
    if (e == (EdgeL | EdgeT) || e == (EdgeR | EdgeB)) return IDC_SIZENWSE;
    if (e == (EdgeR | EdgeT) || e == (EdgeL | EdgeB)) return IDC_SIZENESW;
    if (e & (EdgeL | EdgeR)) return IDC_SIZEWE;
    return e ? IDC_SIZENS : IDC_ARROW;
}

}  // namespace

// ---------------------------------------------------------------- 設定

Settings::Settings()
    : size{kDefaultSize[0], kDefaultSize[1]}, single(0), dark(0), associate(1), spacePages(1), punct(1),
      shiftToggle(1), simplified(0), x(kNoPos), y(kNoPos) {}

void Settings::resetUi() {
    size[single] = kDefaultSize[single];
    x = y = kNoPos;
}

// 存在登錄檔：市集應用程式的沙箱讀不到使用者的檔案。讀不到就用預設值。
void Settings::load() {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kSettingsKey, 0, KEY_QUERY_VALUE, &key)) return;
    auto read = [&](const wchar_t* name, int& v) {
        DWORD d, n = sizeof d, type;
        if (!RegQueryValueExW(key, name, nullptr, &type, (BYTE*)&d, &n) && type == REG_DWORD) v = (int)d;
    };
    for (auto& f : kFields) read(f.name, this->*f.value);
    for (int i = 0; i < 2; ++i) {
        read(kSizeNames[i][0], size[i].w);
        read(kSizeNames[i][1], size[i].h);
        size[i].w = std::max(kMinSize[i].w, std::min(size[i].w, 4000));
        size[i].h = std::max(kMinSize[i].h, std::min(size[i].h, 4000));
    }
    single = single != 0;  // 當索引用
    RegCloseKey(key);
}

void Settings::save() const {
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kSettingsKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr)) return;
    auto write = [&](const wchar_t* name, int v) { RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE*)&v, sizeof v); };
    for (auto& f : kFields) write(f.name, this->*f.value);
    for (int i = 0; i < 2; ++i) {
        write(kSizeNames[i][0], size[i].w);
        write(kSizeNames[i][1], size[i].h);
    }
    RegCloseKey(key);
}

// ---------------------------------------------------------------- 版面與繪圖

// 直排：由上而下編號。雙直排為左 1-5、右 6-9；單直排為 1-9 一行到底。
// 拉伸視窗只改變字的大小，不改變排法。
struct CandidateWindow::Layout {
    int w, h, head, cols, rows, slot, font;
    RECT cell(int i) const {
        int top = head + 1, gh = h - top - 1, gw = w - 2, c = i / rows, r = i % rows;
        return {1 + gw * c / cols, top + gh * r / rows, 1 + gw * (c + 1) / cols, top + gh * (r + 1) / rows};
    }
};

CandidateWindow::Layout CandidateWindow::layout(int w, int h) const {
    const int cols = cfg_.single ? 1 : 2, rows = (Engine::kPageSize + cols - 1) / cols;
    const int slot = layoutChars(view_.items);
    int head = std::max(px(18), std::min(px(48), h * (cfg_.single ? 9 : 14) / 100));
    int font = (int)std::min((w - 2) / cols / (slot + 0.75), (h - head - 2) / rows / 1.3);
    return {w, h, head, cols, rows, slot, std::max(font, 6)};
}

void CandidateWindow::paint(HDC dc, int w, int h) const {
    const Theme& th = cfg_.dark ? kDark : kLight;
    const Layout l = layout(w, h);
    const HBRUSH brush = (HBRUSH)GetStockObject(DC_BRUSH);
    RECT all = {0, 0, w, h}, head = {0, 0, w, l.head};
    SetDCBrushColor(dc, th.bg);
    FillRect(dc, &all, brush);
    SetDCBrushColor(dc, th.head);
    FillRect(dc, &head, brush);
    SetBkMode(dc, TRANSPARENT);

    // 視窗很窄時縮小標題字體以免左右文字重疊；關聯字的提示較長，放不下就省略
    const bool hint = view_.associating && w >= px(220);
    HFONT headFont = makeFont(std::min(l.head * 58 / 100, (w - px(16)) / (hint ? 12 : 8)));
    HFONT bigFont = makeFont(l.font);
    const int numSize = std::max(l.font * 45 / 100, px(9)), numW = numSize * 85 / 100;
    HFONT numFont = makeFont(numSize);

    HGDIOBJ old = SelectObject(dc, headFont);
    SetTextColor(dc, th.headText);
    RECT t = {px(8), 0, w - px(8), l.head};
    std::u16string title = view_.associating ? (hint ? u"關聯 Shift+數字" : u"關聯") : view_.title;
    if (view_.items.empty()) title += u"（無字）";
    DrawTextW(dc, wide(title), -1, &t, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    if (view_.pageCount > 1) {
        std::wstring p = L"◀ " + std::to_wstring(view_.page + 1) + L"/" + std::to_wstring(view_.pageCount) + L" ▶";
        DrawTextW(dc, p.c_str(), -1, &t, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
    }

    for (int i = 0; i < (int)view_.items.size(); ++i) {
        RECT c = l.cell(i);
        if (i == hover_) {
            SetDCBrushColor(dc, th.hover);
            FillRect(dc, &c, brush);
        }
        const int chars = charCount(view_.items[i]), cellW = c.right - c.left, room = cellW - numW - px(2);
        const int size = std::min(l.font, std::max(room / chars, 6));
        // 同一欄的編號對齊；只有放不下的長詞才往左靠
        const int aligned = (cellW - numW - l.font * l.slot) / 2;
        const int x = c.left + std::max(px(1), std::min(aligned, cellW - numW - size * chars - px(1)));
        RECT n = {x, c.top, x + numW, c.bottom}, g = {x + numW, c.top, c.right, c.bottom};
        SelectObject(dc, numFont);
        SetTextColor(dc, th.num);
        const wchar_t num[2] = {(wchar_t)(L'1' + i), 0};
        DrawTextW(dc, num, 1, &n, DT_SINGLELINE | DT_VCENTER | DT_NOCLIP);
        HFONT small = size < l.font ? makeFont(size) : nullptr;
        SelectObject(dc, small ? small : bigFont);
        SetTextColor(dc, th.text);
        DrawTextW(dc, wide(view_.items[i]), -1, &g, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);
        if (small) { SelectObject(dc, bigFont); DeleteObject(small); }
    }
    SelectObject(dc, old);
    DeleteObject(headFont);
    DeleteObject(bigFont);
    DeleteObject(numFont);

    SetDCBrushColor(dc, th.line);
    FrameRect(dc, &all, brush);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(DC_PEN));  // 右下角的拉伸提示
    SetDCPenColor(dc, th.line);
    for (int d = px(4); d <= px(12); d += px(4)) {
        MoveToEx(dc, w - 1 - d, h - 2, nullptr);
        LineTo(dc, w - 1, h - 2 - d);
    }
    SelectObject(dc, oldPen);
}

// ---------------------------------------------------------------- 顯示與定位

void CandidateWindow::show(HWND owner, const CandidateView& view, const RECT* text) {
    view_ = view;
    hasText_ = text != nullptr;
    if (text) text_ = *text;
    if (hwnd_ && owner != owner_ && !pressed_) destroy();
    if (!hwnd_) {
        WNDCLASSW c = {};
        c.lpfnWndProc = wndProc;
        c.hInstance = g_dll;
        c.lpszClassName = kClass;
        RegisterClassW(&c);  // 已註冊時會失敗，無妨
        owner_ = owner;
        hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, kClass, kImeName, WS_POPUP,
                                0, 0, 10, 10, owner, nullptr, g_dll, this);
        if (!hwnd_) return;
    }
    dpi_ = dpiFor(owner_ ? owner_ : hwnd_);
    place();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void CandidateWindow::place() {
    if (pressed_) return;  // 正在拖拉，不要搬動視窗
    const int w = px(cfg_.size[cfg_.single].w), h = px(cfg_.size[cfg_.single].h);
    MONITORINFO m = {};
    m.cbSize = sizeof m;
    POINT p;
    if (hasText_) {
        GetMonitorInfoW(MonitorFromRect(&text_, MONITOR_DEFAULTTONEAREST), &m);
        // 平常避開工作列；文字本身已在工作列範圍（全螢幕程式）時才用整個螢幕
        const RECT& s = text_.bottom <= m.rcWork.bottom && text_.top >= m.rcWork.top ? m.rcWork : m.rcMonitor;
        Pos q = placeBeside({text_.left, text_.top, text_.right, text_.bottom}, w, h, {s.left, s.top, s.right, s.bottom}, px(4));
        p = {q.x, q.y};
    } else {
        const bool saved = cfg_.x != Settings::kNoPos && cfg_.y != Settings::kNoPos;
        if (saved) p = {px(cfg_.x), px(cfg_.y)};
        GetMonitorInfoW(saved ? MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST)
                              : MonitorFromWindow(owner_ ? owner_ : GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &m);
        const RECT& s = m.rcMonitor;
        if (!saved) p = {(s.left + s.right - w) / 2, s.top + (s.bottom - s.top) * 6 / 10};
        p.x = std::max(s.left, std::min<LONG>(p.x, s.right - w));
        p.y = std::max(s.top, std::min<LONG>(p.y, s.bottom - h));
    }
    SetWindowPos(hwnd_, HWND_TOPMOST, p.x, p.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void CandidateWindow::hide() {
    if (!hwnd_) return;
    if (pressed_) ReleaseCapture();
    hover_ = -1;
    ShowWindow(hwnd_, SW_HIDE);
}

void CandidateWindow::destroy() {
    if (hwnd_) DestroyWindow(hwnd_);  // WM_NCDESTROY 會清掉 hwnd_
}

void CandidateWindow::unregisterClass() { UnregisterClassW(kClass, g_dll); }

// ---------------------------------------------------------------- 滑鼠

int CandidateWindow::edgesAt(POINT p) const {
    RECT r;
    GetClientRect(hwnd_, &r);
    const int z = px(8), corner = px(16);
    const bool l = p.x < z, rr = p.x >= r.right - z, t = p.y < z, b = p.y >= r.bottom - z;
    if (!(l || rr || t || b)) return 0;
    int e = 0;  // 靠近角落時兩個方向一起拉
    if (p.x < ((t || b) ? corner : z)) e |= EdgeL;
    else if (p.x >= r.right - ((t || b) ? corner : z)) e |= EdgeR;
    if (p.y < ((l || rr) ? corner : z)) e |= EdgeT;
    else if (p.y >= r.bottom - ((l || rr) ? corner : z)) e |= EdgeB;
    return e;
}

int CandidateWindow::cellAt(POINT p) const {
    RECT r;
    GetClientRect(hwnd_, &r);
    const Layout l = layout(r.right, r.bottom);
    for (int i = 0; i < Engine::kPageSize; ++i) {
        RECT c = l.cell(i);
        if (PtInRect(&c, p)) return i;
    }
    return -1;
}

void CandidateWindow::drag() {
    POINT c;
    GetCursorPos(&c);
    const int dx = c.x - down_.x, dy = c.y - down_.y;
    RECT r = start_;
    if (edges_) {
        const int minW = px(kMinSize[cfg_.single].w), minH = px(kMinSize[cfg_.single].h);
        if (edges_ & EdgeL) r.left = std::min<LONG>(r.left + dx, r.right - minW);
        if (edges_ & EdgeR) r.right = std::max<LONG>(r.right + dx, r.left + minW);
        if (edges_ & EdgeT) r.top = std::min<LONG>(r.top + dy, r.bottom - minH);
        if (edges_ & EdgeB) r.bottom = std::max<LONG>(r.bottom + dy, r.top + minH);
    } else {
        if (!moving_ && std::abs(dx) < px(5) && std::abs(dy) < px(5)) return;
        moving_ = true;
        OffsetRect(&r, dx, dy);
    }
    SetWindowPos(hwnd_, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_NOZORDER);
    InvalidateRect(hwnd_, nullptr, FALSE);
    UpdateWindow(hwnd_);
}

void CandidateWindow::endDrag() {
    RECT r;
    GetWindowRect(hwnd_, &r);
    const bool changed = edges_ || moving_, resized = edges_ != 0;
    if (resized) cfg_.size[cfg_.single] = {unpx(r.right - r.left), unpx(r.bottom - r.top)};
    // 有文字位置時一律跟隨文字，拖動只是暫時移開；沒有時才記住使用者擺的位置
    if (changed && !hasText_) {
        cfg_.x = unpx(r.left);
        cfg_.y = unpx(r.top);
    }
    edges_ = 0;
    pressed_ = moving_ = false;
    if (changed) cfg_.save();
    if (resized && IsWindowVisible(hwnd_)) place();  // 拉大後可能蓋住文字，重新讓位
}

LRESULT CALLBACK CandidateWindow::wndProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* self = (CandidateWindow*)((CREATESTRUCTW*)lp)->lpCreateParams;
        SetWindowLongPtrW(w, GWLP_USERDATA, (LONG_PTR)self);
        self->hwnd_ = w;
    }
    auto* self = (CandidateWindow*)GetWindowLongPtrW(w, GWLP_USERDATA);
    if (!self) return DefWindowProcW(w, msg, wp, lp);
    if (msg == WM_NCDESTROY) {  // 擁有者視窗關閉時，系統會連帶銷毀本視窗
        SetWindowLongPtrW(w, GWLP_USERDATA, 0);
        self->hwnd_ = self->owner_ = nullptr;
        self->pressed_ = self->moving_ = false;
        self->edges_ = 0;
        return DefWindowProcW(w, msg, wp, lp);
    }
    return self->handle(msg, wp, lp);
}

LRESULT CandidateWindow::handle(UINT msg, WPARAM wp, LPARAM lp) {
    POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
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
        case WM_SETCURSOR: {
            POINT c;
            GetCursorPos(&c);
            ScreenToClient(hwnd_, &c);
            SetCursor(LoadCursorW(nullptr, edgeCursor(pressed_ ? edges_ : edgesAt(c))));
            return TRUE;
        }
        case WM_LBUTTONDOWN:
            pressed_ = true;
            moving_ = false;
            edges_ = edgesAt(p);
            GetCursorPos(&down_);
            GetWindowRect(hwnd_, &start_);
            SetCapture(hwnd_);
            return 0;
        case WM_MOUSEMOVE: {
            if (pressed_) { drag(); return 0; }
            int hover = edgesAt(p) ? -1 : cellAt(p);
            if (hover != hover_) { hover_ = hover; InvalidateRect(hwnd_, nullptr, FALSE); }
            TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, hwnd_, 0};
            TrackMouseEvent(&t);
            return 0;
        }
        case WM_MOUSELEAVE:
            hover_ = -1;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        case WM_LBUTTONUP: {
            if (!pressed_) return 0;
            const bool click = !edges_ && !moving_;
            ReleaseCapture();  // -> WM_CAPTURECHANGED
            if (!click) return 0;
            RECT r;
            GetClientRect(hwnd_, &r);
            const int cell = cellAt(p);
            if (cell >= 0) host_.onPick(cell);
            else if (p.x > r.right / 2) host_.onTurnPage(p.x > r.right * 7 / 8 ? 1 : -1);  // 標題右半是頁碼
            return 0;
        }
        case WM_CAPTURECHANGED:
            if (pressed_) endDrag();
            return 0;
        case WM_MOUSEWHEEL: host_.onTurnPage(GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1); return 0;
        case WM_RBUTTONUP: ClientToScreen(hwnd_, &p); host_.onMenu(p); return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}
