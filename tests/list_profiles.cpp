// 列出目前使用者的輸入法設定檔（Win+空白鍵 清單的來源），供 install_test.ps1 使用。
#include <windows.h>
#include <initguid.h>
#include <msctf.h>
#include <cstdio>

int main() {
    CoInitialize(nullptr);
    ITfInputProcessorProfileMgr* mgr = nullptr;
    IEnumTfInputProcessorProfiles* list = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfileMgr, (void**)&mgr);
    if (FAILED(hr) || FAILED(hr = mgr->EnumProfiles(0, &list))) { printf("error %08lx\n", hr); return 1; }
    TF_INPUTPROCESSORPROFILE p;
    ULONG n;
    while (list->Next(1, &p, &n) == S_OK && n) {
        wchar_t c[40], g[40];
        StringFromGUID2(p.clsid, c, 40);
        StringFromGUID2(p.guidProfile, g, 40);
        printf("%s lang=%04x hkl=%p subst=%p %ls%ls\n", p.dwFlags & 2 /* TF_IPP_FLAG_ENABLED */ ? "enabled " : "disabled", p.langid, (void*)p.hkl, (void*)p.hklSubstitute, c, g);
    }
    HKL h[32];
    int k = GetKeyboardLayoutList(32, h);
    for (int i = 0; i < k; ++i) printf("layout %p\n", (void*)h[i]);
}
