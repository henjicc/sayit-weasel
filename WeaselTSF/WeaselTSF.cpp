#include "stdafx.h"

#include <WeaselIPCData.h>
#include <WeaselUtility.h>
#include "WeaselTSF.h"
#include "CandidateList.h"
#include "LanguageBar.h"
#include "Compartment.h"
#include "EditSession.h"

namespace {

constexpr wchar_t kPushWndClassName[] = L"SayItTsfPushMsgWnd";

// GUID_PROP_INPUTSCOPE = {1713DD5A-68E7-4A5B-9AF6-592A595C778D}
const GUID kGuidPropInputScope = {
    0x1713dd5a,
    0x68e7,
    0x4a5b,
    {0x9a, 0xf6, 0x59, 0x2a, 0x59, 0x5c, 0x77, 0x8d}};

bool IsPasswordInputScopeValue(InputScope scope) {
  return scope == IS_PASSWORD || scope == IS_NUMERIC_PASSWORD ||
         scope == IS_ALPHANUMERIC_PIN || scope == IS_NUMERIC_PIN;
}

bool IsHwndPasswordStyle(HWND hwnd) {
  if (!hwnd || !IsWindow(hwnd))
    return false;
  LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
  if ((style & ES_PASSWORD) == 0)
    return false;
  WCHAR cls[64] = {0};
  int len = GetClassNameW(hwnd, cls, ARRAYSIZE(cls));
  if (len <= 0)
    return false;
  std::wstring name(cls, len);
  for (auto& ch : name)
    ch = static_cast<WCHAR>(towlower(ch));
  return name.find(L"edit") != std::wstring::npos;
}

class CReadInputScopeEditSession : public CEditSession {
 public:
  CReadInputScopeEditSession(com_ptr<WeaselTSF> pTextService,
                             com_ptr<ITfContext> pContext,
                             bool* out_is_password)
      : CEditSession(pTextService, pContext),
        _out_is_password(out_is_password) {}

  STDMETHODIMP DoEditSession(TfEditCookie ec) override {
    if (!_out_is_password || !_pContext)
      return S_OK;
    com_ptr<ITfReadOnlyProperty> pProp;
    if (FAILED(_pContext->GetAppProperty(kGuidPropInputScope, &pProp)) ||
        !pProp) {
      return S_OK;
    }

    TF_SELECTION sel{};
    ULONG fetched = 0;
    if (FAILED(_pContext->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel,
                                       &fetched)) ||
        fetched == 0 || !sel.range) {
      return S_OK;
    }

    VARIANT var;
    VariantInit(&var);
    if (SUCCEEDED(pProp->GetValue(ec, sel.range, &var)) &&
        var.vt == VT_UNKNOWN && var.punkVal != nullptr) {
      ITfInputScope* pScope = nullptr;
      if (SUCCEEDED(var.punkVal->QueryInterface(
              IID_ITfInputScope, reinterpret_cast<void**>(&pScope))) &&
          pScope != nullptr) {
        InputScope* scopes = nullptr;
        UINT count = 0;
        if (SUCCEEDED(pScope->GetInputScopes(&scopes, &count)) &&
            scopes != nullptr) {
          for (UINT i = 0; i < count; ++i) {
            if (IsPasswordInputScopeValue(scopes[i])) {
              *_out_is_password = true;
              break;
            }
          }
          CoTaskMemFree(scopes);
        }
        pScope->Release();
      }
    }
    VariantClear(&var);
    sel.range->Release();
    return S_OK;
  }

 private:
  bool* _out_is_password;
};

}  // namespace

WeaselTSF::WeaselTSF() {
  _cRef = 1;
  _dwThreadMgrEventSinkCookie = TF_INVALID_COOKIE;
  _dwTextEditSinkCookie = TF_INVALID_COOKIE;
  _dwTextLayoutSinkCookie = TF_INVALID_COOKIE;
  _dwThreadFocusSinkCookie = TF_INVALID_COOKIE;
  _fTestKeyDownPending = FALSE;
  _fTestKeyUpPending = FALSE;
  _fCUASWorkaroundTested = _fCUASWorkaroundEnabled = FALSE;

  _cand.Attach(new CCandidateList(this));

  DllAddRef();
}

WeaselTSF::~WeaselTSF() {
  _UninitPushWindow();
  DllRelease();
}

