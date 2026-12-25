#include "tip.h"

#include <algorithm>
#include <new>

namespace {

const GUID kUiElementGuid = {0x3f1d5c0e, 0x8a57, 0x4c0b, {0x9b, 0x1e, 0x52, 0xd3, 0x6a, 0x07, 0xc4, 0x91}};

const GUID kLookupKeyGuid = {0x7b0e2f4a, 0x1c93, 0x4d56, {0xa7, 0x28, 0x0e, 0x91, 0xbd, 0x35, 0x6c, 0xf2}};
constexpr int kGraveScan = 0x29;  // 數字 1 左邊的鍵

const wchar_t* wide(const std::u16string& s) { return reinterpret_cast<const wchar_t*>(s.c_str()); }

template <class T>
void drop(T*& p) {
    if (T* old = p) { p = nullptr; old->Release(); }
}

template <class T>
class Ref {  // 最小的 COM 指標
public:
    Ref() {}
    Ref(IUnknown* from, REFIID iid) { if (from) from->QueryInterface(iid, (void**)&p_); }
    ~Ref() { drop(p_); }
    Ref(const Ref&) = delete;
    Ref& operator=(const Ref&) = delete;
    T** out() { drop(p_); return &p_; }
    T* get() const { return p_; }
    T* operator->() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }
private:
    T* p_ = nullptr;
};

HRESULT toBstr(const std::u16string& s, BSTR* out) {
    if (!out) return E_POINTER;
    *out = SysAllocStringLen(wide(s), (UINT)s.size());
    return *out ? S_OK : E_OUTOFMEMORY;
}

std::string_view resource(int id) {
    HRSRC r = FindResourceW(g_dll, MAKEINTRESOURCEW(id), (LPCWSTR)RT_RCDATA);
    if (!r) return {};
    return {(const char*)LockResource(LoadResource(g_dll, r)), SizeofResource(g_dll, r)};
}

bool getCompartment(IUnknown* owner, REFGUID guid, LONG& value) {
    Ref<ITfCompartmentMgr> mgr(owner, IID_ITfCompartmentMgr);
    Ref<ITfCompartment> c;
    VARIANT v;
    VariantInit(&v);
    if (!mgr || FAILED(mgr->GetCompartment(guid, c.out())) || c->GetValue(&v) != S_OK || v.vt != VT_I4) return false;
    value = v.lVal;
    return true;
}

void setCompartment(IUnknown* owner, TfClientId id, REFGUID guid, LONG value) {
    Ref<ITfCompartmentMgr> mgr(owner, IID_ITfCompartmentMgr);
    Ref<ITfCompartment> c;
    if (!mgr || FAILED(mgr->GetCompartment(guid, c.out()))) return;
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_I4;
    v.lVal = value;
    c->SetValue(id, &v);
}

DWORD advise(IUnknown* source, REFIID iid, IUnknown* sink) {
    Ref<ITfSource> s(source, IID_ITfSource);
    DWORD cookie = TF_INVALID_COOKIE;
    if (!s || FAILED(s->AdviseSink(iid, sink, &cookie))) return TF_INVALID_COOKIE;
    return cookie;
}

void unadvise(IUnknown* source, DWORD& cookie) {
    if (cookie == TF_INVALID_COOKIE) return;
    Ref<ITfSource> s(source, IID_ITfSource);
    if (s) s->UnadviseSink(cookie);
    cookie = TF_INVALID_COOKIE;
}

bool down(int vk) { return GetKeyState(vk) & 0x8000; }

bool isModifier(WPARAM vk) {
    return (vk >= VK_SHIFT && vk <= VK_MENU) || (vk >= VK_LSHIFT && vk <= VK_RMENU) || vk == VK_LWIN ||
           vk == VK_RWIN || vk == VK_CAPITAL || vk == VK_NUMLOCK || vk == VK_SCROLL;
}

// 依實體位置判斷「`」鍵，因為英式等鍵盤的虛擬鍵碼不同。
bool isGrave(WPARAM vk, LPARAM lp, int modifier) {
    for (int m : {VK_CONTROL, VK_MENU, VK_SHIFT, VK_LWIN, VK_RWIN})
        if (down(m) != (m == modifier)) return false;
    const int scan = (lp >> 16) & 0xFF;
    return scan ? scan == kGraveScan : vk == VK_OEM_3;
}
bool isConvertHotkey(WPARAM vk, LPARAM lp) { return isGrave(vk, lp, VK_CONTROL); }
bool isLookupHotkey(WPARAM vk, LPARAM lp) { return isGrave(vk, lp, VK_MENU); }

