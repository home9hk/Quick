// 真實測試：在真正的 Windows 上，啟用已安裝的輸入法，以真實按鍵在標準文字框打字。
// 只能在測試機執行（會送出按鍵）。Wine 的 TSF 不完整，不適用。
#include <initguid.h>
#include "../src/globals.h"
#include <msctf.h>

#include <cstdio>
#include <string>
#include <vector>

static HWND win, edit;
static int failures;
#define CHECK(name, x) do { const bool ok_ = (x); if (!ok_) ++failures; printf("%s  %s\n", ok_ ? "ok  " : "FAIL", name); fflush(stdout); } while (0)

static void pump(int ms) {
    const DWORD end = GetTickCount() + ms;
    do {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        Sleep(5);
    } while ((int)(end - GetTickCount()) > 0);
}

static void key(WORD vk, bool up) {
    INPUT i = {};
    i.type = INPUT_KEYBOARD;
    i.ki.wVk = vk;
    i.ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    i.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
    SendInput(1, &i, sizeof i);
    pump(30);
}
static void press(WORD vk, WORD modifier = 0) {
    if (modifier) key(modifier, false);
    key(vk, false);
    key(vk, true);
    if (modifier) key(modifier, true);
    pump(120);
}
static std::wstring text() { wchar_t t[200]; GetWindowTextW(edit, t, 200); return t; }
static HWND shown(const wchar_t* cls) { HWND h = FindWindowW(cls, nullptr); return h && IsWindowVisible(h) ? h : nullptr; }
static std::string utf8(const std::wstring& s) { char b[600]; b[WideCharToMultiByte(CP_UTF8, 0, s.c_str(), -1, b, 599, nullptr, nullptr)] = 0; return b; }

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    CoInitialize(nullptr);
    const bool rich = argc > 1 && !strcmp(argv[1], "rich");
    if (rich) LoadLibraryW(L"msftedit.dll");
    win = CreateWindowExW(WS_EX_TOPMOST, L"STATIC", L"real test", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 50, 50, 600, 300, nullptr, nullptr, nullptr, nullptr);
    edit = CreateWindowExW(0, rich ? L"RICHEDIT50W" : L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE, 10, 10, 560, 240, win, nullptr, nullptr, nullptr);
    // 取得前景：測試機上沒有使用者操作，先送一個無作用的鍵才獲准
    key(VK_F24, false);
    key(VK_F24, true);
    SetForegroundWindow(win);
    SetFocus(edit);
    pump(500);
    printf("control=%s bits=%d foreground=%d focus=%d\n", rich ? "RichEdit" : "Edit", (int)sizeof(void*) * 8, GetForegroundWindow() == win, GetFocus() == edit);

    ITfInputProcessorProfileMgr* mgr = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfileMgr, (void**)&mgr);
    if (SUCCEEDED(hr))
        hr = mgr->ActivateProfile(1 /* TF_PROFILETYPE_INPUTPROCESSOR */, kLangHK, CLSID_QuickTip, GUID_QuickProfile, nullptr,
                                  0x20000000 /* TF_IPPMF_FORSESSION */ | 4 /* TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE */);
    printf("activate %08lx\n", hr);
    pump(1500);
    HMODULE dll = GetModuleHandleW(sizeof(void*) == 8 ? L"QuickTip64.dll" : L"QuickTip32.dll");
    CHECK("Windows loaded the input method", dll != nullptr);

    press('O');
    printf("      text after O: %s\n", utf8(text()).c_str());
    press('F');
    HWND table = shown(L"QuickIME.Candidates");
    CHECK("candidate table is shown", table != nullptr);
    if (table) {
        POINT caret = {};
        GetCaretPos(&caret);
        ClientToScreen(edit, &caret);
        RECT r;
        GetWindowRect(table, &r);
        printf("      caret %ld,%ld  table %ld,%ld-%ld,%ld\n", caret.x, caret.y, r.left, r.top, r.right, r.bottom);
        CHECK("table is next to the text and not over it", !PtInRect(&r, caret) && labs(r.top - caret.y) < 80 && labs(r.left - caret.x) < 120);
    }
    press('2');
    printf("      text after OF2: %s\n", utf8(text()).c_str());
    CHECK("O F 2 types \xE4\xBD\xA0", text() == L"\u4F60");
    press('1', VK_SHIFT);
    const size_t n = text().size();
    printf("      text after Shift+1: %s\n", utf8(text()).c_str());
    CHECK("Shift+1 picks an associated word", n >= 2);
    press(VK_ESCAPE);
    press(VK_OEM_3, VK_CONTROL);
    press('O'); press('F'); press('7');
    CHECK("Ctrl+` switches to simplified output", text().size() == n + 1 && text().back() == L'\u65E0');
    press(VK_ESCAPE);
    press(VK_OEM_3, VK_CONTROL);
    press(VK_OEM_3, VK_MENU);
    pump(300);
    HWND box = shown(L"QuickIME.Lookup");
    CHECK("Alt+` opens the handwriting box", box != nullptr);
    if (box) {
        for (int x = 40; x <= 220; x += 10) {
            const LPARAM p = MAKELPARAM(x, 160);
            SendMessageW(box, x == 40 ? WM_LBUTTONDOWN : WM_MOUSEMOVE, MK_LBUTTON, p);
        }
        SendMessageW(box, WM_LBUTTONUP, 0, MAKELPARAM(220, 160));
        pump(100);
        wchar_t t[400];
        GetWindowTextW(box, t, 400);
        printf("      %s\n", utf8(t).c_str());
        CHECK("handwriting is recognised", wcsstr(t, L"\u4E00 \u4E00 M"));
        CHECK("focus stays in the program", GetForegroundWindow() == win && GetFocus() == edit);
        press(VK_ESCAPE);
        CHECK("Esc closes the box", !shown(L"QuickIME.Lookup"));
    }
    press(VK_SHIFT);
    press('A');
    CHECK("a tap of Shift switches to English", !text().empty() && text().back() == L'a');
    printf("      final text: %s\n", utf8(text()).c_str());
    puts(failures ? "REAL TEST FAILED" : "real test passed");
    return failures;
}
