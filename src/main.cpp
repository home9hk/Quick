// 速成輸入法 - Win32 外掛式輸入法
//
// 低階鍵盤鉤子攔截按鍵 -> Engine 查字 -> SendInput 把字送進目前的視窗。
// 所有視窗都是「置頂 + 永不取得焦點」，因此遊戲不會因選字表出現而失去輸入焦點。
// 鉤子、引擎與介面都在同一條執行緒，不需要鎖。
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "engine.h"
#include "resource.h"
#include "tip.h"

namespace {

const wchar_t kAppName[] = L"速成輸入法";
const wchar_t kCandClass[] = L"QuickIME.Candidates";
const wchar_t kStatClass[] = L"QuickIME.Status";
const wchar_t kMutex[] = L"QuickIME.SingleInstance";
const wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

const ULONG_PTR kMagic = 0x51494D45;  // 標記自己送出的按鍵，避免鉤子再次處理
const UINT WM_TRAY = WM_APP + 1;
const UINT WM_COMMIT = WM_APP + 2;
const UINT WM_REFRESH = WM_APP + 3;

enum { TIMER_FOREGROUND = 1, TIMER_REHOOK = 2, TIMER_TIPOFF = 3 };
enum Menu {
    ID_TOGGLE = 100, ID_PREVIEW, ID_FOLLOW, ID_SPACEPAGE, ID_PUNCT, ID_WMCHAR,
    ID_STATUS, ID_ASSOC, ID_DARK, ID_TWOCOL, ID_ONECOL, ID_AUTORUN, ID_USERDICT, ID_ADMIN, ID_RESETUI, ID_EXIT,
};

const COLORREF kAccent = RGB(200, 60, 30), kStatusOff = RGB(38, 50, 70);

struct Theme { COLORREF bg, head, headText, text, num, hover, line; };
const Theme kLight = {RGB(255, 255, 255), RGB(38, 50, 70), RGB(255, 255, 255), RGB(25, 25, 25),
                      RGB(200, 60, 30), RGB(222, 234, 252), RGB(120, 135, 160)};
const Theme kDark = {RGB(45, 45, 48), RGB(30, 30, 32), RGB(235, 235, 235), RGB(255, 255, 255),
                     RGB(255, 150, 100), RGB(75, 80, 92), RGB(105, 105, 110)};

struct CandSize { int w, h; };
// 索引 0 = 雙直排（5 行）、1 = 單直排（9 行）；單位為 96 DPI 像素
const CandSize kDefaultSize[2] = {{180, 270}, {120, 430}};
const CandSize kMinSize[2] = {{110, 135}, {90, 215}};

struct Config {
    int single = 0;                          // 1 = 單直排
    CandSize size[2] = {};                   // 兩種排法各自的大小（0 = 依 DPI 取預設值）
    int x = INT_MIN, y = INT_MIN;            // 選字表固定位置
    int sx = INT_MIN, sy = INT_MIN;          // 狀態列位置
    int follow = 1, spacePages = 1, punct = 1, wmChar = 0, status = 1, assoc = 1, dark = 0;
} cfg;

CandSize& candSize() { return cfg.size[cfg.single]; }

HINSTANCE inst;
HWND hMain, hCand, hStat;
HHOOK hook;
HANDLE mutexHandle;
Engine engine;
bool chinese = false;
bool tipSelected = false;   // 使用者在 Windows 鍵盤清單中選了本輸入法
bool preview = false;       // 未輸入時也顯示選字表，讓使用者調整大小
std::u16string outbox;      // 等待送出的字
HWND lastForeground;
UINT taskbarCreated;
int dpi = 96;
std::wstring dataDir;

enum KeyState : BYTE { KeyIdle, KeyPassed, KeyEaten };
KeyState keyState[256];
DWORD keyTime[256];

int px(int v) { return MulDiv(v, dpi, 96); }
const wchar_t* wide(const std::u16string& s) { return reinterpret_cast<const wchar_t*>(s.c_str()); }
bool isDown(int vk) { return GetAsyncKeyState(vk) & 0x8000; }

// ---------------------------------------------------------------- 設定

struct Setting { const wchar_t* name; int* value; };
const Setting kSettings[] = {
    {L"width", &cfg.size[0].w}, {L"height", &cfg.size[0].h},
    {L"single_width", &cfg.size[1].w}, {L"single_height", &cfg.size[1].h}, {L"single_column", &cfg.single},
    {L"x", &cfg.x}, {L"y", &cfg.y},
    {L"status_x", &cfg.sx}, {L"status_y", &cfg.sy}, {L"follow_caret", &cfg.follow},
    {L"space_pages", &cfg.spacePages}, {L"fullwidth_punct", &cfg.punct},
    {L"send_wm_char", &cfg.wmChar}, {L"show_status", &cfg.status}, {L"association", &cfg.assoc}, {L"dark", &cfg.dark},
};

void loadConfig() {
    wchar_t dir[MAX_PATH] = L"";
    SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, dir);
    dataDir = std::wstring(dir) + L"\\QuickIME";
    CreateDirectoryW(dataDir.c_str(), nullptr);
    std::wstring ini = dataDir + L"\\config.ini";
    for (auto& s : kSettings) {
        wchar_t buf[32];
        if (GetPrivateProfileStringW(L"ui", s.name, L"", buf, 32, ini.c_str())) *s.value = _wtoi(buf);
    }
}