Key translate(WPARAM vk) {
    const bool shift = down(VK_SHIFT);
    if (down(VK_CONTROL)) return {Key::Other};
    if (vk >= 'A' && vk <= 'Z') {
        if (shift) return {Key::Other};  // Shift+字母 = 直接打英文；CapsLock 不影響中文輸入
        return {Key::Letter, (char)(vk - 'A' + 'a')};
    }
    if (vk >= '0' && vk <= '9') return shift ? Key{Key::Punct, ")!@#$%^&*("[vk - '0']} : Key{Key::Digit, (char)vk};
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return {Key::Digit, (char)('0' + vk - VK_NUMPAD0)};
    static const struct { WPARAM vk; char normal, shifted; } oem[] = {
        {VK_OEM_COMMA, ',', '<'}, {VK_OEM_PERIOD, '.', '>'}, {VK_OEM_1, ';', ':'}, {VK_OEM_2, '/', '?'},
        {VK_OEM_4, '[', '{'}, {VK_OEM_6, ']', '}'}, {VK_OEM_5, '\\', '|'}, {VK_OEM_7, '\'', '"'},
        {VK_OEM_MINUS, '-', '_'}, {VK_OEM_PLUS, '=', '+'}, {VK_OEM_3, '`', '~'},
    };
    for (auto& o : oem)
        if (o.vk == vk) return {Key::Punct, shift ? o.shifted : o.normal};
    switch (vk) {
        case VK_SPACE: return {Key::Space};
        case VK_RETURN: return {Key::Enter};
        case VK_BACK: return {Key::Back};
        case VK_ESCAPE: return {Key::Esc};
        case VK_PRIOR: return {Key::PageUp};
        case VK_NEXT: return {Key::PageDown};
    }
    return {Key::Other};
}

class EditSession final : public ITfEditSession {
public:
    explicit EditSession(std::function<void(TfEditCookie)> f) : f_(std::move(f)) {}
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = iid == IID_IUnknown || iid == IID_ITfEditSession ? this : nullptr;
        if (!*out) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
    STDMETHODIMP_(ULONG) Release() override {
        LONG n = InterlockedDecrement(&refs_);
        if (!n) delete this;
        return n;
    }
    STDMETHODIMP DoEditSession(TfEditCookie ec) override { f_(ec); return S_OK; }

private:
    LONG refs_ = 1;
    std::function<void(TfEditCookie)> f_;
};

}  // namespace

// ---------------------------------------------------------------- 工作列上的「繁／簡／英」按鈕

