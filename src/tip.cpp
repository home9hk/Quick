// 讓「速成輸入法」出現在 Windows 鍵盤清單（Win+空白鍵）的 TSF 文字服務。
//
// 這個 DLL 會被載入到每一個使用輸入法的程式，所以刻意只做一件事：
// 告訴 QuickIME.exe 使用者選了或離開了本輸入法。按鍵、選字表、送字全在 QuickIME.exe。
#include <initguid.h>
#include "tip.h"
#include <msctf.h>
#include <olectl.h>

#include <initializer_list>
#include <new>

namespace {

DEFINE_GUID(kCapUiElement, 0x49D2F9CF, 0x1F5E, 0x11D7, 0xA6, 0xD3, 0x00, 0x06, 0x5B, 0x84, 0x43, 0x5C);
DEFINE_GUID(kCapImmersive, 0x13A016DF, 0x560B, 0x46CD, 0x94, 0x7A, 0x4C, 0x3A, 0xF1, 0xE0, 0xE3, 0x5D);
DEFINE_GUID(kCapSystray, 0x25504FB4, 0x7BAB, 0x4BC1, 0x9C, 0x69, 0xCF, 0x81, 0x89, 0x0F, 0x0E, 0xF5);
const GUID* const kCategories[] = {&GUID_TFCAT_TIP_KEYBOARD, &kCapUiElement, &kCapImmersive, &kCapSystray};

const wchar_t kName[] = L"速成輸入法";
HINSTANCE dll;
LONG objects;

void notify(WPARAM active) {
    if (HWND w = FindWindowW(kMainClass, nullptr)) PostMessageW(w, WM_TIP, active, 0);
}

class TextService : public ITfTextInputProcessor, public ITfThreadFocusSink {
public:
    TextService() { InterlockedIncrement(&objects); }
    virtual ~TextService() { InterlockedDecrement(&objects); }

    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        if (iid == IID_IUnknown || iid == IID_ITfTextInputProcessor) *out = static_cast<ITfTextInputProcessor*>(this);
        else if (iid == IID_ITfThreadFocusSink) *out = static_cast<ITfThreadFocusSink*>(this);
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

