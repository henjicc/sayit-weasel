#include "stdafx.h"

#include "CandidateList.h"
#include "WeaselTSF.h"
#include <KeyEvent.h>

using namespace weasel;

CCandidateList::CCandidateList(com_ptr<WeaselTSF> pTextService)
    : _tsf(pTextService), _pbShow(TRUE), _isShown(FALSE) {
  _cRef = 1;
}

CCandidateList::~CCandidateList() {}

STDMETHODIMP CCandidateList::QueryInterface(REFIID riid, void** ppvObj) {
  if (ppvObj == nullptr) {
    return E_INVALIDARG;
  }

  *ppvObj = nullptr;

  if (IsEqualIID(riid, IID_ITfUIElement) ||
      IsEqualIID(riid, IID_ITfCandidateListUIElement) ||
      IsEqualIID(riid, IID_ITfCandidateListUIElementBehavior)) {
    *ppvObj = (ITfCandidateListUIElementBehavior*)this;
  } else if (IsEqualIID(riid, IID_IUnknown) ||
             IsEqualIID(riid,
                        __uuidof(ITfIntegratableCandidateListUIElement))) {
    *ppvObj = (ITfIntegratableCandidateListUIElement*)this;
  }

  if (*ppvObj) {
    AddRef();
    return S_OK;
  }

  return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) CCandidateList::AddRef(void) {
  return ++_cRef;
}

STDMETHODIMP_(ULONG) CCandidateList::Release(void) {
  LONG cr = --_cRef;
  assert(_cRef >= 0);
  if (_cRef == 0) {
    delete this;
  }
  return cr;
}

STDMETHODIMP CCandidateList::GetDescription(BSTR* pbstr) {
  if (!pbstr)
    return E_INVALIDARG;
  *pbstr = SysAllocString(L"SayIt IME Candidate List");
  return (*pbstr == nullptr) ? E_OUTOFMEMORY : S_OK;
}

STDMETHODIMP CCandidateList::GetGUID(GUID* pguid) {
  if (!pguid)
    return E_INVALIDARG;
  // {4A8E2C6D-5B91-4E37-9C24-7D1F8A3E5B61}
  *pguid = {0x4a8e2c6d,
            0x5b91,
            0x4e37,
            {0x9c, 0x24, 0x7d, 0x1f, 0x8a, 0x3e, 0x5b, 0x61}};
  return S_OK;
}

STDMETHODIMP CCandidateList::Show(BOOL showCandidateWindow) {
  _isShown = showCandidateWindow;
  return S_OK;
}

STDMETHODIMP CCandidateList::IsShown(BOOL* pIsShow) {
  if (!pIsShow)
    return E_INVALIDARG;
  *pIsShow = _isShown;
  return S_OK;
}

STDMETHODIMP CCandidateList::GetUpdatedFlags(DWORD* pdwFlags) {
  if (!pdwFlags)
    return E_INVALIDARG;

  *pdwFlags = TF_CLUIE_DOCUMENTMGR | TF_CLUIE_COUNT | TF_CLUIE_SELECTION |
              TF_CLUIE_STRING | TF_CLUIE_CURRENTPAGE;
  return S_OK;
}

STDMETHODIMP CCandidateList::GetDocumentMgr(ITfDocumentMgr** ppdim) {
  if (!ppdim)
    return E_INVALIDARG;
  *ppdim = nullptr;
  auto pThreadMgr = _tsf->_GetThreadMgr();
  if (pThreadMgr == nullptr) {
    return E_FAIL;
  }
  if (FAILED(pThreadMgr->GetFocus(ppdim)) || (*ppdim == nullptr)) {
    return E_FAIL;
  }
  return S_OK;
}

STDMETHODIMP CCandidateList::GetCount(UINT* pCandidateCount) {
  if (!pCandidateCount)
    return E_INVALIDARG;
  *pCandidateCount = static_cast<UINT>(_ctx.cinfo.candies.size());
  return S_OK;
}

STDMETHODIMP CCandidateList::GetSelection(UINT* pSelectedCandidateIndex) {
  if (!pSelectedCandidateIndex)
    return E_INVALIDARG;
  *pSelectedCandidateIndex = static_cast<UINT>(_ctx.cinfo.highlighted);
  return S_OK;
}