class LangButton final : public LangBarItemButton, public ITfSource {
public:
    explicit LangButton(TextService* s) : service_(s) {}
    void detach() { service_ = nullptr; }
    void update() { if (sink_) sink_->OnUpdate(LBI_ICON | LBI_TEXT | LBI_TOOLTIP); }

    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == IID_IUnknown || iid == IID_ITfLangBarItem_ || iid == IID_ITfLangBarItemButton_)
            *out = static_cast<LangBarItemButton*>(this);
        else if (iid == IID_ITfSource) *out = static_cast<ITfSource*>(this);
        else { *out = nullptr; return E_NOINTERFACE; }
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
    STDMETHODIMP_(ULONG) Release() override {
        LONG n = InterlockedDecrement(&refs_);
        if (!n) delete this;
        return n;
    }

    STDMETHODIMP GetInfo(TF_LANGBARITEMINFO* info) override {
        if (!info) return E_POINTER;
        *info = {};
        info->clsidService = CLSID_QuickTip;
        info->guidItem = GUID_LBI_INPUTMODE_;  // Windows 8 起只有這個項目會顯示在工作列
        info->dwStyle = LBI_STYLE_BUTTON | LBI_STYLE_SHOWNINTRAY;
        lstrcpynW(info->szDescription, kImeName, 32);
        return S_OK;
    }
    STDMETHODIMP GetStatus(DWORD* status) override { *status = 0; return S_OK; }
    STDMETHODIMP Show(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP GetTooltipString(BSTR* text) override {
        return toBstr(!chinese() ? u"速成輸入法：英文（右鍵開啟設定）"
                      : simplified() ? u"速成輸入法：輸出簡體（右鍵開啟設定）"
                                     : u"速成輸入法：輸出繁體（右鍵開啟設定）", text);
    }
    STDMETHODIMP OnClick(LbiClick click, POINT pt, const RECT*) override {
        if (!service_) return S_OK;
        if (click == LBI_CLK_LEFT) service_->toggleChinese();
        else service_->showMenu(pt);
        return S_OK;
    }
    STDMETHODIMP InitMenu(IUnknown*) override { return S_OK; }
    STDMETHODIMP OnMenuSelect(UINT) override { return S_OK; }
    STDMETHODIMP GetIcon(HICON* icon) override {  // 由呼叫者銷毀
        *icon = (HICON)LoadImageW(g_dll, MAKEINTRESOURCEW(!chinese() ? IDI_ENGLISH : simplified() ? IDI_SIMPLIFIED : IDI_TRADITIONAL), IMAGE_ICON,
                                  GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
        return *icon ? S_OK : E_FAIL;
    }
    STDMETHODIMP GetText(BSTR* text) override { return toBstr(!chinese() ? u"英" : simplified() ? u"簡" : u"繁", text); }

    STDMETHODIMP AdviseSink(REFIID iid, IUnknown* sink, DWORD* cookie) override {
        if (iid != IID_ITfLangBarItemSink_) return CONNECT_E_CANNOTCONNECT;
        if (sink_) return CONNECT_E_ADVISELIMIT;
        *cookie = 1;
        return sink->QueryInterface(IID_ITfLangBarItemSink_, (void**)&sink_);
    }
    STDMETHODIMP UnadviseSink(DWORD) override {
        if (!sink_) return CONNECT_E_NOCONNECTION;
        drop(sink_);
        return S_OK;
    }

private:
    ~LangButton() { drop(sink_); }
    bool chinese() const { return service_ && service_->chinese(); }
    bool simplified() const { return service_ && service_->simplified(); }
    LONG refs_ = 1;
    TextService* service_;
    LangBarItemSink* sink_ = nullptr;
};

// ---------------------------------------------------------------- 生命週期

TextService::TextService() : window_(*this, cfg_), lookup_(engine_, cfg_) { InterlockedIncrement(&g_objects); }

TextService::~TextService() { InterlockedDecrement(&g_objects); }

STDMETHODIMP TextService::QueryInterface(REFIID iid, void** out) {
    if (!out) return E_POINTER;
    if (iid == IID_IUnknown || iid == IID_ITfTextInputProcessor) *out = static_cast<ITfTextInputProcessor*>(this);
    else if (iid == IID_ITfThreadMgrEventSink) *out = static_cast<ITfThreadMgrEventSink*>(this);
    else if (iid == IID_ITfThreadFocusSink) *out = static_cast<ITfThreadFocusSink*>(this);
    else if (iid == IID_ITfKeyEventSink) *out = static_cast<ITfKeyEventSink*>(this);
    else if (iid == IID_ITfCompositionSink) *out = static_cast<ITfCompositionSink*>(this);
    else if (iid == IID_ITfCompartmentEventSink) *out = static_cast<ITfCompartmentEventSink*>(this);
    else if (iid == IID_ITfTextLayoutSink_) *out = static_cast<TextLayoutSink*>(this);
    else if (iid == IID_ITfUIElement || iid == IID_ITfCandidateListUIElement_)
        *out = static_cast<CandidateListUIElement*>(this);
    else { *out = nullptr; return E_NOINTERFACE; }
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) TextService::AddRef() { return InterlockedIncrement(&refs_); }

STDMETHODIMP_(ULONG) TextService::Release() {
    LONG n = InterlockedDecrement(&refs_);
    if (!n) delete this;
    return n;
}

STDMETHODIMP TextService::Activate(ITfThreadMgr* mgr, TfClientId id) {
    if (!mgr) return E_INVALIDARG;
    mgr_ = mgr;
    mgr_->AddRef();
    id_ = id;
    engine_.setTable(resource(IDR_TABLE));
    engine_.setPhrases(resource(IDR_PHRASES));
    simplifier_.setTable(resource(IDR_SIMPLIFIED));
    loadUserTable();
    applySettings();

    Ref<ITfKeystrokeMgr> keys(mgr_, IID_ITfKeystrokeMgr);
    if (!keys || FAILED(keys->AdviseKeyEventSink(id_, static_cast<ITfKeyEventSink*>(this), TRUE))) {
        Deactivate();
        return E_FAIL;
    }
    // 許多程式不會把 Alt 組合鍵當成一般按鍵交來，要登記為保留鍵才收得到
    const UINT grave = MapVirtualKeyW(kGraveScan, MAPVK_VSC_TO_VK);
    lookupKey_ = {grave ? grave : VK_OEM_3, TF_MOD_ALT};
    keys->PreserveKey(id_, kLookupKeyGuid, &lookupKey_, L"手寫查碼", 4);

    threadMgrCookie_ = advise(mgr_, IID_ITfThreadMgrEventSink, static_cast<ITfThreadMgrEventSink*>(this));
    focusCookie_ = advise(mgr_, IID_ITfThreadFocusSink, static_cast<ITfThreadFocusSink*>(this));

    // 中／英狀態放在系統的「開關」隔間：Ctrl+Space 等系統熱鍵改的就是它
    {
        Ref<ITfCompartmentMgr> cm(mgr_, IID_ITfCompartmentMgr);
        Ref<ITfCompartment> open;
        if (cm && SUCCEEDED(cm->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, open.out())))
            openCookie_ = advise(open.get(), IID_ITfCompartmentEventSink, static_cast<ITfCompartmentEventSink*>(this));
    }
    setChinese(true);

    button_ = new (std::nothrow) LangButton(this);
    Ref<ITfLangBarItemMgr> bar(mgr_, IID_ITfLangBarItemMgr);
    if (button_ && bar) bar->AddItem(reinterpret_cast<ITfLangBarItem*>(static_cast<LangBarItemButton*>(button_)));
    return S_OK;
}