    STDMETHODIMP Activate(ITfThreadMgr* mgr, TfClientId) override {
        // 切換程式時不會再收到 Activate，要靠執行緒焦點通知
        if (SUCCEEDED(mgr->QueryInterface(IID_ITfSource, (void**)&source_)) &&
            FAILED(source_->AdviseSink(IID_ITfThreadFocusSink, static_cast<ITfThreadFocusSink*>(this), &cookie_)))
            cookie_ = TF_INVALID_COOKIE;
        // 不檢查 IsThreadFocus：從鍵盤清單選取的當下，焦點還在系統的切換選單上
        notify(1);
        return S_OK;
    }
    STDMETHODIMP Deactivate() override {
        if (source_) {
            if (cookie_ != TF_INVALID_COOKIE) source_->UnadviseSink(cookie_);
            source_->Release();
            source_ = nullptr;
            cookie_ = TF_INVALID_COOKIE;
        }
        notify(0);
        return S_OK;
    }
    STDMETHODIMP OnSetThreadFocus() override { notify(1); return S_OK; }
    STDMETHODIMP OnKillThreadFocus() override { return S_OK; }

private:
    LONG refs_ = 1;
    ITfSource* source_ = nullptr;
    DWORD cookie_ = TF_INVALID_COOKIE;
};

class Factory : public IClassFactory {  // 靜態物件，不計參考數
public:
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = iid == IID_IUnknown || iid == IID_IClassFactory ? this : nullptr;
        return *out ? S_OK : E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP CreateInstance(IUnknown* outer, REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        auto* s = new (std::nothrow) TextService;
        if (!s) return E_OUTOFMEMORY;
        HRESULT hr = s->QueryInterface(iid, out);
        s->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL lock) override {
        lock ? InterlockedIncrement(&objects) : InterlockedDecrement(&objects);
        return S_OK;
    }
} factory;

template <class T>
struct Com {  // 註冊用的最小 COM 指標
    T* p = nullptr;
    HRESULT hr;
    Com(REFCLSID cls, REFIID iid) { hr = CoCreateInstance(cls, nullptr, CLSCTX_INPROC_SERVER, iid, (void**)&p); }
    ~Com() { if (p) p->Release(); }
    T* operator->() { return p; }
};

void clsidKey(wchar_t (&key)[80]) {
    wchar_t id[40];
    StringFromGUID2(CLSID_QuickTip, id, 40);
    lstrcpyW(key, L"SOFTWARE\\Classes\\CLSID\\");
    lstrcatW(key, id);
}

HRESULT registerClass() {
    wchar_t key[80], sub[100], path[MAX_PATH];
    clsidKey(key);
    lstrcpyW(sub, key);
    lstrcatW(sub, L"\\InprocServer32");
    GetModuleFileNameW(dll, path, MAX_PATH);
    auto set = [](const wchar_t* k, const wchar_t* name, const wchar_t* value) {
        return RegSetKeyValueW(HKEY_LOCAL_MACHINE, k, name, REG_SZ, value, (lstrlenW(value) + 1) * sizeof(wchar_t));
    };
    LONG e = set(key, nullptr, kName);
    if (!e) e = set(sub, nullptr, path);
    if (!e) e = set(sub, L"ThreadingModel", L"Apartment");
    return HRESULT_FROM_WIN32(e);
}

HRESULT registerProfiles() {
    wchar_t path[MAX_PATH];
    int len = GetModuleFileNameW(dll, path, MAX_PATH);
    Com<ITfInputProcessorProfiles> profiles(CLSID_TF_InputProcessorProfiles, IID_ITfInputProcessorProfiles);
    if (FAILED(profiles.hr)) return profiles.hr;
    HRESULT hr = profiles->Register(CLSID_QuickTip);
    for (LANGID lang : {kLangHK, kLangTW})
        if (SUCCEEDED(hr))
            hr = profiles->AddLanguageProfile(CLSID_QuickTip, lang, GUID_QuickProfile, kName, lstrlenW(kName), path, len, 0);
    if (FAILED(hr)) return hr;
    Com<ITfCategoryMgr> cats(CLSID_TF_CategoryMgr, IID_ITfCategoryMgr);
    if (FAILED(cats.hr)) return cats.hr;
    for (auto* c : kCategories)
        if (SUCCEEDED(hr)) hr = cats->RegisterCategory(CLSID_QuickTip, *c, CLSID_QuickTip);
    return hr;
}

}  // namespace

extern "C" {

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) dll = h;
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID cls, REFIID iid, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    return cls == CLSID_QuickTip ? factory.QueryInterface(iid, out) : CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllCanUnloadNow() { return objects ? S_FALSE : S_OK; }

STDAPI DllUnregisterServer() {
    {
        Com<ITfCategoryMgr> cats(CLSID_TF_CategoryMgr, IID_ITfCategoryMgr);
        if (SUCCEEDED(cats.hr))
            for (auto* c : kCategories) cats->UnregisterCategory(CLSID_QuickTip, *c, CLSID_QuickTip);
        Com<ITfInputProcessorProfiles> profiles(CLSID_TF_InputProcessorProfiles, IID_ITfInputProcessorProfiles);
        if (SUCCEEDED(profiles.hr)) profiles->Unregister(CLSID_QuickTip);
    }
    wchar_t key[80];
    clsidKey(key);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, key);
    return S_OK;
}

STDAPI DllRegisterServer() {
    HRESULT hr = registerClass();
    if (SUCCEEDED(hr)) hr = registerProfiles();
    if (FAILED(hr)) { DllUnregisterServer(); return SELFREG_E_CLASS; }
    return S_OK;
}

}