STDMETHODIMP WeaselTSF::QueryInterface(REFIID riid, void** ppvObject) {
  if (ppvObject == NULL)
    return E_INVALIDARG;

  *ppvObject = NULL;

  if (IsEqualIID(riid, IID_IUnknown) ||
      IsEqualIID(riid, IID_ITfTextInputProcessor))
    *ppvObject = (ITfTextInputProcessor*)this;
  else if (IsEqualIID(riid, IID_ITfTextInputProcessorEx))
    *ppvObject = (ITfTextInputProcessorEx*)this;
  else if (IsEqualIID(riid, IID_ITfThreadMgrEventSink))
    *ppvObject = (ITfThreadMgrEventSink*)this;
  else if (IsEqualIID(riid, IID_ITfTextEditSink))
    *ppvObject = (ITfTextEditSink*)this;
  else if (IsEqualIID(riid, IID_ITfTextLayoutSink))
    *ppvObject = (ITfTextLayoutSink*)this;
  else if (IsEqualIID(riid, IID_ITfKeyEventSink))
    *ppvObject = (ITfKeyEventSink*)this;
  else if (IsEqualIID(riid, IID_ITfCompositionSink))
    *ppvObject = (ITfCompositionSink*)this;
  else if (IsEqualIID(riid, IID_ITfEditSession))
    *ppvObject = (ITfEditSession*)this;
  else if (IsEqualIID(riid, IID_ITfThreadFocusSink))
    *ppvObject = (ITfThreadFocusSink*)this;
  else if (IsEqualIID(riid, IID_ITfDisplayAttributeProvider))
    *ppvObject = (ITfDisplayAttributeProvider*)this;

  if (*ppvObject) {
    AddRef();
    return S_OK;
  }
  return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) WeaselTSF::AddRef() {
  return ++_cRef;
}

STDMETHODIMP_(ULONG) WeaselTSF::Release() {
  LONG cr = --_cRef;
  assert(_cRef >= 0);
  if (_cRef == 0)
    delete this;
  return cr;
}

STDMETHODIMP WeaselTSF::Activate(ITfThreadMgr* pThreadMgr,
                                 TfClientId tfClientId) {
  return ActivateEx(pThreadMgr, tfClientId, 0U);
}

STDMETHODIMP WeaselTSF::Deactivate() {
  m_client.SetPushCallback(nullptr);
  m_client.Disconnect();
  _UninitPushWindow();

  _InitTextEditSink(com_ptr<ITfDocumentMgr>());
  _UninitThreadFocusSink();
  _UninitThreadMgrEventSink();
  _UninitKeyEventSink();
  _UninitPreservedKey();
  _UninitLanguageBar();
  _UninitCompartment();

  _pThreadMgr = NULL;
  _tfClientId = TF_CLIENTID_NULL;

  if (_cand)
    _cand->DestroyAll();

  return S_OK;
}

STDMETHODIMP WeaselTSF::ActivateEx(ITfThreadMgr* pThreadMgr,
                                   TfClientId tfClientId,
                                   DWORD dwFlags) {
  LoadWeaselLogLevelFromRegistry();
  com_ptr<ITfDocumentMgr> pDocMgrFocus;
  _activateFlags = dwFlags;

  _pThreadMgr = pThreadMgr;
  _tfClientId = tfClientId;

  if (!_InitThreadMgrEventSink())
    goto ExitError;

  if ((_pThreadMgr->GetFocus(&pDocMgrFocus) == S_OK) &&
      (pDocMgrFocus != NULL)) {
    _InitTextEditSink(pDocMgrFocus);
  }

  if (!_InitKeyEventSink())
    goto ExitError;

  _InitDisplayAttributeGuidAtom();

  if (!_InitPreservedKey())
    goto ExitError;

  if (!_InitLanguageBar())
    goto ExitError;

  if (!_IsKeyboardOpen())
    _SetKeyboardOpen(TRUE);

  if (!_InitCompartment())
    goto ExitError;

  if (!_InitThreadFocusSink())
    goto ExitError;

  _InitPushWindow();

  m_client.SetPushCallback([this](const sayit::PushCommand& cmd) {
    {
      std::lock_guard<std::mutex> lock(_pushMu);
      if (_pushQueue.size() < 64) {
        _pushQueue.push_back(cmd);
      }
    }
    HWND wnd = _hPushWnd;
    if (wnd != NULL) {
      PostMessageW(wnd, WM_SAYIT_PUSH, 0, 0);
    }
  });

  _RefreshPasswordState();
  _EnsureServerConnected(true);

  return S_OK;

ExitError:
  Deactivate();
  return E_FAIL;
}

com_ptr<ITfContext> WeaselTSF::_GetFocusedContext() {
  com_ptr<ITfContext> ctx;
  if (!_pThreadMgr)
    return ctx;
  com_ptr<ITfDocumentMgr> docMgr;
  if (_pThreadMgr->GetFocus(&docMgr) == S_OK && docMgr != nullptr) {
    docMgr->GetTop(&ctx);
  }
  return ctx;
}

