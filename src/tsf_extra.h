// mingw-w64 標頭檔缺少的 TSF 介面。IID 與函式次序取自 Windows SDK 中繼資料，不可更動。
#pragma once
#include <msctf.h>
#include <ctfutb.h>
#include <olectl.h>

const GUID IID_ITfCandidateListUIElement_ = {0xea1ea138, 0x19df, 0x11d7, {0xa6, 0xd2, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c}};
const GUID IID_ITfTextLayoutSink_ = {0x2af2d06a, 0xdd5b, 0x4927, {0xa0, 0xb4, 0x54, 0xf1, 0x9c, 0x91, 0xfa, 0xde}};
const GUID IID_ITfLangBarItem_ = {0x73540d69, 0xedeb, 0x4ee9, {0x96, 0xc9, 0x23, 0xaa, 0x30, 0xb2, 0x59, 0x16}};
const GUID IID_ITfLangBarItemButton_ = {0x28c7f1d0, 0xde25, 0x11d2, {0xaf, 0xdd, 0x00, 0x10, 0x5a, 0x27, 0x99, 0xb5}};
const GUID IID_ITfLangBarItemSink_ = {0x57dbe1a0, 0xde25, 0x11d2, {0xaf, 0xdd, 0x00, 0x10, 0x5a, 0x27, 0x99, 0xb5}};
const GUID GUID_LBI_INPUTMODE_ = {0x2c77a81e, 0x41cc, 0x4178, {0xa3, 0xa7, 0x5f, 0x8a, 0x98, 0x75, 0x68, 0xe6}};
const GUID kCapUiElement = {0x49d2f9cf, 0x1f5e, 0x11d7, {0xa6, 0xd3, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c}};
const GUID kCapImmersive = {0x13a016df, 0x560b, 0x46cd, {0x94, 0x7a, 0x4c, 0x3a, 0xf1, 0xe0, 0xe3, 0x5d}};
const GUID kCapSystray = {0x25504fb4, 0x7bab, 0x4bc1, {0x9c, 0x69, 0xcf, 0x81, 0x89, 0x0f, 0x0e, 0xf5}};

#ifndef TF_E_NOLAYOUT
#define TF_E_NOLAYOUT ((HRESULT)0x80040206)
#endif
#ifndef TF_CLIENTID_NULL
#define TF_CLIENTID_NULL ((TfClientId)0)
#endif
#ifndef TF_INVALID_UIELEMENTID
#define TF_INVALID_UIELEMENTID ((DWORD)-1)
#endif
enum : DWORD { CLUIE_DOCUMENTMGR = 1, CLUIE_COUNT = 2, CLUIE_SELECTION = 4, CLUIE_STRING = 8, CLUIE_PAGEINDEX = 16, CLUIE_CURRENTPAGE = 32 };
enum : DWORD { LBI_STYLE_SHOWNINTRAY = 2, LBI_STYLE_BUTTON = 0x10000 };
enum : DWORD { LBI_ICON = 1, LBI_TEXT = 2, LBI_TOOLTIP = 4 };
enum LbiClick { LBI_CLK_RIGHT = 1, LBI_CLK_LEFT = 2 };
enum LayoutCode { LC_CREATE = 0, LC_CHANGE = 1, LC_DESTROY = 2 };

struct CandidateListUIElement : ITfUIElement {
    virtual HRESULT STDMETHODCALLTYPE GetUpdatedFlags(DWORD* flags) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDocumentMgr(ITfDocumentMgr** doc) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCount(UINT* count) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetSelection(UINT* index) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetString(UINT index, BSTR* text) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPageIndex(UINT* index, UINT size, UINT* pages) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPageIndex(UINT* index, UINT pages) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCurrentPage(UINT* page) = 0;
};

struct TextLayoutSink : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE OnLayoutChange(ITfContext* ctx, LayoutCode code, ITfContextView* view) = 0;
};

struct LangBarItemSink : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE OnUpdate(DWORD flags) = 0;
};

struct LangBarItemButton : IUnknown {  // ITfLangBarItem + ITfLangBarItemButton
    virtual HRESULT STDMETHODCALLTYPE GetInfo(TF_LANGBARITEMINFO* info) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetStatus(DWORD* status) = 0;
    virtual HRESULT STDMETHODCALLTYPE Show(BOOL show) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetTooltipString(BSTR* text) = 0;
    virtual HRESULT STDMETHODCALLTYPE OnClick(LbiClick click, POINT pt, const RECT* area) = 0;
    virtual HRESULT STDMETHODCALLTYPE InitMenu(IUnknown* menu) = 0;
    virtual HRESULT STDMETHODCALLTYPE OnMenuSelect(UINT id) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetIcon(HICON* icon) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetText(BSTR* text) = 0;
};
