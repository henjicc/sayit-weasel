#include "stdafx.h"
#include "WeaselTSF.h"
#include <KeyEvent.h>
#include "CandidateList.h"

static weasel::KeyEvent prevKeyEvent;
static BOOL prevfEaten = FALSE;
static int keyCountToSimulate = 0;

void WeaselTSF::_ProcessKeyEvent(ITfContext* pContext,
                                 WPARAM wParam,
                                 LPARAM lParam,
                                 BOOL* pfEaten) {
  // Never intercept keys in disabled, closed, or password fields.
  if ((_isToOpenClose && !_IsKeyboardOpen()) || _IsKeyboardDisabled() ||
      _isPasswordField) {
    *pfEaten = FALSE;
    return;
  }

  // Fast-fail silent English passthrough when SayIt main process is unavailable.
  if (!_EnsureServerConnected(false)) {
    *pfEaten = FALSE;
    return;
  }

  weasel::KeyEvent ke;
  GetKeyboardState(_lpbKeyState);
  KeyInfo kinfo(lParam);
  if (!ConvertKeyEvent(static_cast<UINT>(wParam), kinfo, _lpbKeyState, ke)) {
    *pfEaten = FALSE;
  } else {
    if (_cand->GetIsReposition()) {
      if (ke.keycode == ibus::Up)
        ke.keycode = ibus::Down;
      else if (ke.keycode == ibus::Down)
        ke.keycode = ibus::Up;
    }
    if (!keyCountToSimulate) {
      *pfEaten = (BOOL)m_client.ProcessKeyEvent(
          ke, static_cast<uint32_t>(wParam), static_cast<uint32_t>(kinfo.scanCode),
          kinfo.isKeyUp != 0);
      // 空闲时单按 Shift 会切换中英文，但放行的松键不会进入 DoEditSession。
      if (!*pfEaten && kinfo.isKeyUp &&
          (ke.keycode == ibus::Shift_L || ke.keycode == ibus::Shift_R)) {
        const auto status = m_client.GetStatus();
        if (status.ascii_mode != _status.ascii_mode) {
          _status = status;
          _UpdateLanguageBar(_status);
        }
      }
    }

    if (ke.keycode == ibus::Caps_Lock) {
      if (prevKeyEvent.keycode == ibus::Caps_Lock && prevfEaten == TRUE &&
          (ke.mask & ibus::RELEASE_MASK) && (!keyCountToSimulate)) {
        if ((GetKeyState(VK_CAPITAL) & 0x01)) {
          if (_committed || (!*pfEaten && _status.composing)) {
            keyCountToSimulate = 2;
            INPUT inputs[2];
            inputs[0].type = INPUT_KEYBOARD;
            inputs[0].ki = {VK_CAPITAL, 0, 0, 0, 0};
            inputs[1].type = INPUT_KEYBOARD;
            inputs[1].ki = {VK_CAPITAL, 0, KEYEVENTF_KEYUP, 0, 0};
            ::SendInput(sizeof(inputs) / sizeof(INPUT), inputs, sizeof(INPUT));
          }
        }
        *pfEaten = TRUE;
      }
      if (keyCountToSimulate)
        keyCountToSimulate--;
    }

    prevfEaten = *pfEaten;
    prevKeyEvent = ke;
  }
}

STDMETHODIMP WeaselTSF::OnSetFocus(BOOL fForeground) {
  if (fForeground) {
    auto focus = _BuildFocusInfo();
    if (_EnsureServerConnected(true)) {
      if (m_client.FocusIn(focus)) {
        _status = m_client.GetStatus();
        auto cfg = m_client.GetConfig();
        _cand->style().inline_preedit = cfg.inline_preedit;
        _cand->style().enhanced_position = cfg.enhanced_position;
        _UpdateLanguageBar(_status);
      }
    }
  } else {
    HWND hwnd = _GetFocusedContextWindow();
    m_client.FocusOut(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(hwnd)));
    _AbortComposition();
  }

  return S_OK;
}