STDMETHODIMP TextService::Deactivate() {
    if (!mgr_) return S_OK;
    abort();
    watchLayout(nullptr);
    window_.destroy();
    lookup_.destroy();
    drop(uiCtx_);
    drop(comp_);
    if (button_) {
        button_->detach();
        Ref<ITfLangBarItemMgr> bar(mgr_, IID_ITfLangBarItemMgr);
        if (bar) bar->RemoveItem(reinterpret_cast<ITfLangBarItem*>(static_cast<LangBarItemButton*>(button_)));
        drop(button_);
    }
    if (openCookie_ != TF_INVALID_COOKIE) {
        Ref<ITfCompartmentMgr> cm(mgr_, IID_ITfCompartmentMgr);
        Ref<ITfCompartment> open;
        if (cm && SUCCEEDED(cm->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, open.out())))
            unadvise(open.get(), openCookie_);
    }
    unadvise(mgr_, focusCookie_);
    unadvise(mgr_, threadMgrCookie_);
    Ref<ITfKeystrokeMgr> keys(mgr_, IID_ITfKeystrokeMgr);
    if (keys) {
        keys->UnpreserveKey(kLookupKeyGuid, &lookupKey_);
        keys->UnadviseKeyEventSink(id_);
    }
    drop(mgr_);
    id_ = TF_CLIENTID_NULL;
    return S_OK;
}

// 沙箱程式讀不到這個檔案，那時就只用內建碼表
void TextService::loadUserTable() {
    wchar_t path[MAX_PATH];
    DWORD n = ExpandEnvironmentStringsW(L"%APPDATA%\\QuickIME\\user.txt", path, MAX_PATH);
    if (!n || n > MAX_PATH) return;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    std::string text(std::min<DWORD>(GetFileSize(f, nullptr), 1 << 20), '\0');
    DWORD got = 0;
    if (!ReadFile(f, &text[0], (DWORD)text.size(), &got, nullptr)) got = 0;
    CloseHandle(f);
    text.resize(got);
    engine_.setUserTable(std::move(text));
}

void TextService::applySettings() {
    const int before = cfg_.simplified;
    cfg_.load();
    if (button_ && cfg_.simplified != before) button_->update();
    engine_.spacePages = cfg_.spacePages;
    engine_.fullWidthPunct = cfg_.punct;
    engine_.associate = cfg_.associate;
}

// ---------------------------------------------------------------- 中／英狀態

void TextService::setChinese(bool on) {
    chinese_ = on;
    if (!on) abort();
    LONG now = -1;
    if (!getCompartment(mgr_, GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, now) || (now != 0) != on)
        setCompartment(mgr_, id_, GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, on);
    if (button_) button_->update();
}

void TextService::setSimplified(bool on) {
    cfg_.load();  // 別的程式可能改過其他設定
    cfg_.simplified = on;
    cfg_.save();
    if (button_) button_->update();
}

void TextService::toggleChinese() { if (mgr_) setChinese(!chinese_); }

STDMETHODIMP TextService::OnChange(REFGUID guid) {
    LONG v;
    if (mgr_ && guid == GUID_COMPARTMENT_KEYBOARD_OPENCLOSE && getCompartment(mgr_, guid, v) && (v != 0) != chinese_)
        setChinese(v != 0);
    return S_OK;
}

// 單獨按一下 Shift（中間沒有別的鍵、沒有按住）才算切換，與 Microsoft 輸入法相同
void TextService::trackShift(WPARAM vk, bool isDown) {
    const bool shift = vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT;
    if (isDown) {
        if (!shift) { shiftAlone_ = false; return; }
        // 按住時會重複收到 KeyDown，時間以第一次為準
        if (!shiftAlone_ && !down(VK_CONTROL) && !down(VK_MENU)) { shiftAlone_ = true; shiftTime_ = GetTickCount(); }
        return;
    }
    if (!shift || !shiftAlone_) return;
    shiftAlone_ = false;
    if (cfg_.shiftToggle && GetTickCount() - shiftTime_ < 400) toggleChinese();
}

// ---------------------------------------------------------------- 按鍵

bool TextService::keyboardUsable(ITfContext* ctx) {
    if (!mgr_ || !ctx) return false;
    LONG v;  // 密碼欄等不接受輸入法的地方
    if (getCompartment(ctx, GUID_COMPARTMENT_KEYBOARD_DISABLED, v) && v) return false;
    if (getCompartment(ctx, GUID_COMPARTMENT_EMPTYCONTEXT, v) && v) return false;
    if (getCompartment(mgr_, GUID_COMPARTMENT_KEYBOARD_DISABLED, v) && v) return false;
    return true;
}