void saveConfig() {
    std::wstring ini = dataDir + L"\\config.ini";
    for (auto& s : kSettings)
        WritePrivateProfileStringW(L"ui", s.name, std::to_wstring(*s.value).c_str(), ini.c_str());
}

std::string resourceText(int id) {
    HRSRC r = FindResourceW(inst, MAKEINTRESOURCEW(id), (LPCWSTR)RT_RCDATA);
    return {(const char*)LockResource(LoadResource(inst, r)), SizeofResource(inst, r)};
}

void loadTables() {
    engine.clearTable();
    engine.loadTable(resourceText(IDR_TABLE));
    HANDLE f = CreateFileW((dataDir + L"\\user.txt").c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    std::string text(std::min<DWORD>(GetFileSize(f, nullptr), 16 << 20), '\0');
    DWORD got = 0;
    ReadFile(f, &text[0], (DWORD)text.size(), &got, nullptr);
    CloseHandle(f);
    text.resize(got);
    engine.loadTable(text);
}

void editUserDict() {
    std::wstring path = dataDir + L"\\user.txt";
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        const char head[] = "\xEF\xBB\xBF# 自訂字庫：每行「速成碼 字」，切換到中文時自動重新載入。例如（去掉 #）：\r\n# ab 明\r\n";
        DWORD n;
        WriteFile(f, head, sizeof head - 1, &n, nullptr);
        CloseHandle(f);
    }
    ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + path + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
}

std::wstring exePath() {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    return p;
}

bool autorunEnabled() {
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, L"QuickIME", RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

void setAutorun(bool on) {
    std::wstring cmd = L"\"" + exePath() + L"\"";
    if (on) RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, L"QuickIME", REG_SZ, cmd.c_str(), (DWORD)((cmd.size() + 1) * 2));
    else RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, L"QuickIME");
}

// ---------------------------------------------------------------- 送字

HWND focusWindow() {
    HWND fg = GetForegroundWindow();
    GUITHREADINFO g = {sizeof g};
    if (fg && GetGUIThreadInfo(GetWindowThreadProcessId(fg, nullptr), &g) && g.hwndFocus) return g.hwndFocus;
    return fg;
}

void flushOutbox() {
    std::u16string text;
    text.swap(outbox);
    if (text.empty()) return;
    if (cfg.wmChar) {
        HWND w = focusWindow();
        for (char16_t c : text) PostMessageW(w, WM_CHAR, c, 1);
        return;
    }
    std::vector<INPUT> in;
    for (char16_t c : text) {
        INPUT i = {};
        i.type = INPUT_KEYBOARD;
        i.ki.wScan = c;
        i.ki.dwFlags = KEYEVENTF_UNICODE;
        i.ki.dwExtraInfo = kMagic;
        in.push_back(i);
        i.ki.dwFlags |= KEYEVENTF_KEYUP;
        in.push_back(i);
    }
    SendInput((UINT)in.size(), in.data(), sizeof(INPUT));
}

// 不在鉤子回呼內直接 SendInput / 重繪，以免拖慢鉤子而被 Windows 移除。
void afterInput(const std::u16string& commit) {
    if (!commit.empty()) {
        outbox += commit;
        preview = false;
        PostMessageW(hMain, WM_COMMIT, 0, 0);
    }
    PostMessageW(hMain, WM_REFRESH, 0, 0);
}

// ---------------------------------------------------------------- 選字表版面

// 直排：由上而下編號。雙直排為左 1-5、右 6-9；單直排為 1-9 一行到底。
// 拉伸視窗只改變字的大小，不改變排法。
struct Layout {
    int w, h, head, cols, rows, font;
    RECT cell(int i) const {
        int top = head + 1, gh = h - top - 1, gw = w - 2, c = i / rows, r = i % rows;
        return {1 + gw * c / cols, top + gh * r / rows, 1 + gw * (c + 1) / cols, top + gh * (r + 1) / rows};
    }
};

// chars 為每格預留的字數。
Layout layoutFor(int w, int h, int chars) {
    const int cols = cfg.single ? 1 : 2, rows = (Engine::kPageSize + cols - 1) / cols;
    int head = std::max(px(18), std::min(px(48), h * (cfg.single ? 9 : 14) / 100));
    int font = (int)std::min((w - 2) / cols / (chars + 0.75), (h - head - 2) / rows / 1.3);
    return {w, h, head, cols, rows, std::max(font, 6)};
}

HFONT makeFont(int size, int weight = FW_NORMAL) {
    return CreateFontW(-size, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0,
                       L"Microsoft JhengHei UI");
}

struct CandUi {
    int edges = 0;  // 拉伸中的邊
    bool pressed = false, moving = false;
    POINT down = {};
    RECT start = {};
    int hover = -1;
} ui;

enum { EdgeL = 1, EdgeR = 2, EdgeT = 4, EdgeB = 8 };