STDMETHODIMP WeaselTSF::OnTestKeyDown(ITfContext* pContext,
                                      WPARAM wParam,
                                      LPARAM lParam,
                                      BOOL* pfEaten) {
  _fTestKeyUpPending = FALSE;
  if (_fTestKeyDownPending) {
    *pfEaten = TRUE;
    return S_OK;
  }
  bool wasComposing = _IsComposing();
  _ProcessKeyEvent(pContext, wParam, lParam, pfEaten);
  if (*pfEaten) {
    _UpdateComposition(pContext);
    _fTestKeyDownPending = TRUE;
  } else if (wasComposing) {
    // 放行给宿主的编辑快捷键（如 Ctrl+A / Ctrl+X / Ctrl+V / Ctrl+Z）若已让后端清空组合态，
    // 须在放行前同步清空并结束 TSF 内联组合，保证输入框选区/删除与输入法两端状态完全同步。
    sayit::KeyResponse resp;
    if (m_client.ConsumeLastResponse(resp) && !resp.status.composing) {
      _status = resp.status;
      _UpdateLanguageBar(_status);
      _EndComposition(pContext, TRUE, TRUE);
    }
  }
  return S_OK;
}

STDMETHODIMP WeaselTSF::OnKeyDown(ITfContext* pContext,
                                  WPARAM wParam,
                                  LPARAM lParam,
                                  BOOL* pfEaten) {
  _fTestKeyUpPending = FALSE;
  if (_fTestKeyDownPending) {
    _fTestKeyDownPending = FALSE;
    *pfEaten = TRUE;
  } else {
    bool wasComposing = _IsComposing();
    _ProcessKeyEvent(pContext, wParam, lParam, pfEaten);
    if (*pfEaten) {
      _UpdateComposition(pContext);
    } else if (wasComposing) {
      sayit::KeyResponse resp;
      if (m_client.ConsumeLastResponse(resp) && !resp.status.composing) {
        _status = resp.status;
        _UpdateLanguageBar(_status);
        _EndComposition(pContext, TRUE, TRUE);
      }
    }
  }
  return S_OK;
}

STDMETHODIMP WeaselTSF::OnTestKeyUp(ITfContext* pContext,
                                    WPARAM wParam,
                                    LPARAM lParam,
                                    BOOL* pfEaten) {
  _fTestKeyDownPending = FALSE;
  if (_fTestKeyUpPending) {
    *pfEaten = TRUE;
    return S_OK;
  }
  _ProcessKeyEvent(pContext, wParam, lParam, pfEaten);
  if (*pfEaten) {
    _UpdateComposition(pContext);
    _fTestKeyUpPending = TRUE;
  }
  return S_OK;
}

STDMETHODIMP WeaselTSF::OnKeyUp(ITfContext* pContext,
                                WPARAM wParam,
                                LPARAM lParam,
                                BOOL* pfEaten) {
  _fTestKeyDownPending = FALSE;
  if (_fTestKeyUpPending) {
    _fTestKeyUpPending = FALSE;
    *pfEaten = TRUE;
  } else {
    _ProcessKeyEvent(pContext, wParam, lParam, pfEaten);
    if (*pfEaten && !_async_edit)
      _UpdateComposition(pContext);
  }
  return S_OK;
}

STDMETHODIMP WeaselTSF::OnPreservedKey(ITfContext* pContext,
                                       REFGUID rguid,
                                       BOOL* pfEaten) {
  *pfEaten = FALSE;
  return S_OK;
}

BOOL WeaselTSF::_InitKeyEventSink() {
  com_ptr<ITfKeystrokeMgr> pKeystrokeMgr;
  if (_pThreadMgr->QueryInterface(IID_ITfKeystrokeMgr,
                                  (void**)&pKeystrokeMgr) != S_OK)
    return FALSE;

  HRESULT hr = pKeystrokeMgr->AdviseKeyEventSink(
      _tfClientId, (ITfKeyEventSink*)this, TRUE);
  return (hr == S_OK);
}

void WeaselTSF::_UninitKeyEventSink() {
  if (!_pThreadMgr)
    return;
  com_ptr<ITfKeystrokeMgr> pKeystrokeMgr;
  if (_pThreadMgr->QueryInterface(IID_ITfKeystrokeMgr,
                                  (void**)&pKeystrokeMgr) != S_OK)
    return;

  pKeystrokeMgr->UnadviseKeyEventSink(_tfClientId);
}

BOOL WeaselTSF::_InitPreservedKey() {
  return TRUE;
}

void WeaselTSF::_UninitPreservedKey() {}