// 程式先問「要不要這個鍵」，答要才會真的交來 OnKeyDown；所以這裡用引擎的副本試，不改狀態。
STDMETHODIMP TextService::OnTestKeyDown(ITfContext* ctx, WPARAM vk, LPARAM lp, BOOL* eaten) {
    *eaten = FALSE;
    trackShift(vk, true);
    if (vk == VK_ESCAPE && lookup_.visible()) { *eaten = TRUE; return S_OK; }
    if (isModifier(vk) || !chinese_ || !keyboardUsable(ctx)) return S_OK;
    if (isConvertHotkey(vk, lp) || isLookupHotkey(vk, lp)) { *eaten = TRUE; return S_OK; }
    if (!down(VK_MENU) && !down(VK_LWIN) && !down(VK_RWIN)) {
        Engine probe = engine_;
        std::u16string ignored;
        *eaten = probe.handle(translate(vk), ignored);
    }
    if (!*eaten) simplifier_.forget();
    if (!*eaten && engine_.associating()) {  // 不選關聯字而繼續打別的
        engine_.reset();
        hideUi();
    }
    return S_OK;
}

STDMETHODIMP TextService::OnKeyDown(ITfContext* ctx, WPARAM vk, LPARAM lp, BOOL* eaten) {
    OnTestKeyDown(ctx, vk, lp, eaten);
    if (!*eaten) return S_OK;
    if (vk == VK_ESCAPE && lookup_.visible()) { lookup_.close(); return S_OK; }
    if (isLookupHotkey(vk, lp)) {
        if (!(lp & (1 << 30))) toggleLookup(ctx);
        return S_OK;
    }
    if (isConvertHotkey(vk, lp)) {
        if (!(lp & (1 << 30))) setSimplified(!cfg_.simplified);  // 按住不放時不要來回切換
        return S_OK;
    }
    std::u16string commit;
    engine_.handle(translate(vk), commit);
    commitAndRefresh(ctx, commit);
    return S_OK;
}

STDMETHODIMP TextService::OnPreservedKey(ITfContext* ctx, REFGUID guid, BOOL* eaten) {
    *eaten = guid == kLookupKeyGuid && chinese_;
    if (*eaten) toggleLookup(ctx);
    return S_OK;
}

STDMETHODIMP TextService::OnTestKeyUp(ITfContext*, WPARAM vk, LPARAM, BOOL* eaten) {
    *eaten = FALSE;
    trackShift(vk, false);
    return S_OK;
}

STDMETHODIMP TextService::OnKeyUp(ITfContext* ctx, WPARAM vk, LPARAM lp, BOOL* eaten) {
    return OnTestKeyUp(ctx, vk, lp, eaten);
}

void TextService::onPick(int i) {
    std::u16string commit;
    if (uiCtx_ && engine_.pick(i, commit)) commitAndRefresh(uiCtx_, commit);
}

void TextService::onTurnPage(int delta) {
    engine_.turnPage(delta);
    if (uiVisible_) showUi();
}

// ---------------------------------------------------------------- 焦點

STDMETHODIMP TextService::OnSetFocus(ITfDocumentMgr* now, ITfDocumentMgr* before) {
    if (now != before) {
        abort();
        hasAnchor_ = false;
        applySettings();  // 可能在別的程式裡改過設定
    }
    return S_OK;
}
STDMETHODIMP TextService::OnSetFocus(BOOL) { shiftAlone_ = false; return S_OK; }
STDMETHODIMP TextService::OnSetThreadFocus() { applySettings(); return S_OK; }
STDMETHODIMP TextService::OnKillThreadFocus() { shiftAlone_ = false; abort(); lookup_.close(); return S_OK; }

// ---------------------------------------------------------------- 組字

bool TextService::requestEdit(ITfContext* ctx, DWORD flags, Edit edit) {
    // 工作階段可能延後執行，期間要保住本物件和文件
    AddRef();
    ctx->AddRef();
    auto guard = std::shared_ptr<void>(nullptr, [this, ctx](void*) { ctx->Release(); Release(); });
    auto* s = new (std::nothrow) EditSession([this, guard, edit](TfEditCookie ec) { if (mgr_) edit(ec); });
    if (!s) return false;
    HRESULT hr = E_FAIL;
    const HRESULT asked = ctx->RequestEditSession(id_, s, flags, &hr);
    s->Release();
    return SUCCEEDED(asked) && SUCCEEDED(hr);
}