STDMETHODIMP CCandidateList::GetString(UINT uIndex, BSTR* pbstr) {
  if (!pbstr)
    return E_INVALIDARG;
  *pbstr = nullptr;
  auto& cinfo = _ctx.cinfo;
  if (uIndex >= cinfo.candies.size())
    return E_INVALIDARG;

  auto& str = cinfo.candies[uIndex].str;
  *pbstr = SysAllocStringLen(str.c_str(), static_cast<UINT>(str.size()));
  return (*pbstr == nullptr) ? E_OUTOFMEMORY : S_OK;
}

STDMETHODIMP CCandidateList::GetPageIndex(UINT* pIndex,
                                          UINT uSize,
                                          UINT* puPageCnt) {
  if (!puPageCnt)
    return E_INVALIDARG;
  *puPageCnt = 1;
  if (pIndex) {
    if (uSize < *puPageCnt) {
      return E_INVALIDARG;
    }
    *pIndex = 0;
  }
  return S_OK;
}

STDMETHODIMP CCandidateList::SetPageIndex(UINT* pIndex, UINT uPageCnt) {
  if (!pIndex)
    return E_INVALIDARG;
  return S_OK;
}

STDMETHODIMP CCandidateList::GetCurrentPage(UINT* puPage) {
  if (!puPage)
    return E_INVALIDARG;
  *puPage = 0;
  return S_OK;
}

STDMETHODIMP CCandidateList::SetSelection(UINT nIndex) {
  _ctx.cinfo.highlighted = static_cast<int>(nIndex);
  return S_OK;
}

STDMETHODIMP CCandidateList::Finalize(void) {
  Destroy();
  return S_OK;
}

STDMETHODIMP CCandidateList::Abort(void) {
  _tsf->_AbortComposition(true);
  Destroy();
  return S_OK;
}

STDMETHODIMP CCandidateList::SetIntegrationStyle(GUID guidIntegrationStyle) {
  return S_OK;
}

STDMETHODIMP CCandidateList::GetSelectionStyle(
    TfIntegratableCandidateListSelectionStyle* ptfSelectionStyle) {
  if (!ptfSelectionStyle)
    return E_INVALIDARG;
  *ptfSelectionStyle = _selectionStyle;
  return S_OK;
}

STDMETHODIMP CCandidateList::OnKeyDown(WPARAM wParam,
                                       LPARAM lParam,
                                       BOOL* pIsEaten) {
  if (pIsEaten)
    *pIsEaten = TRUE;
  return S_OK;
}

STDMETHODIMP CCandidateList::ShowCandidateNumbers(BOOL* pIsShow) {
  if (!pIsShow)
    return E_INVALIDARG;
  *pIsShow = TRUE;
  return S_OK;
}

STDMETHODIMP CCandidateList::FinalizeExactCompositionString() {
  _tsf->_AbortComposition(false);
  return E_NOTIMPL;
}

void CCandidateList::UpdateUI(const Context& ctx, const Status& status) {
  _ctx = ctx;
  _status = status;
  if (_uiStarted)
    _UpdateUIElement();
  Show(status.composing ? _pbShow : FALSE);
}

void CCandidateList::UpdateStyle(const UIStyle& sty) {
  _style = sty;
}

void CCandidateList::UpdateInputPosition(RECT const& rc) {
  (void)rc;
}

void CCandidateList::Destroy() {
  Show(FALSE);
  _ctx.clear();
}

void CCandidateList::DestroyAll() {
  EndUI();
  _ctx.clear();
}

UIStyle& CCandidateList::style() {
  return _style;
}

HWND CCandidateList::_GetActiveWnd() {
  com_ptr<ITfDocumentMgr> pDocumentMgr;
  com_ptr<ITfContext> pContext;
  com_ptr<ITfContextView> pContextView;
  com_ptr<ITfThreadMgr> pThreadMgr = _tsf->_GetThreadMgr();

  HWND w = NULL;
  _pContextDocument = nullptr;

  if (pThreadMgr != nullptr && SUCCEEDED(pThreadMgr->GetFocus(&pDocumentMgr)) &&
      pDocumentMgr != nullptr && SUCCEEDED(pDocumentMgr->GetTop(&pContext)) &&
      pContext != nullptr &&
      SUCCEEDED(pContext->GetActiveView(&pContextView)) &&
      pContextView != nullptr) {
    _pContextDocument = pContext;
    pContextView->GetWnd(&w);
  }

  if (w == NULL)
    w = ::GetFocus();
  return w;
}

