// 端對端測試：扮演應用程式端的 TSF，載入真正的 DLL，用腳本打字並檢查結果。
// 用法（Windows 或 Wine）：host_test.exe QuickTipXX.dll [截圖停留毫秒]
#include <initguid.h>
#include "../src/globals.h"
#include "../src/tsf_extra.h"
#include "stubs.h"

#include <cstdio>
#include <deque>
#include <map>
#include <string>
#include <vector>

static int failures, checks;
static const char* scenario = "";
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; printf("FAIL [%s] line %d: %s\n", scenario, __LINE__, #x); fflush(stdout); } } while (0)

// ---- 模擬的應用程式狀態
static HWND app;
static std::wstring text;
static int selStart, compStart = -1, compEnd;
static ITfComposition* compObj;
static ITfCompositionSink* compSink;
static int originX = 60, originY = 80;
static const int CW = 24, CH = 28, COLS = 30;
static bool uiless, noLayout, noExt, asyncEdit, wholeWindow, rejectComp;
static int ctxRefs, mgrRefs, liveRanges;
static ITfKeyEventSink* keySink;
static ITfThreadMgrEventSink* mgrSink;
static ITfThreadFocusSink* focusSink;
static TextLayoutSink* layoutSink;
static ITfCompartmentEventSink* openSink;
static ITfUIElement* element;
static LangBarItemButton* langButton;
static LONG openClose = -1, kbDisabled;
static std::deque<ITfEditSession*> pending;
static bool layoutDirty;

static RECT charRect(int a, int b) {  // 每行 COLS 字；跨行時回傳包住兩行的範圍
    auto at = [](int i) { return POINT{originX + (i % COLS) * CW, originY + (i / COLS) * CH}; };
    POINT p = at(a), q = b > a ? at(b - 1) : p;
    RECT r = {p.x, p.y, b > a ? q.x + CW : p.x, q.y + CH};
    if (q.y != p.y) { r.left = originX; r.right = originX + COLS * CW; }
    MapWindowPoints(app, nullptr, (POINT*)&r, 2);
    return r;
}

static HRESULT ctxQuery(REFIID iid, void** out);
static HRESULT mgrQuery(REFIID iid, void** out);

template <class Base, HRESULT (*Q)(REFIID, void**), int* Refs>
struct Static : Base {  // 靜態物件，只計數以檢查有沒有漏掉 Release
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** out) override { return Q(iid, out); }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++*Refs; }
    ULONG STDMETHODCALLTYPE Release() override { return --*Refs; }
};