void TextService::commitAndRefresh(ITfContext* ctx, const std::u16string& chosen) {
    // 只在送出時轉換；引擎、選字表和關聯字一律使用繁體
    const std::u16string converted = simplifier_.convert(chosen);
    const std::u16string commit = cfg_.simplified ? converted : chosen;
    if (ctx != uiCtx_) {
        watchLayout(nullptr);
        drop(uiCtx_);
        uiCtx_ = ctx;
        ctx->AddRef();
    }
    // 當下就取好要顯示的字根：工作階段執行時可能已經打了下一個鍵
    const std::u16string preedit = engine_.radicals();
    requestEdit(ctx, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, [this, ctx, commit, preedit](TfEditCookie ec) {
        if (!commit.empty()) {
            if (beginComposition(ec, ctx)) {
                setCompositionText(ec, commit);
                endComposition(ec);
            } else {
                Ref<ITfInsertAtSelection> ins(ctx, IID_ITfInsertAtSelection);
                Ref<ITfRange> r;
                if (ins) ins->InsertTextAtSelection(ec, TF_IAS_NOQUERY, wide(commit), (LONG)commit.size(), r.out());
            }
        }
        if (!preedit.empty()) {
            if (beginComposition(ec, ctx)) setCompositionText(ec, preedit);
        } else if (comp_) {
            setCompositionText(ec, u"");
            endComposition(ec);
        }
        refreshUi(ec, ctx);
    });
}

bool TextService::beginComposition(TfEditCookie ec, ITfContext* ctx) {
    if (comp_) return true;
    Ref<ITfInsertAtSelection> ins(ctx, IID_ITfInsertAtSelection);
    Ref<ITfContextComposition> cc(ctx, IID_ITfContextComposition);
    Ref<ITfRange> at;
    if (!ins || !cc || FAILED(ins->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, nullptr, 0, at.out())) || !at) return false;
    return SUCCEEDED(cc->StartComposition(ec, at.get(), static_cast<ITfCompositionSink*>(this), &comp_)) && comp_;
}

void TextService::setCompositionText(TfEditCookie ec, const std::u16string& text) {
    Ref<ITfRange> r;
    if (!comp_ || FAILED(comp_->GetRange(r.out())) || FAILED(r->SetText(ec, 0, wide(text), (LONG)text.size()))) return;
    // 游標移到文字之後
    Ref<ITfContext> ctx;
    Ref<ITfRange> end;
    if (FAILED(r->GetContext(ctx.out())) || FAILED(r->Clone(end.out()))) return;
    end->Collapse(ec, TF_ANCHOR_END);
    TF_SELECTION sel = {};
    sel.range = end.get();
    sel.style.ase = TF_AE_NONE;
    ctx->SetSelection(ec, 1, &sel);
}

void TextService::endComposition(TfEditCookie ec) {
    if (ITfComposition* c = comp_) {
        comp_ = nullptr;  // 先清掉，才分得出「自己結束」和「被程式中斷」
        c->EndComposition(ec);
        c->Release();
    }
}

// 程式中斷了組字（例如用滑鼠點了別處）：別把字根留在文件裡
STDMETHODIMP TextService::OnCompositionTerminated(TfEditCookie ec, ITfComposition* comp) {
    if (!comp_ || comp != comp_) return S_OK;
    Ref<ITfRange> r;
    if (SUCCEEDED(comp->GetRange(r.out()))) r->SetText(ec, 0, L"", 0);
    drop(comp_);
    engine_.reset();
    simplifier_.forget();
    hideUi();
    return S_OK;
}

void TextService::abort() {
    simplifier_.forget();
    engine_.reset();
    hideUi();
    if (comp_ && uiCtx_)
        requestEdit(uiCtx_, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, [this](TfEditCookie ec) {
            if (!comp_ || !engine_.code().empty()) return;  // 等候期間又開始打字
            setCompositionText(ec, u"");
            endComposition(ec);
        });
}

// ---------------------------------------------------------------- 選字表

// 取得輸入中文字在螢幕上的範圍。pending = 程式還沒排好版，稍後會有 OnLayoutChange。
bool TextService::textRect(TfEditCookie ec, ITfContext* ctx, RECT& out, bool& pending) {
    pending = false;
    auto sane = [](const RECT& r) {
        if (r.bottom <= r.top || r.right < r.left) return false;
        // 有些程式不懂得回報，會給整個視窗的範圍
        MONITORINFO m = {};
        m.cbSize = sizeof m;
        HMONITOR mon = MonitorFromRect(&r, MONITOR_DEFAULTTONULL);
        return mon && GetMonitorInfoW(mon, &m) && r.bottom - r.top < (m.rcMonitor.bottom - m.rcMonitor.top) / 3;
    };
    Ref<ITfContextView> view;
    Ref<ITfRange> range;
    if (comp_) {
        comp_->GetRange(range.out());
    } else {
        TF_SELECTION sel = {};
        ULONG n = 0;
        if (ctx->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &n) == S_OK && n) *range.out() = sel.range;
    }
    if (range && SUCCEEDED(ctx->GetActiveView(view.out())) && view) {
        BOOL clipped;
        RECT r = {};
        HRESULT hr = view->GetTextExt(ec, range.get(), &r, &clipped);
        if (hr == TF_E_NOLAYOUT) pending = true;
        else if (SUCCEEDED(hr) && sane(r)) { out = r; return true; }
    }
    // 退而求其次：傳統的系統文字游標
    GUITHREADINFO g = {};
    g.cbSize = sizeof g;
    if (GetGUIThreadInfo(GetCurrentThreadId(), &g) && g.hwndCaret) {
        RECT r = g.rcCaret;
        MapWindowPoints(g.hwndCaret, nullptr, (POINT*)&r, 2);
        if (sane(r)) { out = r; return true; }
    }
    return false;
}