int edgesAt(POINT p) {
    RECT r;
    GetClientRect(hCand, &r);
    int z = px(8), corner = px(16), e = 0;
    bool l = p.x < z, rr = p.x >= r.right - z, t = p.y < z, b = p.y >= r.bottom - z;
    if (!(l || rr || t || b)) return 0;
    // 靠近角落時兩個方向一起拉
    if (p.x < ((t || b) ? corner : z)) e |= EdgeL;
    else if (p.x >= r.right - ((t || b) ? corner : z)) e |= EdgeR;
    if (p.y < ((l || rr) ? corner : z)) e |= EdgeT;
    else if (p.y >= r.bottom - ((l || rr) ? corner : z)) e |= EdgeB;
    return e;
}

LPCWSTR edgeCursor(int e) {
    if (e == (EdgeL | EdgeT) || e == (EdgeR | EdgeB)) return IDC_SIZENWSE;
    if (e == (EdgeR | EdgeT) || e == (EdgeL | EdgeB)) return IDC_SIZENESW;
    if (e & (EdgeL | EdgeR)) return IDC_SIZEWE;
    if (e) return IDC_SIZENS;
    return IDC_ARROW;
}

std::vector<std::u16string> shownItems() {
    if (preview && !engine.active()) return {u"速", u"成", u"輸", u"入", u"法", u"調", u"整", u"大", u"小"};
    return engine.pageItems();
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

int cellAt(POINT p) {
    RECT r;
    GetClientRect(hCand, &r);
    Layout l = layoutFor(r.right, r.bottom, layoutChars(shownItems()));
    for (int i = 0; i < Engine::kPageSize; ++i) {
        RECT c = l.cell(i);
        if (PtInRect(&c, p)) return i;
    }
    return -1;
}

void paintCandidates(HDC dc, int w, int h) {
    const Theme& th = cfg.dark ? kDark : kLight;
    auto items = shownItems();
    const int slot = layoutChars(items);
    Layout l = layoutFor(w, h, slot);
    RECT all = {0, 0, w, h}, head = {0, 0, w, l.head};
    SetDCBrushColor(dc, th.bg);
    FillRect(dc, &all, (HBRUSH)GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc, th.head);
    FillRect(dc, &head, (HBRUSH)GetStockObject(DC_BRUSH));
    SetBkMode(dc, TRANSPARENT);

    // 視窗很窄時縮小標題字體以免左右文字重疊；關聯字的提示較長，放不下就省略
    bool hint = engine.associating() && w >= px(220);
    HFONT headFont = makeFont(std::min(l.head * 58 / 100, (w - px(16)) / (hint ? 12 : 8))), bigFont = makeFont(l.font);
    int numSize = std::max(l.font * 45 / 100, px(9)), numW = numSize * 85 / 100;
    HFONT numFont = makeFont(numSize);
    HGDIOBJ old = SelectObject(dc, headFont);
    SetTextColor(dc, th.headText);
    RECT t = {px(8), 0, w - px(8), l.head};
    bool sample = preview && !engine.active();
    std::u16string left = sample ? u"拖曳邊界調整大小"
                        : engine.associating() ? (hint ? u"關聯 Shift+數字" : u"關聯")
                                               : engine.radicals();
    if (!sample && engine.pageCount() == 0) left += u"（無字）";
    DrawTextW(dc, wide(left), -1, &t, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    if (!sample && engine.pageCount() > 1) {
        std::wstring p = L"◀ " + std::to_wstring(engine.page() + 1) + L"/" + std::to_wstring(engine.pageCount()) + L" ▶";
        DrawTextW(dc, p.c_str(), -1, &t, DT_SINGLELINE | DT_VCENTER | DT_RIGHT | DT_NOPREFIX);
    }

    for (int i = 0; i < (int)items.size(); ++i) {
        RECT c = l.cell(i);
        if (i == ui.hover) {
            SetDCBrushColor(dc, th.hover);
            FillRect(dc, &c, (HBRUSH)GetStockObject(DC_BRUSH));
        }
                int chars = charCount(items[i]), room = c.right - c.left - numW - px(2);
        int size = std::min(l.font, std::max(room / chars, 6));
        // 同一列的數字對齊；只有放不下的長詞才往左靠
        int cellW = c.right - c.left, aligned = (cellW - numW - l.font * slot) / 2;
        int x = c.left + std::max(px(1), std::min(aligned, cellW - numW - size * chars - px(1)));
        RECT n = {x, c.top, x + numW, c.bottom}, g = {x + numW, c.top, c.right, c.bottom};
        SelectObject(dc, numFont);
        SetTextColor(dc, th.num);
        wchar_t num[2] = {(wchar_t)(L'1' + i), 0};
        DrawTextW(dc, num, 1, &n, DT_SINGLELINE | DT_VCENTER | DT_NOCLIP);
        HFONT small = size < l.font ? makeFont(size) : nullptr;
        SelectObject(dc, small ? small : bigFont);
        SetTextColor(dc, th.text);
        DrawTextW(dc, wide(items[i]), -1, &g, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_NOCLIP);
        if (small) { SelectObject(dc, bigFont); DeleteObject(small); }
    }

    SelectObject(dc, old);
    DeleteObject(headFont);
    DeleteObject(bigFont);
    DeleteObject(numFont);

    SetDCBrushColor(dc, th.line);
    FrameRect(dc, &all, (HBRUSH)GetStockObject(DC_BRUSH));
    // 右下角的拉伸提示
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(DC_PEN));
    SetDCPenColor(dc, th.line);
    for (int d = px(4); d <= px(12); d += px(4)) {
        MoveToEx(dc, w - 1 - d, h - 2, nullptr);
        LineTo(dc, w - 1, h - 2 - d);
    }
    SelectObject(dc, oldPen);
}

template <class F>
void paintBuffered(HWND w, F draw) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(w, &ps);
    RECT r;
    GetClientRect(w, &r);
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, r.right, r.bottom);
    HGDIOBJ old = SelectObject(mem, bmp);
    draw(mem, r.right, r.bottom);
    BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(w, &ps);
}