bool WeaselTSF::_RefreshPasswordState(ITfContext* pContext) {
  bool is_pwd = IsHwndPasswordStyle(_GetFocusedContextWindow());
  com_ptr<ITfContext> ctx = pContext ? com_ptr<ITfContext>(pContext)
                                     : _GetFocusedContext();
  if (!is_pwd && ctx != nullptr && _tfClientId != TF_CLIENTID_NULL) {
    com_ptr<CReadInputScopeEditSession> session;
    session.Attach(new CReadInputScopeEditSession(this, ctx, &is_pwd));
    if (session != nullptr) {
      HRESULT hr = S_OK;
      ctx->RequestEditSession(_tfClientId, session, TF_ES_SYNC | TF_ES_READ,
                              &hr);
    }
  }
  _isPasswordField = is_pwd;
  return is_pwd;
}

sayit::FocusInfo WeaselTSF::_BuildFocusInfo(ITfContext* pContext) {
  sayit::FocusInfo info;
  HWND hwnd = _GetFocusedContextWindow();
  info.hwnd = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(hwnd));
  info.pid = GetCurrentProcessId();
  info.tid = GetCurrentThreadId();
  info.is_immersive = isImmersive();
  info.is_password = _RefreshPasswordState(pContext);
  info.is_readonly = (_IsKeyboardDisabled() != FALSE);
  return info;
}

STDMETHODIMP WeaselTSF::OnSetThreadFocus() {
  std::wstring toggleSetting{};
  RegGetStringValue(HKEY_CURRENT_USER, WEASEL_REG_KEY, L"ToggleImeOnOpenClose",
                    toggleSetting);
  _isToOpenClose = (toggleSetting == L"yes");

  auto focus = _BuildFocusInfo();
  if (_EnsureServerConnected(true)) {
    if (m_client.FocusIn(focus)) {
      _status = m_client.GetStatus();
      _cand->style().inline_preedit = m_client.GetConfig().inline_preedit;
      _cand->style().enhanced_position = m_client.GetConfig().enhanced_position;
      _UpdateLanguageBar(_status);
    }
  }
  return S_OK;
}

STDMETHODIMP WeaselTSF::OnKillThreadFocus() {
  HWND hwnd = _GetFocusedContextWindow();
  m_client.FocusOut(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(hwnd)));
  _AbortComposition();
  return S_OK;
}

BOOL WeaselTSF::_InitThreadFocusSink() {
  com_ptr<ITfSource> pSource;
  if (FAILED(_pThreadMgr->QueryInterface(IID_ITfSource, (void**)&pSource)))
    return FALSE;
  if (FAILED(pSource->AdviseSink(IID_ITfThreadFocusSink,
                                 (ITfThreadFocusSink*)this,
                                 &_dwThreadFocusSinkCookie)))
    return FALSE;
  return TRUE;
}

void WeaselTSF::_UninitThreadFocusSink() {
  if (_dwThreadFocusSinkCookie == TF_INVALID_COOKIE || !_pThreadMgr)
    return;
  com_ptr<ITfSource> pSource;
  if (SUCCEEDED(_pThreadMgr->QueryInterface(IID_ITfSource, (void**)&pSource))) {
    pSource->UnadviseSink(_dwThreadFocusSinkCookie);
  }
  _dwThreadFocusSinkCookie = TF_INVALID_COOKIE;
}

STDMETHODIMP WeaselTSF::OnActivated(REFCLSID clsid,
                                    REFGUID guidProfile,
                                    BOOL isActivated) {
  if (!IsEqualCLSID(clsid, c_clsidTextService)) {
    return S_OK;
  }

  if (isActivated) {
    if (_EnsureServerConnected(true)) {
      auto focus = _BuildFocusInfo();
      if (m_client.FocusIn(focus)) {
        _status = m_client.GetStatus();
        auto cfg = m_client.GetConfig();
        _cand->style().inline_preedit = cfg.inline_preedit;
        _cand->style().enhanced_position = cfg.enhanced_position;
      }
    }
    _ShowLanguageBar(TRUE);
    _UpdateLanguageBar(_status);
  } else {
    _DeleteCandidateList();
    _ShowLanguageBar(FALSE);
  }
  return S_OK;
}

