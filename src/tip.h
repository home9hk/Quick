// 速成輸入法的 TSF 文字服務。每個使用輸入法的執行緒各有一個，由 Windows 建立並交付按鍵。
#pragma once
#include "globals.h"
#include "tsf_extra.h"

#include <functional>
#include <string>

#include "engine.h"
#include "lookup.h"
#include "simplify.h"
#include "ui.h"

class LangButton;

class TextService final : public ITfTextInputProcessor,
                          public ITfThreadMgrEventSink,
                          public ITfThreadFocusSink,
                          public ITfKeyEventSink,
                          public ITfCompositionSink,
                          public ITfCompartmentEventSink,
                          public TextLayoutSink,
                          public CandidateListUIElement,
                          private CandidateHost {
public:
    TextService();

    STDMETHODIMP QueryInterface(REFIID iid, void** out) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ITfTextInputProcessor
    STDMETHODIMP Activate(ITfThreadMgr* mgr, TfClientId id) override;
    STDMETHODIMP Deactivate() override;

    // ITfThreadMgrEventSink
    STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr*) override { return S_OK; }
    STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr*) override { return S_OK; }
    STDMETHODIMP OnSetFocus(ITfDocumentMgr* now, ITfDocumentMgr* before) override;
    STDMETHODIMP OnPushContext(ITfContext*) override { return S_OK; }
    STDMETHODIMP OnPopContext(ITfContext*) override { return S_OK; }

    // ITfThreadFocusSink
    STDMETHODIMP OnSetThreadFocus() override;
    STDMETHODIMP OnKillThreadFocus() override;

    // ITfKeyEventSink
    STDMETHODIMP OnSetFocus(BOOL foreground) override;
    STDMETHODIMP OnTestKeyDown(ITfContext* ctx, WPARAM vk, LPARAM lp, BOOL* eaten) override;
    STDMETHODIMP OnTestKeyUp(ITfContext* ctx, WPARAM vk, LPARAM lp, BOOL* eaten) override;
    STDMETHODIMP OnKeyDown(ITfContext* ctx, WPARAM vk, LPARAM lp, BOOL* eaten) override;
    STDMETHODIMP OnKeyUp(ITfContext* ctx, WPARAM vk, LPARAM lp, BOOL* eaten) override;
    STDMETHODIMP OnPreservedKey(ITfContext* ctx, REFGUID guid, BOOL* eaten) override;

    STDMETHODIMP OnCompositionTerminated(TfEditCookie ec, ITfComposition* comp) override;
    STDMETHODIMP OnChange(REFGUID guid) override;  // ITfCompartmentEventSink
    STDMETHODIMP OnLayoutChange(ITfContext* ctx, LayoutCode code, ITfContextView* view) override;

    // ITfUIElement / ITfCandidateListUIElement：供自行繪製候選字的全螢幕遊戲使用
    STDMETHODIMP GetDescription(BSTR* text) override;
    STDMETHODIMP GetGUID(GUID* guid) override;
    STDMETHODIMP Show(BOOL show) override;
    STDMETHODIMP IsShown(BOOL* shown) override;
    STDMETHODIMP GetUpdatedFlags(DWORD* flags) override;
    STDMETHODIMP GetDocumentMgr(ITfDocumentMgr** doc) override;
    STDMETHODIMP GetCount(UINT* count) override;
    STDMETHODIMP GetSelection(UINT* index) override;
    STDMETHODIMP GetString(UINT index, BSTR* text) override;
    STDMETHODIMP GetPageIndex(UINT* index, UINT size, UINT* pages) override;
    STDMETHODIMP SetPageIndex(UINT* index, UINT pages) override;
    STDMETHODIMP GetCurrentPage(UINT* page) override;

    bool chinese() const { return chinese_; }
    bool simplified() const { return cfg_.simplified; }
    void toggleChinese();
    void setSimplified(bool on);
    void showMenu(POINT screen);

private:
    ~TextService();
    using Edit = std::function<void(TfEditCookie)>;
    bool requestEdit(ITfContext* ctx, DWORD flags, Edit edit);

    void onPick(int indexOnPage) override;
    void onTurnPage(int delta) override;
    void onMenu(POINT screen) override { showMenu(screen); }

    bool keyboardUsable(ITfContext* ctx);
    void trackShift(WPARAM vk, bool down);
    void setChinese(bool on);
    void applySettings();
    void loadUserTable();

    void commitAndRefresh(ITfContext* ctx, const std::u16string& commit);
    bool beginComposition(TfEditCookie ec, ITfContext* ctx);
    void setCompositionText(TfEditCookie ec, const std::u16string& text);
    void endComposition(TfEditCookie ec);
    void abort();

    bool textRect(TfEditCookie ec, ITfContext* ctx, RECT& out, bool& pending);
    void refreshUi(TfEditCookie ec, ITfContext* ctx);
    void showUi();
    void hideUi();
    HWND ownerOf(ITfContext* ctx);
    void toggleLookup(ITfContext* ctx);
    void watchLayout(ITfContext* ctx);

    LONG refs_ = 1;
    ITfThreadMgr* mgr_ = nullptr;
    TfClientId id_ = TF_CLIENTID_NULL;
    DWORD threadMgrCookie_ = TF_INVALID_COOKIE, focusCookie_ = TF_INVALID_COOKIE, openCookie_ = TF_INVALID_COOKIE;
    LangButton* button_ = nullptr;

    Engine engine_;
    Simplifier simplifier_;
    Settings cfg_;
    CandidateWindow window_;
    LookupWindow lookup_;
    LONG lookupTime_ = 0;
    TF_PRESERVEDKEY lookupKey_ = {};
    bool chinese_ = true;
    bool shiftAlone_ = false;
    DWORD shiftTime_ = 0;

    ITfComposition* comp_ = nullptr;
    ITfContext* uiCtx_ = nullptr;  // 目前輸入所在的文件；選字表和組字都屬於它
    DWORD layoutCookie_ = TF_INVALID_COOKIE;
    RECT anchor_ = {};
    bool hasAnchor_ = false;
    bool uiVisible_ = false;   // 有候選清單要顯示
    BOOL drawUi_ = TRUE;       // FALSE = 由程式（遊戲）自己繪製
    DWORD uiId_ = TF_INVALID_UIELEMENTID;
};