// ---------------------------------------------------------------- 顯示與定位

RECT monitorRect(POINT p) {
    MONITORINFO m = {sizeof m};
    GetMonitorInfoW(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &m);
    return m.rcMonitor;  // 用整個螢幕而非工作區：全螢幕遊戲沒有工作列
}

bool caretRect(RECT& out) {
    HWND fg = GetForegroundWindow();
    GUITHREADINFO g = {sizeof g};
    if (!fg || !GetGUIThreadInfo(GetWindowThreadProcessId(fg, nullptr), &g) || !g.hwndCaret) return false;
    if (g.rcCaret.bottom <= g.rcCaret.top) return false;
    POINT a = {g.rcCaret.left, g.rcCaret.top}, b = {g.rcCaret.right, g.rcCaret.bottom};
    ClientToScreen(g.hwndCaret, &a);
    ClientToScreen(g.hwndCaret, &b);
    out = {a.x, a.y, b.x, b.y};
    return true;
}

POINT clampTo(const RECT& m, int x, int y, int w, int h) {
    return {std::max(m.left, std::min<LONG>(x, m.right - w)), std::max(m.top, std::min<LONG>(y, m.bottom - h))};
}

void showCandidates() {
    if (ui.pressed) {  // 正在拖拉，不要搬動視窗
        InvalidateRect(hCand, nullptr, FALSE);
        return;
    }
    RECT caret;
    POINT p;
    const int w = candSize().w, h = candSize().h;
    if (cfg.follow && !preview && caretRect(caret)) {
        RECT m = monitorRect({caret.left, caret.bottom});
        int y = caret.bottom + px(4);
        if (y + h > m.bottom) y = caret.top - px(4) - h;
        p = clampTo(m, caret.left, y, w, h);
    } else if (cfg.x != INT_MIN && cfg.y != INT_MIN) {
        p = clampTo(monitorRect({cfg.x + w / 2, cfg.y + h / 2}), cfg.x, cfg.y, w, h);
    } else {
        // 遊戲通常沒有系統游標：預設放在該視窗所在螢幕的中下方
        MONITORINFO mi = {sizeof mi};
        GetMonitorInfoW(MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY), &mi);
        RECT m = mi.rcMonitor;
        p = clampTo(m, (m.left + m.right - w) / 2, m.top + (m.bottom - m.top) * 6 / 10, w, h);
    }
    SetWindowPos(hCand, HWND_TOPMOST, p.x, p.y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(hCand, nullptr, FALSE);
}

void refresh() {
    if (chinese && (engine.active() || preview)) {
        showCandidates();
        return;
    }
    if (ui.pressed) ReleaseCapture();
    ui.hover = -1;
    ShowWindow(hCand, SW_HIDE);
}

