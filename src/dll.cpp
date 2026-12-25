// DLL 進入點、COM 類別工廠與安裝註冊。
#include <initguid.h>
#include "tip.h"
#include <olectl.h>

#include <initializer_list>
#include <new>

HINSTANCE g_dll;
LONG g_objects;

namespace {

const GUID* const kCategories[] = {&GUID_TFCAT_TIP_KEYBOARD, &kCapUiElement, &kCapImmersive, &kCapSystray};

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
        lock ? InterlockedIncrement(&g_objects) : InterlockedDecrement(&g_objects);
        return S_OK;
    }
} factory;

template <class T>
struct Com {
    T* p = nullptr;
    HRESULT hr;
    Com(REFCLSID cls, REFIID iid) { hr = CoCreateInstance(cls, nullptr, CLSCTX_INPROC_SERVER, iid, (void**)&p); }
    ~Com() { if (p) p->Release(); }
    T* operator->() { return p; }
};

std::wstring clsidKey() {
    wchar_t id[40];
    StringFromGUID2(CLSID_QuickTip, id, 40);
    return std::wstring(L"SOFTWARE\\Classes\\CLSID\\") + id;
}

HRESULT registerClass() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(g_dll, path, MAX_PATH);
    auto set = [](const std::wstring& k, const wchar_t* name, const wchar_t* value) {
        return RegSetKeyValueW(HKEY_LOCAL_MACHINE, k.c_str(), name, REG_SZ, value, (lstrlenW(value) + 1) * sizeof(wchar_t));
    };
    const std::wstring key = clsidKey(), sub = key + L"\\InprocServer32";
    LONG e = set(key, nullptr, kImeName);
    if (!e) e = set(sub, nullptr, path);
    if (!e) e = set(sub, L"ThreadingModel", L"Apartment");
    return HRESULT_FROM_WIN32(e);
}

HRESULT registerProfiles() {
    wchar_t path[MAX_PATH];
    int len = GetModuleFileNameW(g_dll, path, MAX_PATH);
    Com<ITfInputProcessorProfileMgr> profiles(CLSID_TF_InputProcessorProfiles, IID_ITfInputProcessorProfileMgr);
    if (FAILED(profiles.hr)) return profiles.hr;
    HRESULT hr = S_OK;
    // 香港、台灣各登記一個，但預設都不啟用，否則鍵盤清單會出現兩個；由 changeUserList 啟用合適的那個
    for (LANGID lang : {kLangHK, kLangTW})
        if (SUCCEEDED(hr))
            hr = profiles->RegisterProfile(CLSID_QuickTip, lang, GUID_QuickProfile, kImeName, lstrlenW(kImeName), path, len, 0,
                                           nullptr, 0, FALSE, 0);
    if (FAILED(hr)) return hr;
    Com<ITfCategoryMgr> cats(CLSID_TF_CategoryMgr, IID_ITfCategoryMgr);
    if (FAILED(cats.hr)) return cats.hr;
    for (auto* c : kCategories)
        if (SUCCEEDED(hr)) hr = cats->RegisterCategory(CLSID_QuickTip, *c, CLSID_QuickTip);
    return hr;
}

// 在目前使用者的鍵盤清單加入／移除本輸入法。加入時保證只有一個：清單中已有的優先，否則依語言選擇。
bool changeUserList(bool add) {
    struct { LANGID lang; const wchar_t *suffix, *tip; bool spoken, listed; } items[] = {
        {kLangHK, L"-HK", L"0C04:" QUICK_TIP_ID, false, false},
        {kLangTW, L"-TW", L"0404:" QUICK_TIP_ID, false, false},
    };
    auto &hk = items[0], &tw = items[1];
    const std::wstring key = L"Control Panel\\International\\User Profile";
    std::wstring langs;
    DWORD size = 0;
    if (!RegGetValueW(HKEY_CURRENT_USER, key.c_str(), L"Languages", RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &size) && size) {
        langs.resize(size / sizeof(wchar_t) + 2);
        if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), L"Languages", RRF_RT_REG_MULTI_SZ, nullptr, &langs[0], &size)) langs.clear();
    }
    for (const wchar_t* l = langs.c_str(); *l; l += lstrlenW(l) + 1)
        for (auto& i : items) {
            i.spoken |= wcsstr(l, i.suffix) != nullptr;
            i.listed |= !RegGetValueW(HKEY_CURRENT_USER, (key + L"\\" + l).c_str(), i.tip, RRF_RT_ANY, nullptr, nullptr, nullptr);
        }
    if (add && !hk.listed && !tw.listed) {
        tw.listed = tw.spoken && !hk.spoken;
        hk.listed = !tw.listed;  // 兩者皆無時預設香港
    }
    std::wstring list;
    for (auto& i : items)
        if (i.listed) list += (list.empty() ? L"" : L";") + std::wstring(i.tip);
    if (add) {  // 4.0.2 以前兩個都會啟用：關掉不在清單中的
        Com<ITfInputProcessorProfiles> profiles(CLSID_TF_InputProcessorProfiles, IID_ITfInputProcessorProfiles);
        for (auto& i : items)
            if (SUCCEEDED(profiles.hr) && !i.listed) profiles->EnableLanguageProfile(CLSID_QuickTip, i.lang, GUID_QuickProfile, FALSE);
    }
    if (list.empty()) return true;  // 沒有可移除的；硬要移除反而會令系統加入一個空的語言

    typedef BOOL(WINAPI * InstallFn)(LPCWSTR, DWORD);
    wchar_t path[MAX_PATH];
    if (!GetSystemDirectoryW(path, MAX_PATH - 12)) return false;
    lstrcatW(path, L"\\input.dll");
    HMODULE lib = LoadLibraryW(path);
    auto install = lib ? (InstallFn)(void*)GetProcAddress(lib, "InstallLayoutOrTip") : nullptr;
    return install && install(list.c_str(), add ? 0 : 1 /* ILOT_UNINSTALL */);
}