HRESULT CCandidateList::_UpdateUIElement() {
  com_ptr<ITfUIElementMgr> pUIElementMgr;
  com_ptr<ITfThreadMgr> pThreadMgr = _tsf->_GetThreadMgr();
  if (nullptr == pThreadMgr) {
    return S_OK;
  }
  if (pThreadMgr->QueryInterface(IID_ITfUIElementMgr,
                                 (void**)&pUIElementMgr) == S_OK &&
      pUIElementMgr != nullptr) {
    pUIElementMgr->UpdateUIElement(uiid);
  }
  return S_OK;
}

void CCandidateList::StartUI() {
  if (_uiStarted)
    return;

  com_ptr<ITfThreadMgr> pThreadMgr = _tsf->_GetThreadMgr();
  if (!pThreadMgr)
    return;

  com_ptr<ITfUIElementMgr> pUIElementMgr;
  if (FAILED(pThreadMgr->QueryInterface(IID_ITfUIElementMgr,
                                        (void**)&pUIElementMgr)) ||
      pUIElementMgr == nullptr) {
    return;
  }

  _GetActiveWnd();
  if (FAILED(pUIElementMgr->BeginUIElement(this, &_pbShow, &uiid)))
    return;
  _uiStarted = true;
}

void CCandidateList::EndUI() {
  if (!_uiStarted)
    return;

  com_ptr<ITfThreadMgr> pThreadMgr = _tsf->_GetThreadMgr();
  if (pThreadMgr) {
    com_ptr<ITfUIElementMgr> emgr;
    if (SUCCEEDED(pThreadMgr->QueryInterface(IID_ITfUIElementMgr,
                                             (void**)&emgr)) &&
        emgr != nullptr) {
      emgr->EndUIElement(uiid);
    }
  }
  _uiStarted = false;
  Show(FALSE);
}

com_ptr<ITfContext> CCandidateList::GetContextDocument() {
  return _pContextDocument;
}

void WeaselTSF::_UpdateUI(const Context& ctx, const Status& status) {
  _cand->UpdateUI(ctx, status);
}

void WeaselTSF::_StartUI() {
  _cand->StartUI();
}

void WeaselTSF::_EndUI() {
  _cand->EndUI();
}

void WeaselTSF::_ShowUI() {
  _cand->Show(TRUE);
}

void WeaselTSF::_HideUI() {
  _cand->Show(FALSE);
}

com_ptr<ITfContext> WeaselTSF::_GetUIContextDocument() {
  return _cand->GetContextDocument();
}

void WeaselTSF::_DeleteCandidateList() {
  _cand->Destroy();
}

void WeaselTSF::_SelectCandidateOnCurrentPage(size_t index) {
  m_client.SelectCandidateOnCurrentPage(index);
  if (_pEditSessionContext) {
    _UpdateComposition(_pEditSessionContext);
  }
}

void WeaselTSF::_HandleMousePageEvent(bool* const nextPage,
                                      bool* const scrollNextPage) {
  if (scrollNextPage) {
    m_client.ChangePage(!(*scrollNextPage));
  } else if (nextPage) {
    m_client.ChangePage(!(*nextPage));
  }
  if (_pEditSessionContext) {
    _UpdateComposition(_pEditSessionContext);
  }
}

void WeaselTSF::_HandleMouseHoverEvent(const size_t index) {
  UINT current_select = 0;
  _cand->GetSelection(&current_select);

  if (index != current_select) {
    m_client.HighlightCandidateOnCurrentPage(index);
    if (_pEditSessionContext) {
      _UpdateComposition(_pEditSessionContext);
    }
  }
}

void WeaselTSF::HandleUICallback(size_t* const sel,
                                 size_t* const hov,
                                 bool* const next,
                                 bool* const scroll_next) {
  if (sel)
    _SelectCandidateOnCurrentPage(*sel);
  else if (hov)
    _HandleMouseHoverEvent(*hov);
  else if (next || scroll_next)
    _HandleMousePageEvent(next, scroll_next);
}