void TextService::refreshUi(TfEditCookie ec, ITfContext* ctx) {
    if (!engine_.active() || ctx != uiCtx_) { hideUi(); return; }
    RECT r;
    bool pending;
    if (textRect(ec, ctx, r, pending)) { anchor_ = r; hasAnchor_ = true; }
    else if (!pending) hasAnchor_ = false;
    watchLayout(ctx);
    showUi();
}

// 文字捲動、換行、視窗移動時，選字表跟着走
STDMETHODIMP TextService::OnLayoutChange(ITfContext* ctx, LayoutCode code, ITfContextView*) {
    if (code == LC_CHANGE && uiVisible_ && ctx == uiCtx_)
        requestEdit(ctx, TF_ES_ASYNCDONTCARE | TF_ES_READ, [this, ctx](TfEditCookie ec) {
            RECT r;
            bool pending;
            if (!uiVisible_ || ctx != uiCtx_ || !textRect(ec, ctx, r, pending)) return;
            if (hasAnchor_ && EqualRect(&r, &anchor_)) return;
            anchor_ = r;
            hasAnchor_ = true;
            showUi();
        });
    return S_OK;
}

HWND TextService::ownerOf(ITfContext* ctx) {
    HWND owner = nullptr;
    Ref<ITfContextView> view;
    if (ctx && SUCCEEDED(ctx->GetActiveView(view.out())) && view) view->GetWnd(&owner);
    return owner ? owner : GetFocus();
}

// ctx 可以是 nullptr（由選單開啟），那時用目前焦點所在的文件
void TextService::toggleLookup(ITfContext* ctx) {
    const LONG now = GetMessageTime();
    if (now && now == lookupTime_) return;  // 同一次按鍵可能經兩條途徑送來
    lookupTime_ = now;
    if (lookup_.visible()) { lookup_.close(); return; }
    abort();
    Ref<ITfDocumentMgr> doc;
    Ref<ITfContext> top;
    if (!ctx && SUCCEEDED(mgr_->GetFocus(doc.out())) && doc && SUCCEEDED(doc->GetTop(top.out()))) ctx = top.get();
    const bool asked = ctx && requestEdit(ctx, TF_ES_ASYNCDONTCARE | TF_ES_READ, [this, ctx](TfEditCookie ec) {
        RECT r;
        bool pending;
        const bool known = textRect(ec, ctx, r, pending);
        lookup_.open(ownerOf(ctx), known ? &r : nullptr);
    });
    if (!asked) lookup_.open(ownerOf(ctx), nullptr);
}

void TextService::watchLayout(ITfContext* ctx) {
    if (ctx && layoutCookie_ == TF_INVALID_COOKIE)
        layoutCookie_ = advise(ctx, IID_ITfTextLayoutSink_, static_cast<TextLayoutSink*>(this));
    else if (!ctx && uiCtx_)
        unadvise(uiCtx_, layoutCookie_);
}

void TextService::showUi() {
    Ref<ITfUIElementMgr> em(mgr_, IID_ITfUIElementMgr);
    auto* element = static_cast<ITfUIElement*>(static_cast<CandidateListUIElement*>(this));
    if (!uiVisible_) {
        uiVisible_ = true;
        drawUi_ = TRUE;
        if (em && FAILED(em->BeginUIElement(element, &drawUi_, &uiId_))) { uiId_ = TF_INVALID_UIELEMENTID; drawUi_ = TRUE; }
    }
    if (em && uiId_ != TF_INVALID_UIELEMENTID) em->UpdateUIElement(uiId_);
    if (!drawUi_) { window_.hide(); return; }

    CandidateView v;
    v.title = engine_.radicals();
    v.items = engine_.pageItems();
    v.page = engine_.page();
    v.pageCount = engine_.pageCount();
    v.associating = engine_.associating();
    window_.show(ownerOf(uiCtx_), v, hasAnchor_ ? &anchor_ : nullptr);
}

void TextService::hideUi() {
    if (!uiVisible_) return;
    uiVisible_ = false;
    window_.hide();
    if (uiId_ != TF_INVALID_UIELEMENTID) {
        Ref<ITfUIElementMgr> em(mgr_, IID_ITfUIElementMgr);
        if (em) em->EndUIElement(uiId_);
        uiId_ = TF_INVALID_UIELEMENTID;
    }
}