struct Range : Stub_ITfRange {
    int refs = 1, a, b;
    Range(int s, int e) : a(s), b(e) { ++liveRanges; }
    virtual ~Range() { --liveRanges; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** o) override { *o = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { int n = --refs; if (!n) delete this; return n; }
    HRESULT STDMETHODCALLTYPE SetText(TfEditCookie ec, DWORD, const WCHAR* s, LONG n) override {
        CHECK(ec == 2);  // 必須在寫入工作階段內
        text.replace(a, b - a, s, n);
        int d = n - (b - a);
        if (compStart >= 0 && a >= compStart && b <= compEnd) compEnd += d;
        b += d;
        selStart = b;
        layoutDirty = true;
        InvalidateRect(app, nullptr, TRUE);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Collapse(TfEditCookie, TfAnchor p) override { (p == TF_ANCHOR_END ? a : b) = p == TF_ANCHOR_END ? b : a; return S_OK; }
    HRESULT STDMETHODCALLTYPE Clone(ITfRange** o) override { *o = new Range(a, b); return S_OK; }
    HRESULT STDMETHODCALLTYPE GetContext(ITfContext** o) override { return ctxQuery(IID_ITfContext, (void**)o); }
};

struct Composition : Stub_ITfComposition {
    int refs = 1;
    virtual ~Composition() {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** o) override { *o = nullptr; return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { int n = --refs; if (!n) delete this; return n; }
    HRESULT STDMETHODCALLTYPE GetRange(ITfRange** o) override { *o = new Range(compStart, compEnd); return S_OK; }
    HRESULT STDMETHODCALLTYPE EndComposition(TfEditCookie ec) override {
        CHECK(ec == 2 && compObj == this);
        compStart = -1;
        compObj = nullptr;
        compSink->Release();
        compSink = nullptr;
        Release();
        return S_OK;
    }
};

struct View : Static<Stub_ITfContextView, ctxQuery, &ctxRefs> {
    HRESULT STDMETHODCALLTYPE GetTextExt(TfEditCookie, ITfRange* r, RECT* rc, WINBOOL* clip) override {
        *clip = FALSE;
        if (noExt) return E_FAIL;
        if (noLayout && layoutDirty) return TF_E_NOLAYOUT;
        if (wholeWindow) { GetWindowRect(app, rc); return S_OK; }
        *rc = charRect(((Range*)r)->a, ((Range*)r)->b);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetWnd(HWND* h) override { *h = app; return S_OK; }
} view;

struct Context : Static<Stub_ITfContext, ctxQuery, &ctxRefs> {
    HRESULT STDMETHODCALLTYPE RequestEditSession(TfClientId id, ITfEditSession* s, DWORD flags, HRESULT* hr) override {
        CHECK(id == 7);
        s->AddRef();
        if (asyncEdit) { pending.push_back(s); *hr = TS_S_ASYNC; return S_OK; }
        *hr = s->DoEditSession((flags & TF_ES_READWRITE) == TF_ES_READWRITE ? 2 : 1);
        s->Release();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSelection(TfEditCookie, ULONG, ULONG, TF_SELECTION* s, ULONG* n) override {
        s->range = new Range(selStart, selStart);
        *n = 1;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetSelection(TfEditCookie ec, ULONG, const TF_SELECTION* s) override { CHECK(ec == 2); selStart = ((Range*)s->range)->a; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetActiveView(ITfContextView** o) override { view.AddRef(); *o = &view; return S_OK; }
} context;

struct Insert : Static<Stub_ITfInsertAtSelection, ctxQuery, &ctxRefs> {
    HRESULT STDMETHODCALLTYPE InsertTextAtSelection(TfEditCookie ec, DWORD flags, const WCHAR* s, LONG n, ITfRange** o) override {
        CHECK(ec == 2);
        if (flags & TF_IAS_QUERYONLY) { *o = new Range(selStart, selStart); return S_OK; }
        text.insert(selStart, s, n);
        selStart += n;
        layoutDirty = true;
        InvalidateRect(app, nullptr, TRUE);
        return S_OK;
    }
} insertAt;

struct ContextComposition : Static<Stub_ITfContextComposition, ctxQuery, &ctxRefs> {
    HRESULT STDMETHODCALLTYPE StartComposition(TfEditCookie ec, ITfRange* r, ITfCompositionSink* sink, ITfComposition** o) override {
        CHECK(ec == 2 && !compObj);
        if (rejectComp) { *o = nullptr; return S_OK; }
        compStart = ((Range*)r)->a;
        compEnd = ((Range*)r)->b;
        compSink = sink;
        sink->AddRef();
        compObj = new Composition;
        compObj->AddRef();
        *o = compObj;
        return S_OK;
    }
} contextComposition;

struct CtxSource : Static<Stub_ITfSource, ctxQuery, &ctxRefs> {
    HRESULT STDMETHODCALLTYPE AdviseSink(REFIID iid, IUnknown* p, DWORD* c) override {
        CHECK(iid == IID_ITfTextLayoutSink_ && !layoutSink);
        *c = 11;
        return p->QueryInterface(iid, (void**)&layoutSink);
    }
    HRESULT STDMETHODCALLTYPE UnadviseSink(DWORD c) override { CHECK(c == 11 && layoutSink); layoutSink->Release(); layoutSink = nullptr; return S_OK; }
} ctxSource;

template <LONG* Value, int* Refs, HRESULT (*Q)(REFIID, void**)>
struct Compartment : Static<Stub_ITfCompartment, Q, Refs> {
    HRESULT STDMETHODCALLTYPE GetValue(VARIANT* v) override { if (*Value < 0) return S_FALSE; v->vt = VT_I4; v->lVal = *Value; return S_OK; }
    HRESULT STDMETHODCALLTYPE SetValue(TfClientId, const VARIANT* v) override {
        *Value = v->lVal;
        if (Value == &openClose && openSink) openSink->OnChange(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE);
        return S_OK;
    }
};
static HRESULT openQuery(REFIID iid, void** out);
static Compartment<&openClose, &mgrRefs, openQuery> openComp;
static Compartment<&kbDisabled, &ctxRefs, ctxQuery> disabledComp;
struct OpenSource : Static<Stub_ITfSource, openQuery, &mgrRefs> {
    HRESULT STDMETHODCALLTYPE AdviseSink(REFIID iid, IUnknown* p, DWORD* c) override { *c = 12; return p->QueryInterface(iid, (void**)&openSink); }
    HRESULT STDMETHODCALLTYPE UnadviseSink(DWORD) override { openSink->Release(); openSink = nullptr; return S_OK; }
} openSource;
static HRESULT openQuery(REFIID iid, void** out) {
    *out = nullptr;
    if (iid != IID_ITfSource) return E_NOINTERFACE;
    openSource.AddRef();
    *out = &openSource;
    return S_OK;
}

struct CtxCompartments : Static<Stub_ITfCompartmentMgr, ctxQuery, &ctxRefs> {
    HRESULT STDMETHODCALLTYPE GetCompartment(REFGUID g, ITfCompartment** o) override {
        if (g != GUID_COMPARTMENT_KEYBOARD_DISABLED) return E_FAIL;
        disabledComp.AddRef();
        *o = &disabledComp;
        return S_OK;
    }
} ctxCompartments;
struct MgrCompartments : Static<Stub_ITfCompartmentMgr, mgrQuery, &mgrRefs> {
    HRESULT STDMETHODCALLTYPE GetCompartment(REFGUID g, ITfCompartment** o) override {
        if (g != GUID_COMPARTMENT_KEYBOARD_OPENCLOSE) return E_FAIL;
        openComp.AddRef();
        *o = &openComp;
        return S_OK;
    }
} mgrCompartments;

struct Mgr : Static<Stub_ITfThreadMgr, mgrQuery, &mgrRefs> {} mgr;
struct Keys : Static<Stub_ITfKeystrokeMgr, mgrQuery, &mgrRefs> {
    HRESULT STDMETHODCALLTYPE AdviseKeyEventSink(TfClientId, ITfKeyEventSink* s, WINBOOL) override { keySink = s; s->AddRef(); return S_OK; }
    HRESULT STDMETHODCALLTYPE UnadviseKeyEventSink(TfClientId) override { keySink->Release(); keySink = nullptr; return S_OK; }
} keys;
struct MgrSource : Static<Stub_ITfSource, mgrQuery, &mgrRefs> {
    HRESULT STDMETHODCALLTYPE AdviseSink(REFIID iid, IUnknown* p, DWORD* c) override {
        if (iid == IID_ITfThreadMgrEventSink) { *c = 21; return p->QueryInterface(iid, (void**)&mgrSink); }
        *c = 22;
        return p->QueryInterface(iid, (void**)&focusSink);
    }
    HRESULT STDMETHODCALLTYPE UnadviseSink(DWORD c) override {
        if (c == 21) { mgrSink->Release(); mgrSink = nullptr; } else { focusSink->Release(); focusSink = nullptr; }
        return S_OK;
    }
} mgrSource;
struct UiMgr : Static<Stub_ITfUIElementMgr, mgrQuery, &mgrRefs> {
    HRESULT STDMETHODCALLTYPE BeginUIElement(ITfUIElement* e, WINBOOL* show, DWORD* id) override { CHECK(!element); element = e; e->AddRef(); *show = !uiless; *id = 31; return S_OK; }
    HRESULT STDMETHODCALLTYPE UpdateUIElement(DWORD) override { CHECK(element); return S_OK; }
    HRESULT STDMETHODCALLTYPE EndUIElement(DWORD) override { CHECK(element); element->Release(); element = nullptr; return S_OK; }
} uiMgr;
struct Bar : Static<Stub_ITfLangBarItemMgr, mgrQuery, &mgrRefs> {
    HRESULT STDMETHODCALLTYPE AddItem(ITfLangBarItem* p) override { return ((IUnknown*)p)->QueryInterface(IID_ITfLangBarItemButton_, (void**)&langButton); }
    HRESULT STDMETHODCALLTYPE RemoveItem(ITfLangBarItem*) override { langButton->Release(); langButton = nullptr; return S_OK; }
} bar;

template <class T> static HRESULT give(T& o, void** out) { o.AddRef(); *out = &o; return S_OK; }
static HRESULT ctxQuery(REFIID iid, void** out) {
    if (iid == IID_ITfContext) return give(context, out);
    if (iid == IID_ITfInsertAtSelection) return give(insertAt, out);
    if (iid == IID_ITfContextComposition) return give(contextComposition, out);
    if (iid == IID_ITfSource) return give(ctxSource, out);
    if (iid == IID_ITfCompartmentMgr) return give(ctxCompartments, out);
    *out = nullptr;
    return E_NOINTERFACE;
}
static HRESULT mgrQuery(REFIID iid, void** out) {
    if (iid == IID_ITfThreadMgr) return give(mgr, out);
    if (iid == IID_ITfKeystrokeMgr) return give(keys, out);
    if (iid == IID_ITfSource) return give(mgrSource, out);
    if (iid == IID_ITfCompartmentMgr) return give(mgrCompartments, out);
    if (iid == IID_ITfUIElementMgr) return give(uiMgr, out);
    if (iid == IID_ITfLangBarItemMgr) return give(bar, out);
    *out = nullptr;
    return E_NOINTERFACE;
}

// ---- 操作
static void pump(int ms = 0) {
    DWORD end = GetTickCount() + ms;
    do {
        while (!pending.empty()) { ITfEditSession* s = pending.front(); pending.pop_front(); s->DoEditSession(2); s->Release(); }
        if (layoutDirty) { layoutDirty = false; if (layoutSink) layoutSink->OnLayoutChange(&context, LC_CHANGE, &view); }
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        if (ms) Sleep(5);
    } while ((int)(end - GetTickCount()) > 0);
}

static void setKey(int vk, bool on) { BYTE k[256]; GetKeyboardState(k); k[vk] = on ? 0x80 : 0; SetKeyboardState(k); }

static bool press(int vk) {  // 回傳有沒有被輸入法吃掉；沒被吃掉的字元就由程式自己插入
    BOOL e = FALSE, e2 = FALSE;
    keySink->OnTestKeyDown(&context, vk, 0, &e);
    if (e) { keySink->OnKeyDown(&context, vk, 0, &e2); CHECK(e2); }
    BOOL up;
    keySink->OnTestKeyUp(&context, vk, 0, &up);
    CHECK(!up);
    return e;
}

static void type(const char* s) {
    for (; *s; ++s) {
        char c = *s;
        const char* sh = strchr(")!@#$%^&*(", c);
        int vk = c >= 'a' && c <= 'z' ? c - 32 : sh ? '0' + int(sh - ")!@#$%^&*(") : c == ',' ? VK_OEM_COMMA : c == '\b' ? VK_BACK : c == '\x1b' ? VK_ESCAPE : c == '\n' ? VK_RETURN : c;
        if (sh) { setKey(VK_SHIFT, true); BOOL e; keySink->OnTestKeyDown(&context, VK_SHIFT, 0, &e); CHECK(!e); }
        if (!press(vk) && c >= ' ') { text.insert(selStart++, 1, c); layoutDirty = true; }
        if (sh) { setKey(VK_SHIFT, false); BOOL e; keySink->OnTestKeyUp(&context, VK_SHIFT, 0, &e); }
        pump();
    }
}

static HWND popup() {
    HWND h = nullptr;
    while ((h = FindWindowExW(nullptr, h, L"QuickIME.Candidates", nullptr)))
        if (IsWindowVisible(h)) return h;
    return nullptr;
}

// 選字表不可遮住正在輸入的文字
static bool clearOfText() {
    HWND h = popup();
    if (!h) return false;
    RECT w, i, t = compStart >= 0 ? charRect(compStart, compEnd) : charRect(selStart, selStart);
    if (t.right == t.left) ++t.right;
    GetWindowRect(h, &w);
    return !IntersectRect(&i, &w, &t);
}

static void reset() { type("\x1b\x1b"); text.clear(); selStart = 0; layoutDirty = true; pump(); }

static LRESULT CALLBACK appProc(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        HFONT f = CreateFontW(-22, 0, 0, 0, 0, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Microsoft JhengHei UI");
        HGDIOBJ o = SelectObject(dc, f);
        SetBkMode(dc, TRANSPARENT);
        for (int i = 0; i < (int)text.size(); ++i) {
            int x = originX + (i % COLS) * CW, y = originY + (i / COLS) * CH;
            bool c = compStart >= 0 && i >= compStart && i < compEnd;
            SetTextColor(dc, c ? RGB(0, 90, 200) : 0);
            TextOutW(dc, x, y, &text[i], 1);
            if (c) { MoveToEx(dc, x, y + CH - 2, nullptr); LineTo(dc, x + CW, y + CH - 2); }
        }
        SelectObject(dc, o);
        DeleteObject(f);
        EndPaint(w, &ps);
        return 0;
    }
    return DefWindowProcW(w, m, a, b);
}

static int holdMs;
static void hold(const char* name) { if (holdMs) { printf("SHOT %s\n", name); fflush(stdout); pump(holdMs); } }

static DWORD WINAPI pressMenu(void* downs) {
    for (int i = 0; i < 100 && !FindWindowW(L"#32768", nullptr); ++i) Sleep(20);
    Sleep(holdMs ? holdMs : 200);
    for (int i = 0; i < *(int*)downs; ++i) PostMessageW(app, WM_KEYDOWN, VK_DOWN, 0);
    PostMessageW(app, WM_KEYDOWN, VK_RETURN, 0);
    return 0;
}

int main(int argc, char** argv) {
    holdMs = argc > 2 ? atoi(argv[2]) : 0;
    CoInitialize(nullptr);
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\QuickIME");
    WNDCLASSW wc = {};
    wc.lpfnWndProc = appProc;
    wc.lpszClassName = L"app";
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassW(&wc);
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    app = CreateWindowExW(WS_EX_TOPMOST, L"app", L"app", WS_POPUP | WS_VISIBLE, 0, 0, sw, sh, nullptr, nullptr, nullptr, nullptr);
    SetForegroundWindow(app);
    SetFocus(app);

    HMODULE dll = LoadLibraryA(argv[1]);
    if (!dll) { puts("cannot load dll"); return 2; }
    auto getClass = (HRESULT(WINAPI*)(REFCLSID, REFIID, void**))(void*)GetProcAddress(dll, "DllGetClassObject");
    auto canUnload = (HRESULT(WINAPI*)())(void*)GetProcAddress(dll, "DllCanUnloadNow");
    IClassFactory* cf;
    ITfTextInputProcessor* tip;
    CHECK(getClass(CLSID_QuickTip, IID_IClassFactory, (void**)&cf) == S_OK);
    CHECK(cf->CreateInstance(nullptr, IID_ITfTextInputProcessor, (void**)&tip) == S_OK);
    CHECK(tip->Activate(&mgr, 7) == S_OK);
    CHECK(openClose == 1 && keySink && mgrSink && focusSink && openSink && langButton);
    pump(50);

    scenario = "basic";
    type("o");
    CHECK(text == L"人" && compStart == 0 && popup() && clearOfText());
    type("f");
    CHECK(text == L"人火" && clearOfText());
    hold("basic");
    RECT r1, r2;
    GetWindowRect(popup(), &r1);
    type("2");
    CHECK(text == L"你" && compStart < 0);
    CHECK(clearOfText());  // 關聯字表也不可遮住游標
    hold("assoc");
    type("%");             // Shift+5
    CHECK(text.size() >= 2 && text[0] == L'你' && compStart < 0);
    text = L"你"; selStart = 1; type("\x1b");
    type("vd1\x1b");
    CHECK(text == L"你好");
    type("ab,");
    CHECK(text == L"你好明，" && !popup());
    type("abar1\x1b");
    CHECK(text == L"你好明，明昭");

    scenario = "follows text";
    reset();
    for (int i = 0; i < 10; ++i) type("ab1\x1b");
    type("of");
    GetWindowRect(popup(), &r2);
    CHECK(r2.left - r1.left == 10 * CW && r2.top == r1.top);
    originY += 100; layoutDirty = true; pump();  // 文件捲動
    GetWindowRect(popup(), &r1);
    CHECK(r1.top == r2.top + 100 && clearOfText());
    originY -= 100;

    scenario = "never covers text anywhere";
    for (int single = 0; single < 2; ++single) {
        DWORD v = single;
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\QuickIME", L"single_column", REG_DWORD, &v, 4);
        reset();
        mgrSink->OnSetFocus((ITfDocumentMgr*)1, (ITfDocumentMgr*)2);  // 重新載入設定
        for (originY = 0; originY < sh - CH; originY += 60)
            for (originX = 0; originX < sw; originX += 170) {
                type("of");
                RECT w;
                CHECK(clearOfText());
                GetWindowRect(popup(), &w);
                CHECK(w.left >= 0 && w.top >= 0 && w.right <= sw && w.bottom <= sh);
                CHECK((w.right - w.left < w.bottom - w.top) && (!single || w.bottom - w.top > 400));
                if (single && originY > sh - 100 && originX == 170) hold("bottom");
                reset();
            }
    }
    originX = 60; originY = 80;
    DWORD zero = 0, one = 1;
    RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\QuickIME", L"single_column", REG_DWORD, &zero, 4);
    RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\QuickIME", L"dark", REG_DWORD, &one, 4);
    mgrSink->OnSetFocus((ITfDocumentMgr*)1, (ITfDocumentMgr*)2);

    scenario = "layout arrives later";
    noLayout = true;
    type("of");
    CHECK(text == L"人火" && clearOfText());
    hold("dark");
    type("2");
    CHECK(text == L"你" && clearOfText());
    noLayout = false;
    reset();

    scenario = "async edit sessions, fast typing";
    asyncEdit = true;
    for (int vk : {'O', 'F', '2', 'V', 'D', '1', 'A', 'B', 'A', 'R', '1'}) press(vk);
    pump();
    CHECK(text == L"你好明昭" && compStart < 0);
    asyncEdit = false;
    reset();

    scenario = "app gives no / useless position";
    noExt = true;
    type("of");
    CHECK(popup() && text == L"人火");
    noExt = false;
    reset();
    wholeWindow = true;
    type("of2");
    CHECK(popup() && text == L"你");
    wholeWindow = false;
    reset();

    scenario = "app rejects composition";
    rejectComp = true;
    type("of2\x1bvd1");
    CHECK(text == L"你好");
    rejectComp = false;
    reset();

    scenario = "game draws candidates itself";
    uiless = true;
    type("of");
    CHECK(element && !popup());
    if (element) {
        CandidateListUIElement* list = nullptr;
        CHECK(element->QueryInterface(IID_ITfCandidateListUIElement_, (void**)&list) == S_OK);
        UINT n = 0, pages = 0, idx[2] = {9, 9};
        BSTR s = nullptr;
        CHECK(list->GetCount(&n) == S_OK && n > 9);
        CHECK(list->GetPageIndex(idx, 2, &pages) == S_FALSE && pages == (n + 8) / 9 && idx[0] == 0 && idx[1] == 9);
        CHECK(list->GetString(1, &s) == S_OK && !lstrcmpW(s, L"你"));
        SysFreeString(s);
        CHECK(list->GetString(n, &s) == E_INVALIDARG);
        list->Release();
    }
    type("2");
    CHECK(text == L"你");
    uiless = false;
    reset();
    CHECK(!element);

    scenario = "keys the app must keep";
    CHECK(!press(VK_LEFT) && !press(VK_RETURN) && !press(VK_BACK) && !press('5') && !press(VK_SPACE) && !press(VK_F5));
    type("o");
    CHECK(press(VK_LEFT) && text == L"人");  // 組字中不放行方向鍵
    type("\b");
    CHECK(text.empty() && compStart < 0 && !popup());
    setKey(VK_CONTROL, true);
    CHECK(!press('C') && !press('V'));
    setKey(VK_CONTROL, false);
    setKey(VK_SHIFT, true);
    CHECK(!press('A'));
    setKey(VK_SHIFT, false);
    type("of2");
    CHECK(popup() && !press(VK_RETURN) && !popup());  // Enter 送出聊天：關聯字表要消失且不吃 Enter
    reset();
    kbDisabled = 1;                                     // 密碼欄
    CHECK(!press('A') && !popup());
    kbDisabled = 0;

    scenario = "caps lock";  // CapsLock 亮着時仍可打中文
    BYTE ks[256];
    GetKeyboardState(ks); ks[VK_CAPITAL] = 1; SetKeyboardState(ks);
    CHECK(GetKeyState(VK_CAPITAL) & 1);
    type("of2");
    CHECK(text == L"你");
    type("!");               // 關聯字
    CHECK(text.size() > 1);
    type("\x1b");
    setKey(VK_SHIFT, true);
    CHECK(!press('A'));      // Shift+字母仍是英文
    setKey(VK_SHIFT, false);
    reset();
    GetKeyboardState(ks); ks[VK_CAPITAL] = 0; SetKeyboardState(ks);

    scenario = "toggle";
    BOOL e;
    auto shiftTap = [&] { setKey(VK_SHIFT, true); keySink->OnTestKeyDown(&context, VK_SHIFT, 0, &e); setKey(VK_SHIFT, false); keySink->OnTestKeyUp(&context, VK_SHIFT, 0, &e); pump(); };
    type("o");
    shiftTap();
    CHECK(openClose == 0 && text.empty() && compStart < 0 && !popup() && !press('A'));
    shiftTap();
    CHECK(openClose == 1);
    openClose = 0; openSink->OnChange(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE);  // 系統的 Ctrl+Space
    CHECK(!press('A'));
    RECT area = {};
    langButton->OnClick(LBI_CLK_LEFT, {0, 0}, &area);
    CHECK(openClose == 1 && press('A'));
    BSTR label = nullptr;
    HICON icon = nullptr;
    CHECK(langButton->GetText(&label) == S_OK && !lstrcmpW(label, L"繁"));
    CHECK(langButton->GetIcon(&icon) == S_OK && icon);
    SysFreeString(label);
    DestroyIcon(icon);
    reset();

    // 右鍵選單：按「下」幾次再按 Enter
    auto menu = [&](int downs) {
        HANDLE th = CreateThread(nullptr, 0, pressMenu, &downs, 0, nullptr);
        if (holdMs) { puts("SHOT menu"); fflush(stdout); }
        RECT area = {};
        langButton->OnClick(LBI_CLK_RIGHT, {300, 300}, &area);
        WaitForSingleObject(th, 5000);
        CloseHandle(th);
        pump(50);
    };
    scenario = "simplified output";
    {
        auto label = [] { BSTR b = nullptr; langButton->GetText(&b); std::wstring s = b ? b : L""; SysFreeString(b); return s; };
        auto setting = [] { DWORD v = 99, n = 4; RegGetValueW(HKEY_CURRENT_USER, L"Software\\QuickIME", L"simplified", RRF_RT_REG_DWORD, nullptr, &v, &n); return v; };
        auto hotkey = [&](int vk, LPARAM lp) {
            BOOL t = FALSE, k = FALSE;
            setKey(VK_CONTROL, true);
            keySink->OnTestKeyDown(&context, vk, lp, &t);
            if (t) keySink->OnKeyDown(&context, vk, lp, &k);
            setKey(VK_CONTROL, false);
            pump();
            return t && k;
        };
        const LPARAM grave = 0x29 << 16;
        CHECK(label() == L"繁");
        type("abar1");                                   // 預設輸出繁體
        reset();
        CHECK(hotkey(VK_OEM_3, grave) && label() == L"簡" && setting() == 1);
        HICON icon2 = nullptr;
        CHECK(langButton->GetIcon(&icon2) == S_OK && icon2);
        DestroyIcon(icon2);
        type("yr");
        hold("simplified");                              // 選字表仍為繁體
        reset();
        uiless = true;
        type("of");
        CandidateListUIElement* list = nullptr;
        CHECK(element && element->QueryInterface(IID_ITfCandidateListUIElement_, (void**)&list) == S_OK);
        if (list) {
            BSTR s = nullptr;
            CHECK(list->GetString(6, &s) == S_OK && !lstrcmpW(s, L"無"));
            SysFreeString(s);
            list->Release();
        }
        type("7");
        CHECK(text == L"无");
        uiless = false;
        reset();
        type("of7");
        CHECK(text == L"无" && popup());                 // 仍有「無」的關聯字
        type("!");
        CHECK(text.size() >= 2);
        reset();
        type("o");                                        // 組字途中切換，不影響正在打的字
        CHECK(hotkey(VK_OEM_3, grave) && text == L"人" && label() == L"繁" && setting() == 0);
        type("f7");
        CHECK(text == L"無");
        reset();
        CHECK(hotkey(VK_OEM_8, grave) && label() == L"簡");        // 英式鍵盤：同一位置，不同鍵碼
        CHECK(!hotkey(VK_OEM_3, 0x28 << 16) && label() == L"簡");  // 英式鍵盤的 ' 鍵不是
        CHECK(hotkey(VK_OEM_3, grave | (1 << 30)) && label() == L"簡");  // 按住不放
        shiftTap();
        CHECK(label() == L"英" && !hotkey(VK_OEM_3, grave));       // 英文模式留給程式使用
        shiftTap();
        CHECK(label() == L"簡");
        DWORD off = 0;                                              // 別的程式切換了：取得焦點時跟上
        RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\QuickIME", L"simplified", REG_DWORD, &off, 4);
        mgrSink->OnSetFocus((ITfDocumentMgr*)1, (ITfDocumentMgr*)2);
        CHECK(label() == L"繁");
        reset();
        menu(3);
        CHECK(label() == L"簡" && setting() == 1);
        menu(2);
        CHECK(label() == L"繁" && setting() == 0);
    }

    scenario = "handwriting lookup";
    {
        auto box = [] { HWND h = FindWindowW(L"QuickIME.Lookup", nullptr); return h && IsWindowVisible(h) ? h : nullptr; };
        auto hotkey = [&](LPARAM extra = 0) {
            BOOL t = FALSE, k = FALSE;
            PostMessageW(app, WM_NULL, 0, 0);  // 讓訊息時間前進
            pump(40);
            setKey(VK_MENU, true);
            keySink->OnTestKeyDown(&context, VK_OEM_3, (0x29 << 16) | extra, &t);
            if (t) keySink->OnKeyDown(&context, VK_OEM_3, (0x29 << 16) | extra, &k);
            setKey(VK_MENU, false);
            pump(20);
            return t && k;
        };
        auto drawing = [&](std::vector<std::vector<POINT>> strokes) {
            for (auto& s : strokes) {
                SendMessageW(box(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(s[0].x + 30, s[0].y + 60));
                for (auto& p : s) SendMessageW(box(), WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(p.x + 30, p.y + 60));
                SendMessageW(box(), WM_LBUTTONUP, 0, MAKELPARAM(s.back().x + 30, s.back().y + 60));
            }
            pump();
        };
        auto result = [&] { wchar_t t[400] = L""; GetWindowTextW(box(), t, 400); return std::wstring(t); };
        const std::vector<std::vector<POINT>> ming = {{{20, 40}, {22, 120}}, {{20, 42}, {70, 38}, {68, 118}}, {{24, 78}, {66, 76}}, {{24, 116}, {68, 114}},
            {{110, 25}, {108, 100}, {90, 150}}, {{110, 27}, {170, 25}, {168, 145}, {150, 138}}, {{112, 60}, {166, 58}}, {{110, 95}, {166, 92}}};
        CHECK(!box() && hotkey() && box() && GetForegroundWindow() == app);
        hold("lookup_empty");
        drawing(ming);
        CHECK(result().find(L"手寫查碼|明 日月 AB") == 0);
        CHECK(GetForegroundWindow() == app && text.empty());       // 不搶焦點，也不影響文件
        type("ab");                                                 // 開着方框照樣可以打字
        CHECK(popup() && clearOfText());
        RECT b, c, overlap;
        GetWindowRect(box(), &b);
        GetWindowRect(popup(), &c);
        CHECK(!IntersectRect(&overlap, &b, &c));
        hold("lookup");
        type("1");
        CHECK(text == L"明");
        CHECK(press(VK_ESCAPE) && !box());                          // Esc 先關方框
        CHECK(popup());                                             // 關聯字表仍在
        reset();
        CHECK(!press(VK_ESCAPE));                                   // 方框關了，Esc 還給程式
        CHECK(hotkey() && box() && result() == L"手寫查碼");       // 重開時是空白的
        drawing({ming[0], ming[1], ming[2], ming[3]});
        CHECK(result().find(L"日 日 A") != std::wstring::npos);
        auto clickAt = [&](int x, int y) { SendMessageW(box(), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y)); SendMessageW(box(), WM_LBUTTONUP, 0, MAKELPARAM(x, y)); pump(); };
        const std::wstring four = result();
        drawing({ming[4]});
        CHECK(result() != four);
        clickAt(60, 316);                                           // 復原一筆
        CHECK(result() == four);
        clickAt(200, 316);                                          // 清除
        CHECK(result() == L"手寫查碼");
        clickAt(450, 14);                                           // ✕
        CHECK(!box());
        CHECK(hotkey() && box() && hotkey(1 << 30) && box() && hotkey() && !box());  // 再按一次關閉；按住不放不會閃
        CHECK(hotkey() && box());
        focusSink->OnKillThreadFocus();                             // 切到別的程式
        CHECK(!box());
        menu(4);                                                    // 右鍵選單
        CHECK(box());
        CHECK(press(VK_ESCAPE) && !box());
        for (originY = 0; originY < sh - CH; originY += 90)         // 無論在哪裡打字都不遮住文字
            for (originX = 0; originX < sw; originX += 310) {
                layoutDirty = true;
                hotkey();
                RECT t = charRect(selStart, selStart);
                ++t.right;
                GetWindowRect(box(), &b);
                CHECK(!IntersectRect(&overlap, &b, &t) && b.left >= 0 && b.top >= 0 && b.right <= sw && b.bottom <= sh);
                press(VK_ESCAPE);
            }
        originX = 60; originY = 80;
        shiftTap();
        CHECK(!hotkey() && !box());                                 // 英文模式留給程式
        shiftTap();
        reset();
    }

    scenario = "interruptions";
    type("of");
    if (compObj) {  // 使用者點了別處，程式終止組字
        ITfComposition* c = compObj;
        ITfCompositionSink* s = compSink;
        c->AddRef(); s->AddRef();
        s->OnCompositionTerminated(2, c);
        compStart = -1; compObj = nullptr; compSink = nullptr;
        s->Release(); s->Release(); c->Release(); c->Release();
    }
    CHECK(text.empty() && !popup());
    type("of");
    focusSink->OnKillThreadFocus(); pump();
    CHECK(text.empty() && compStart < 0 && !popup());

    scenario = "mouse";
    auto click = [&](int x, int y) { HWND h = popup(); SetCursorPos(0, 0); SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y)); SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(x, y)); pump(); };
    type("of");
    click(140, 60);  // 右欄第一格 = 6
    CHECK(text == L"焦" && GetForegroundWindow() == app);
    type("\x1b");
    type("of");
    HWND h = popup();
    GetWindowRect(h, &r1);
    SetCursorPos(r1.right - 3, r1.bottom - 3);  // 拉右下角
    SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(r1.right - r1.left - 3, r1.bottom - r1.top - 3));
    SetCursorPos(r1.right + 117, r1.bottom + 97);
    SendMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, 0);
    SendMessageW(h, WM_LBUTTONUP, 0, 0);
    pump();
    GetWindowRect(popup(), &r2);
    CHECK(r2.right - r2.left == r1.right - r1.left + 120 && r2.bottom - r2.top == r1.bottom - r1.top + 100 && clearOfText());
    hold("resized");
    reset();
    type("of");
    GetWindowRect(popup(), &r1);
    CHECK(EqualRect(&r1, &r2) || r1.right - r1.left == r2.right - r2.left);  // 大小有記住

    scenario = "deactivate while composing";
    tip->Deactivate();
    pump();
    CHECK(text.empty() && compStart < 0 && !popup());
    CHECK(!keySink && !mgrSink && !focusSink && !openSink && !layoutSink && !langButton && !element);
    CHECK(tip->Activate(&mgr, 7) == S_OK);  // 可以再次啟用
    type("ab1");
    CHECK(text == L"明");
    asyncEdit = true;                         // 停用時仍有工作階段未執行
    press('O');
    tip->Deactivate();
    pump();
    asyncEdit = false;
    CHECK(tip->Release() == 0);
    cf->Release();
    if (compObj) { compObj->Release(); compObj = nullptr; }
    CHECK(ctxRefs == 0);
    CHECK(mgrRefs == 0);
    CHECK(liveRanges == 0);
    CHECK(canUnload() == S_OK);
    FreeLibrary(dll);

    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\QuickIME");
    printf("%s: %d checks, %d failures (%d-bit)\n", failures ? "FAILED" : "all host tests passed", checks, failures, (int)sizeof(void*) * 8);
    return failures != 0;
}