void placeStatus() {
    int s = px(34);
    POINT p;
    if (cfg.sx == INT_MIN || cfg.sy == INT_MIN) {
        RECT wa;
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        p = {wa.right - s - px(12), wa.bottom - s - px(12)};
    } else {
        p = clampTo(monitorRect({cfg.sx, cfg.sy}), cfg.sx, cfg.sy, s, s);
    }
    SetWindowPos(hStat, HWND_TOPMOST, p.x, p.y, s, s, SWP_NOACTIVATE | (cfg.status ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
}

void updateTray(DWORD action) {
    NOTIFYICONDATAW n = {sizeof n};
    n.hWnd = hMain;
    n.uID = 1;
    n.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    n.uCallbackMessage = WM_TRAY;
    n.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(chinese ? IDI_APP : IDI_ENGLISH), IMAGE_ICON,
                                GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
    lstrcpynW(n.szTip, chinese ? L"速成輸入法：中文（Ctrl+Space 切換）" : L"速成輸入法：英文（Ctrl+Space 切換）", 128);
    Shell_NotifyIconW(action, &n);
}

void setChinese(bool on) {
    chinese = on;
    if (on) loadTables();
    else preview = false;
    engine.reset();
    refresh();
    InvalidateRect(hStat, nullptr, FALSE);
    updateTray(NIM_MODIFY);
}

// ---------------------------------------------------------------- Windows 鍵盤清單

// 只在「選中／離開」的瞬間切換；選中期間仍可用 Ctrl+Space 暫時打英文。
void onTip(bool active) {
    if (active) {
        KillTimer(hMain, TIMER_TIPOFF);
        if (tipSelected) return;
        tipSelected = true;
        if (!chinese) setChinese(true);
    } else if (tipSelected) {
        // 關閉程式時也會收到「離開」，但焦點隨即落到下一個視窗並再次通知「選中」，所以稍等再決定
        SetTimer(hMain, TIMER_TIPOFF, 300, nullptr);
    }
}

// 在目前使用者的鍵盤清單加入／移除本輸入法（元件本身由 regsvr32 註冊）
int changeUserList(bool add) {
    std::wstring langs;
    DWORD size = 0;
    const wchar_t key[] = L"Control Panel\\International\\User Profile";
    if (!RegGetValueW(HKEY_CURRENT_USER, key, L"Languages", RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &size) && size) {
        langs.resize(size / sizeof(wchar_t));
        if (RegGetValueW(HKEY_CURRENT_USER, key, L"Languages", RRF_RT_REG_MULTI_SZ, nullptr, &langs[0], &size)) langs.clear();
    }
    bool tw = langs.find(L"-TW") != std::wstring::npos, hk = langs.find(L"-HK") != std::wstring::npos;
    std::wstring list;
    if (!add || hk || !tw) list = L"0C04:" QUICK_TIP_ID;  // 兩者皆無時預設香港
    if (!add || tw) list += (list.empty() ? L"" : L";") + std::wstring(L"0404:" QUICK_TIP_ID);

    typedef BOOL(WINAPI * InstallFn)(LPCWSTR, DWORD);
    HMODULE lib = LoadLibraryExW(L"input.dll", nullptr, 0x800 /* LOAD_LIBRARY_SEARCH_SYSTEM32 */);
    if (!lib) lib = LoadLibraryW(L"input.dll");  // 未更新的 Windows 7 不支援上面的旗標
    auto install = lib ? (InstallFn)(void*)GetProcAddress(lib, "InstallLayoutOrTip") : nullptr;
    return install && install(list.c_str(), add ? 0 : 1 /* ILOT_UNINSTALL */) ? 0 : 1;
}

// ---------------------------------------------------------------- 鍵盤鉤子

bool translate(DWORD vk, bool shift, Key& k) {
    if (vk >= 'A' && vk <= 'Z') {
        if (shift || (GetKeyState(VK_CAPITAL) & 1)) return false;  // 大寫 = 直接打英文
        k = {Key::Letter, (char)(vk - 'A' + 'a')};
        return true;
    }
    if (vk >= '0' && vk <= '9') {
        k = shift ? Key{Key::Punct, ")!@#$%^&*("[vk - '0']} : Key{Key::Digit, (char)vk};
        return true;
    }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) { k = {Key::Digit, (char)('0' + vk - VK_NUMPAD0)}; return true; }
    static const struct { DWORD vk; char normal, shifted; } oem[] = {
        {VK_OEM_COMMA, ',', '<'}, {VK_OEM_PERIOD, '.', '>'}, {VK_OEM_1, ';', ':'}, {VK_OEM_2, '/', '?'},
        {VK_OEM_4, '[', '{'}, {VK_OEM_6, ']', '}'}, {VK_OEM_5, '\\', '|'}, {VK_OEM_7, '\'', '"'},
        {VK_OEM_MINUS, '-', '_'}, {VK_OEM_PLUS, '=', '+'}, {VK_OEM_3, '`', '~'},
    };
    for (auto& o : oem)
        if (o.vk == vk) { k = {Key::Punct, shift ? o.shifted : o.normal}; return true; }
    switch (vk) {
        case VK_SPACE: k = {Key::Space}; return true;
        case VK_RETURN: k = {Key::Enter}; return true;
        case VK_BACK: k = {Key::Back}; return true;
        case VK_ESCAPE: k = {Key::Esc}; return true;
        case VK_PRIOR: k = {Key::PageUp}; return true;
        case VK_NEXT: k = {Key::PageDown}; return true;
    }
    return false;
}

bool isModifier(DWORD vk) {
    return (vk >= VK_SHIFT && vk <= VK_MENU) || (vk >= VK_LSHIFT && vk <= VK_RMENU) || vk == VK_LWIN ||
           vk == VK_RWIN || vk == VK_CAPITAL || vk == VK_NUMLOCK || vk == VK_SCROLL;
}

// 回傳 true 表示吃掉這個按鍵
bool onKeyDown(DWORD vk) {
    if (isModifier(vk)) return false;
    bool ctrl = isDown(VK_CONTROL), alt = isDown(VK_MENU), win = isDown(VK_LWIN) || isDown(VK_RWIN),
         shift = isDown(VK_SHIFT);
    if (vk == VK_SPACE && ctrl && !alt && !win && !shift) {
        PostMessageW(hMain, WM_COMMAND, ID_TOGGLE, 0);
        return true;
    }
    if (!chinese) return false;

    Key k = {Key::Other};
    if (!ctrl && !alt && !win) translate(vk, shift, k);
    if (preview && k.type == Key::Esc && !engine.active()) {
        preview = false;
        PostMessageW(hMain, WM_REFRESH, 0, 0);
        return true;
    }
    bool wasActive = engine.active();
    std::u16string commit;
    bool eaten = engine.handle(k, commit);
    if (eaten || wasActive) afterInput(commit);
    return eaten;
}

LRESULT CALLBACK hookProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION) {
        auto& k = *(KBDLLHOOKSTRUCT*)lp;
        if (k.dwExtraInfo != kMagic && k.vkCode != VK_PACKET && k.vkCode < 256) {
            KeyState& st = keyState[k.vkCode];
            if (k.flags & LLKHF_UP) {
                // 放開鍵必須與按下時的處理一致，否則遊戲會以為按鍵卡住
                KeyState was = st;
                st = KeyIdle;
                if (was == KeyEaten) return 1;
            } else {
                // 按住不放的自動重複沿用第一次的決定。鍵盤重複延遲最長約 1 秒，
                // 超過就視為漏收了放開事件。
                bool repeat = st != KeyIdle && k.time - keyTime[k.vkCode] < 1100;
                keyTime[k.vkCode] = k.time;
                if (!repeat) st = onKeyDown(k.vkCode) ? KeyEaten : KeyPassed;
                if (st == KeyEaten) return 1;
            }
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

// 定期重掛：Windows 會在系統繁忙時悄悄移除回應逾時的鉤子，遊戲中尤其常見。
bool installHook() {
    HHOOK fresh = SetWindowsHookExW(WH_KEYBOARD_LL, hookProc, inst, 0);
    if (!fresh) return false;
    if (hook) UnhookWindowsHookEx(hook);
    hook = fresh;
    return true;
}

// ---------------------------------------------------------------- 選單

void showMenu() {
    HMENU m = CreatePopupMenu();
    auto add = [&](int id, const wchar_t* text, bool checked = false) {
        AppendMenuW(m, MF_STRING | (checked ? MF_CHECKED : 0), id, text);
    };
    auto sep = [&] { AppendMenuW(m, MF_SEPARATOR, 0, nullptr); };
    add(ID_TOGGLE, L"中文輸入\tCtrl+Space", chinese);
    sep();
    add(ID_PREVIEW, L"顯示選字表以調整大小／位置", preview);
    add(ID_FOLLOW, L"選字表跟隨文字游標", cfg.follow);
    add(ID_STATUS, L"顯示中／英狀態浮標", cfg.status);
    add(ID_DARK, L"黑暗模式", cfg.dark);
    add(ID_RESETUI, L"還原預設大小及位置");
    sep();
    add(ID_TWOCOL, L"雙直排");
    add(ID_ONECOL, L"單直排");
    CheckMenuRadioItem(m, ID_TWOCOL, ID_ONECOL, cfg.single ? ID_ONECOL : ID_TWOCOL, MF_BYCOMMAND);
    sep();
    add(ID_SPACEPAGE, L"空白鍵翻頁（取消則選第一個字）", cfg.spacePages);
    add(ID_ASSOC, L"關聯字（Shift+數字選取）", cfg.assoc);
    add(ID_PUNCT, L"全形標點", cfg.punct);
    add(ID_WMCHAR, L"相容送字模式（遊戲收不到字時試用）", cfg.wmChar);
    add(ID_USERDICT, L"編輯自訂字庫…");
    sep();
    add(ID_AUTORUN, L"開機時自動啟動", autorunEnabled());
    if (!IsUserAnAdmin()) add(ID_ADMIN, L"以系統管理員身分重新啟動（遊戲以管理員執行時需要）");
    add(ID_EXIT, L"結束");
    POINT p;
    GetCursorPos(&p);
    HWND previous = GetForegroundWindow();
    SetForegroundWindow(hMain);  // 沒有這行，點選單外面時選單不會關閉
    TrackPopupMenu(m, TPM_RIGHTBUTTON, p.x, p.y, 0, hMain, nullptr);
    PostMessageW(hMain, WM_NULL, 0, 0);
    DestroyMenu(m);
    if (previous && GetForegroundWindow() == hMain) SetForegroundWindow(previous);  // 把焦點還給遊戲
}

// 尚未設定或小於下限時套用預設大小
void fixSizes() {
    for (int i = 0; i < 2; ++i)
        if (cfg.size[i].w < px(kMinSize[i].w) || cfg.size[i].h < px(kMinSize[i].h))
            cfg.size[i] = {px(kDefaultSize[i].w), px(kDefaultSize[i].h)};
}

void onCommand(int id) {
    switch (id) {
        case ID_TOGGLE: setChinese(!chinese); return;
        case ID_PREVIEW: {
            bool on = !preview;
            if (on && !chinese) setChinese(true);
            engine.reset();
            preview = on;
            break;
        }
        case ID_FOLLOW: cfg.follow = !cfg.follow; break;
        case ID_STATUS: cfg.status = !cfg.status; placeStatus(); break;
        case ID_SPACEPAGE: cfg.spacePages = !cfg.spacePages; engine.spacePages = cfg.spacePages; break;
        case ID_PUNCT: cfg.punct = !cfg.punct; engine.fullWidthPunct = cfg.punct; break;
        case ID_ASSOC: cfg.assoc = !cfg.assoc; engine.associate = cfg.assoc; engine.reset(); break;
        case ID_TWOCOL: cfg.single = 0; break;
        case ID_ONECOL: cfg.single = 1; break;
        case ID_DARK: cfg.dark = !cfg.dark; break;
        case ID_WMCHAR: cfg.wmChar = !cfg.wmChar; break;
        case ID_RESETUI:
            candSize() = {};
            fixSizes();
            cfg.x = cfg.y = cfg.sx = cfg.sy = INT_MIN;
            cfg.follow = 1;
            placeStatus();
            break;
        case ID_USERDICT: editUserDict(); return;
        case ID_AUTORUN: setAutorun(!autorunEnabled()); return;
        case ID_ADMIN:
            // 新行程會等本行程釋放 mutex；使用者在 UAC 按「否」時則維持現狀
            if ((INT_PTR)ShellExecuteW(nullptr, L"runas", exePath().c_str(), L"/restart", nullptr, SW_SHOWNORMAL) > 32)
                DestroyWindow(hMain);
            return;
        case ID_EXIT: DestroyWindow(hMain); return;
        default: return;
    }
    saveConfig();
    refresh();
}

// ---------------------------------------------------------------- 視窗程序

void dragCandidates() {
    POINT c;
    GetCursorPos(&c);
    int dx = c.x - ui.down.x, dy = c.y - ui.down.y;
    RECT r = ui.start;
    if (ui.edges) {
        const int minW = px(kMinSize[cfg.single].w), minH = px(kMinSize[cfg.single].h);
        if (ui.edges & EdgeL) r.left = std::min<LONG>(r.left + dx, r.right - minW);
        if (ui.edges & EdgeR) r.right = std::max<LONG>(r.right + dx, r.left + minW);
        if (ui.edges & EdgeT) r.top = std::min<LONG>(r.top + dy, r.bottom - minH);
        if (ui.edges & EdgeB) r.bottom = std::max<LONG>(r.bottom + dy, r.top + minH);
    } else {
        if (!ui.moving && std::abs(dx) < px(5) && std::abs(dy) < px(5)) return;
        ui.moving = true;
        OffsetRect(&r, dx, dy);
    }
    SetWindowPos(hCand, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_NOZORDER);
    InvalidateRect(hCand, nullptr, FALSE);
    UpdateWindow(hCand);
}

void endDragCandidates() {
    RECT r;
    GetWindowRect(hCand, &r);
    if (ui.edges) {
        candSize() = {(int)(r.right - r.left), (int)(r.bottom - r.top)};
    }
    if (ui.moving) cfg.follow = 0;  // 使用者自己擺了位置，就固定在那裡
    if (ui.moving || !cfg.follow || preview || cfg.x != INT_MIN) {
        cfg.x = r.left;
        cfg.y = r.top;
    }
    ui.edges = 0;
    ui.pressed = ui.moving = false;
    saveConfig();
}

LRESULT CALLBACK candProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    POINT p = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    switch (msg) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: paintBuffered(w, paintCandidates); return 0;
        case WM_SETCURSOR: {
            POINT c;
            GetCursorPos(&c);
            ScreenToClient(w, &c);
            SetCursor(LoadCursorW(nullptr, edgeCursor(ui.pressed ? ui.edges : edgesAt(c))));
            return TRUE;
        }
        case WM_LBUTTONDOWN:
            ui.pressed = true;
            ui.moving = false;
            ui.edges = edgesAt(p);
            GetCursorPos(&ui.down);
            GetWindowRect(w, &ui.start);
            SetCapture(w);
            return 0;
        case WM_MOUSEMOVE: {
            if (ui.pressed) { dragCandidates(); return 0; }
            int hover = edgesAt(p) ? -1 : cellAt(p);
            if (hover != ui.hover) { ui.hover = hover; InvalidateRect(w, nullptr, FALSE); }
            TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, w, 0};
            TrackMouseEvent(&t);
            return 0;
        }
        case WM_MOUSELEAVE: ui.hover = -1; InvalidateRect(w, nullptr, FALSE); return 0;
        case WM_LBUTTONUP: {
            if (!ui.pressed) return 0;
            bool click = !ui.edges && !ui.moving;
            ReleaseCapture();  // -> WM_CAPTURECHANGED
            if (!click) return 0;
            RECT r;
            GetClientRect(w, &r);
            std::u16string commit;
            int cell = cellAt(p);
            if (cell >= 0) {
                if (!engine.active()) preview = false;
                else engine.pick(cell, commit);
            } else if (p.x > r.right / 2) {  // 標題右半：點頁碼左右兩側翻頁
                engine.turnPage(p.x > r.right * 7 / 8 ? 1 : -1);
            }
            afterInput(commit);
            return 0;
        }
        case WM_CAPTURECHANGED:
            if (ui.pressed) endDragCandidates();
            return 0;
        case WM_MOUSEWHEEL:
            engine.turnPage(GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1);
            InvalidateRect(w, nullptr, FALSE);
            return 0;
        case WM_RBUTTONUP: showMenu(); return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

LRESULT CALLBACK statProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    static bool pressed, moved;
    static POINT down;
    static RECT start;
    switch (msg) {
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT:
            paintBuffered(w, [](HDC dc, int cx, int cy) {
                RECT r = {0, 0, cx, cy};
                SetDCBrushColor(dc, chinese ? kAccent : kStatusOff);
                FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
                HFONT f = makeFont(cy * 62 / 100, FW_BOLD);
                HGDIOBJ old = SelectObject(dc, f);
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, RGB(255, 255, 255));
                DrawTextW(dc, chinese ? L"速" : L"英", 1, &r, DT_SINGLELINE | DT_CENTER | DT_VCENTER);
                SelectObject(dc, old);
                DeleteObject(f);
            });
            return 0;
        case WM_LBUTTONDOWN:
            pressed = true;
            moved = false;
            GetCursorPos(&down);
            GetWindowRect(w, &start);
            SetCapture(w);
            return 0;
        case WM_MOUSEMOVE:
            if (pressed) {
                POINT c;
                GetCursorPos(&c);
                if (std::abs(c.x - down.x) >= px(4) || std::abs(c.y - down.y) >= px(4)) moved = true;
                if (moved)
                    SetWindowPos(w, nullptr, start.left + c.x - down.x, start.top + c.y - down.y, 0, 0,
                                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
            return 0;
        case WM_LBUTTONUP:
            if (!pressed) return 0;
            ReleaseCapture();
            if (!moved) setChinese(!chinese);
            return 0;
        case WM_CAPTURECHANGED:
            if (pressed && moved) {
                RECT r;
                GetWindowRect(w, &r);
                cfg.sx = r.left;
                cfg.sy = r.top;
                saveConfig();
            }
            pressed = false;
            return 0;
        case WM_RBUTTONUP: showMenu(); return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

LRESULT CALLBACK mainProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == taskbarCreated && taskbarCreated) { updateTray(NIM_ADD); return 0; }
    switch (msg) {
        case WM_COMMIT: flushOutbox(); return 0;
        case WM_REFRESH: refresh(); return 0;
        case WM_TIP: onTip(wp); return 0;
        case WM_COMMAND: onCommand(LOWORD(wp)); return 0;
        case WM_TRAY:
            if (lp == WM_LBUTTONUP) setChinese(!chinese);
            else if (lp == WM_RBUTTONUP) showMenu();
            return 0;
        case WM_TIMER:
            if (wp == TIMER_REHOOK) {
                installHook();
            } else if (wp == TIMER_TIPOFF) {
                KillTimer(w, TIMER_TIPOFF);
                tipSelected = false;
                if (chinese) setChinese(false);
            } else {
                HWND fg = GetForegroundWindow();
                if (fg != lastForeground) {
                    // 換了視窗：丟掉打到一半的碼，並重新壓到最上層（遊戲啟動時常會蓋過來）
                    lastForeground = fg;
                    if (engine.active()) { engine.reset(); refresh(); }
                    if (cfg.status) SetWindowPos(hStat, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
                }
            }
            return 0;
        case WM_DISPLAYCHANGE: placeStatus(); return 0;  // 遊戲切換解析度後仍留在畫面內
        case WM_DESTROY:
            if (hook) UnhookWindowsHookEx(hook);
            saveConfig();
            updateTray(NIM_DELETE);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}

HWND makeWindow(const wchar_t* cls, WNDPROC proc, DWORD ex) {
    WNDCLASSW c = {};
    c.lpfnWndProc = proc;
    c.hInstance = inst;
    c.lpszClassName = cls;
    c.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_APP));
    RegisterClassW(&c);
    return CreateWindowExW(ex, cls, kAppName, WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, inst, nullptr);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE h, HINSTANCE, LPWSTR cmd, int) {
    inst = h;
    if (wcsstr(cmd, L"/quit")) {  // 供安裝／解除安裝程式關閉執行中的輸入法
        if (HWND w = FindWindowW(kMainClass, nullptr)) {
            PostMessageW(w, WM_CLOSE, 0, 0);
            for (int i = 0; i < 30 && IsWindow(w); ++i) Sleep(100);
        }
        return 0;
    }
    if (wcsstr(cmd, L"/adduser")) return changeUserList(true);  // 供安裝程式使用
    if (wcsstr(cmd, L"/removeuser")) return changeUserList(false);
    mutexHandle = CreateMutexW(nullptr, FALSE, kMutex);
    DWORD wait = WaitForSingleObject(mutexHandle, wcsstr(cmd, L"/restart") ? 8000 : 0);
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) {
        MessageBoxW(nullptr, L"速成輸入法已經在執行。\n按 Ctrl+Space 切換中／英文。", kAppName, MB_ICONINFORMATION);
        return 0;
    }

    HDC dc = GetDC(nullptr);
    dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(nullptr, dc);
    loadConfig();
    cfg.single = cfg.single != 0;  // 當索引用，設定檔可能被手動改過
    fixSizes();
    engine.spacePages = cfg.spacePages;
    engine.fullWidthPunct = cfg.punct;
    engine.associate = cfg.assoc;
    loadTables();
    engine.loadPhrases(resourceText(IDR_PHRASES));

    const DWORD overlay = WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW;
    hMain = makeWindow(kMainClass, mainProc, WS_EX_TOOLWINDOW);
    // 允許權限較低的程式（市集應用程式、開始功能表搜尋）通知本程式，本程式以管理員執行時也需要
    ChangeWindowMessageFilterEx(hMain, WM_TIP, MSGFLT_ALLOW, nullptr);
    hCand = makeWindow(kCandClass, candProc, overlay);
    hStat = makeWindow(kStatClass, statProc, overlay);
    placeStatus();
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    updateTray(NIM_ADD);

    // 遊戲吃滿 CPU 時仍要及時回應鉤子
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    if (!installHook()) {
        MessageBoxW(nullptr, L"無法安裝鍵盤鉤子，可能被防毒軟體阻擋。", kAppName, MB_ICONERROR);
        DestroyWindow(hMain);
        return 1;
    }
    SetTimer(hMain, TIMER_FOREGROUND, 500, nullptr);
    SetTimer(hMain, TIMER_REHOOK, 5000, nullptr);

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    ReleaseMutex(mutexHandle);
    return 0;
}