STDMETHODIMP TextService::GetDescription(BSTR* text) { return toBstr(u"速成輸入法候選字", text); }
STDMETHODIMP TextService::GetGUID(GUID* guid) { *guid = kUiElementGuid; return S_OK; }
STDMETHODIMP TextService::Show(BOOL show) {
    drawUi_ = show;
    if (uiVisible_) { if (show) showUi(); else window_.hide(); }
    return S_OK;
}
STDMETHODIMP TextService::IsShown(BOOL* shown) { *shown = uiVisible_ && drawUi_; return S_OK; }
STDMETHODIMP TextService::GetUpdatedFlags(DWORD* flags) {
    *flags = CLUIE_DOCUMENTMGR | CLUIE_COUNT | CLUIE_SELECTION | CLUIE_STRING | CLUIE_PAGEINDEX | CLUIE_CURRENTPAGE;
    return S_OK;
}
STDMETHODIMP TextService::GetDocumentMgr(ITfDocumentMgr** doc) {
    *doc = nullptr;
    return uiCtx_ ? uiCtx_->GetDocumentMgr(doc) : E_FAIL;
}
STDMETHODIMP TextService::GetCount(UINT* count) { *count = (UINT)engine_.candidates().size(); return S_OK; }
STDMETHODIMP TextService::GetSelection(UINT* index) { *index = engine_.page() * Engine::kPageSize; return S_OK; }
STDMETHODIMP TextService::GetString(UINT i, BSTR* text) {
    return i < engine_.candidates().size() ? toBstr(engine_.candidates()[i], text) : E_INVALIDARG;
}
STDMETHODIMP TextService::GetPageIndex(UINT* index, UINT size, UINT* pages) {
    *pages = engine_.pageCount();
    if (index)
        for (UINT i = 0; i < size && i < *pages; ++i) index[i] = i * Engine::kPageSize;
    return !index || size >= *pages ? S_OK : S_FALSE;
}
STDMETHODIMP TextService::SetPageIndex(UINT*, UINT) { return S_OK; }
STDMETHODIMP TextService::GetCurrentPage(UINT* page) { *page = engine_.page(); return S_OK; }

// ---------------------------------------------------------------- 設定選單

void TextService::showMenu(POINT p) {
    enum { Toggle = 1, Traditional, Simplified, Lookup, TwoCol, OneCol, Dark, Reset, Assoc, SpacePage, Punct, ShiftKey };
    if (!mgr_) return;
    cfg_.load();
    HMENU m = CreatePopupMenu();
    auto add = [&](int id, const wchar_t* text, bool checked = false) {
        AppendMenuW(m, MF_STRING | (checked ? MF_CHECKED : 0), id, text);
    };
    auto sep = [&] { AppendMenuW(m, MF_SEPARATOR, 0, nullptr); };
    add(Toggle, L"中文輸入", chinese_);
    sep();
    add(Traditional, L"輸出繁體字\tCtrl+`");
    add(Simplified, L"輸出簡體字\tCtrl+`");
    CheckMenuRadioItem(m, Traditional, Simplified, cfg_.simplified ? Simplified : Traditional, MF_BYCOMMAND);
    add(Lookup, L"手寫查碼\tAlt+`");
    sep();
    add(TwoCol, L"雙直排");
    add(OneCol, L"單直排");
    CheckMenuRadioItem(m, TwoCol, OneCol, cfg_.single ? OneCol : TwoCol, MF_BYCOMMAND);
    add(Dark, L"黑暗模式", cfg_.dark);
    add(Reset, L"還原預設大小");
    sep();
    add(Assoc, L"關聯字（Shift+數字選取）", cfg_.associate);
    add(SpacePage, L"空白鍵翻頁（取消則選第一個字）", cfg_.spacePages);
    add(Punct, L"全形標點", cfg_.punct);
    add(ShiftKey, L"按一下 Shift 切換中／英文", cfg_.shiftToggle);

    AddRef();  // 選單開啟期間可能被停用
    HWND owner = window_.hwnd() && IsWindowVisible(window_.hwnd()) ? window_.hwnd() : GetFocus();
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, p.x, p.y, 0, owner, nullptr);
    DestroyMenu(m);
    if (mgr_ && cmd) {
        switch (cmd) {
            case Toggle: toggleChinese(); break;
            case Lookup: lookupTime_ = 0; toggleLookup(nullptr); break;
            case Traditional: cfg_.simplified = 0; break;
            case Simplified: cfg_.simplified = 1; break;
            case TwoCol: cfg_.single = 0; break;
            case OneCol: cfg_.single = 1; break;
            case Dark: cfg_.dark = !cfg_.dark; break;
            case Reset: cfg_.resetUi(); break;
            case Assoc: cfg_.associate = !cfg_.associate; break;
            case SpacePage: cfg_.spacePages = !cfg_.spacePages; break;
            case Punct: cfg_.punct = !cfg_.punct; break;
            case ShiftKey: cfg_.shiftToggle = !cfg_.shiftToggle; break;
        }
        cfg_.save();
        applySettings();
        if (button_) button_->update();
        if (uiVisible_) showUi();
        lookup_.refresh();
    }
    Release();
}