bool underWow64() {
    BOOL wow = FALSE;
    IsWow64Process(GetCurrentProcess(), &wow);
    return wow;
}

// 建立自訂字庫範本，並帶入 3.0 以前 config.ini 的選項（大小的單位不同，不帶入）
void prepareUserData() {
    wchar_t dir[MAX_PATH];
    DWORD n = ExpandEnvironmentStringsW(L"%APPDATA%\\QuickIME", dir, MAX_PATH);
    if (!n || n > MAX_PATH - 20) return;
    CreateDirectoryW(dir, nullptr);
    const std::wstring base = dir, ini = base + L"\\config.ini";
    HANDLE f = CreateFileW((base + L"\\user.txt").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        const char text[] = "\xEF\xBB\xBF# 自訂字庫：每行「速成碼 字」，存檔後重新開啟程式生效。例如（去掉 #）：\r\n# ab 明\r\n";
        WriteFile(f, text, sizeof text - 1, &n, nullptr);
        CloseHandle(f);
    }
    HKEY key;
    if (!RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\QuickIME", 0, KEY_READ, &key)) { RegCloseKey(key); return; }
    if (GetFileAttributesW(ini.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    Settings s;
    auto get = [&](const wchar_t* name, int& v) { v = (int)GetPrivateProfileIntW(L"ui", name, v, ini.c_str()); };
    get(L"single_column", s.single);
    get(L"dark", s.dark);
    get(L"association", s.associate);
    get(L"space_pages", s.spacePages);
    get(L"fullwidth_punct", s.punct);
    s.save();
}

}  // namespace

extern "C" {

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) g_dll = h;
    else if (reason == DLL_PROCESS_DETACH) {
        CandidateWindow::unregisterClass();
        LookupWindow::unregisterClass();
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID cls, REFIID iid, void** out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    return cls == CLSID_QuickTip ? factory.QueryInterface(iid, out) : CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllCanUnloadNow() { return g_objects ? S_FALSE : S_OK; }

STDAPI DllUnregisterServer() {
    if (!underWow64()) changeUserList(false);
    {
        Com<ITfCategoryMgr> cats(CLSID_TF_CategoryMgr, IID_ITfCategoryMgr);
        if (SUCCEEDED(cats.hr))
            for (auto* c : kCategories) cats->UnregisterCategory(CLSID_QuickTip, *c, CLSID_QuickTip);
        Com<ITfInputProcessorProfiles> profiles(CLSID_TF_InputProcessorProfiles, IID_ITfInputProcessorProfiles);
        if (SUCCEEDED(profiles.hr)) profiles->Unregister(CLSID_QuickTip);
    }
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, clsidKey().c_str());
    return S_OK;
}

STDAPI DllRegisterServer() {
    HRESULT hr = registerClass();
    if (SUCCEEDED(hr)) hr = registerProfiles();
    if (FAILED(hr)) { DllUnregisterServer(); return SELFREG_E_CLASS; }
    // 每位使用者的部分只做一次，由與系統相同位元的那一份負責
    if (underWow64()) return S_OK;
    prepareUserData();
    return changeUserList(true) ? S_OK : E_FAIL;  // 元件已裝好，只是沒能自動加入清單
}

}