void WeaselTSF::_Reconnect(bool allow_focus_probe) {
  if (!m_client.Connect(allow_focus_probe))
    return;
  auto focus = _BuildFocusInfo();
  if (m_client.StartSession(focus)) {
    _status = m_client.GetStatus();
    auto cfg = m_client.GetConfig();
    _cand->style().inline_preedit = cfg.inline_preedit;
    _cand->style().enhanced_position = cfg.enhanced_position;
    _UpdateLanguageBar(_status);
  }
}

bool WeaselTSF::_EnsureServerConnected(bool allow_focus_probe) {
  if (m_client.IsConnected() && m_client.SessionId() != 0) {
    return true;
  }
  _Reconnect(allow_focus_probe);
  return m_client.IsConnected() && m_client.SessionId() != 0;
}

BOOL WeaselTSF::_InitPushWindow() {
  if (_hPushWnd != NULL)
    return TRUE;

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &WeaselTSF::_PushWndProc;
  wc.hInstance = g_hInst;
  wc.lpszClassName = kPushWndClassName;
  RegisterClassExW(&wc);

  _hPushWnd = CreateWindowExW(0, kPushWndClassName, L"", 0, 0, 0, 0, 0,
                              HWND_MESSAGE, NULL, g_hInst, this);
  return _hPushWnd != NULL;
}

void WeaselTSF::_UninitPushWindow() {
  if (_hPushWnd != NULL) {
    SetWindowLongPtrW(_hPushWnd, GWLP_USERDATA, 0);
    DestroyWindow(_hPushWnd);
    _hPushWnd = NULL;
  }
  std::lock_guard<std::mutex> lock(_pushMu);
  _pushQueue.clear();
}

LRESULT CALLBACK WeaselTSF::_PushWndProc(HWND hwnd,
                                         UINT msg,
                                         WPARAM wParam,
                                         LPARAM lParam) {
  if (msg == WM_NCCREATE) {
    auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                      reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    return TRUE;
  }

  auto* self =
      reinterpret_cast<WeaselTSF*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (self && msg == WM_SAYIT_PUSH) {
    self->_DrainPushQueue();
    return 0;
  }
  return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void WeaselTSF::_DrainPushQueue() {
  std::deque<sayit::PushCommand> batch;
  {
    std::lock_guard<std::mutex> lock(_pushMu);
    batch.swap(_pushQueue);
  }
  for (const auto& cmd : batch) {
    _HandleServerPush(cmd);
  }
}

void WeaselTSF::_HandleServerPush(const sayit::PushCommand& cmd) {
  if (cmd.op == sayit::PushOp::UpdateStatus) {
    _status = cmd.status;
    _UpdateLanguageBar(_status);
    return;
  }

  com_ptr<ITfContext> pCtx = _GetFocusedContext();
  if (!pCtx)
    pCtx = _pEditSessionContext;
  if (!pCtx)
    return;

  // Never inject voice text into disabled or password fields.
  if (_IsKeyboardDisabled() || _RefreshPasswordState(pCtx)) {
    if (_IsComposing()) {
      _EndComposition(pCtx, TRUE, TRUE);
    }
    return;
  }

  _pEditSessionContext = pCtx;

  switch (cmd.op) {
    case sayit::PushOp::SetComposition: {
      if (cmd.text.empty()) {
        if (_IsComposing()) {
          _EndComposition(pCtx, TRUE, TRUE);
        }
        _status.composing = false;
        break;
      }
      if (!_IsComposing()) {
        _StartComposition(pCtx, FALSE);
      }
      auto ctx = std::make_shared<weasel::Context>();
      ctx->preedit.str = cmd.text;
      weasel::TextAttribute attr;
      attr.type = weasel::HIGHLIGHTED;
      attr.range.start = 0;
      attr.range.end = static_cast<int>(cmd.text.size());
      attr.range.cursor = cmd.cursor;
      ctx->preedit.attributes.push_back(attr);
      _status.composing = true;
      _ShowInlinePreedit(pCtx, ctx);
      _UpdateCompositionWindow(pCtx);
      break;
    }
    case sayit::PushOp::CommitText: {
      if (!cmd.text.empty()) {
        if (!_IsComposing()) {
          _StartComposition(pCtx, FALSE);
        }
        _InsertText(pCtx, cmd.text);
        _EndComposition(pCtx, FALSE, TRUE);
        _committed = TRUE;
      } else if (_IsComposing()) {
        _EndComposition(pCtx, TRUE, TRUE);
      }
      _status.composing = false;
      break;
    }
    case sayit::PushOp::CancelComposition: {
      if (_IsComposing()) {
        _EndComposition(pCtx, TRUE, TRUE);
      }
      _status.composing = false;
      break;
    }
    default:
      break;
  }
}
