#include "stdafx.h"
#include "WeaselTSF.h"
#include "CandidateList.h"

STDMETHODIMP WeaselTSF::DoEditSession(TfEditCookie ec) {
  sayit::KeyResponse resp;
  bool ok = m_client.ConsumeLastResponse(resp);
  if (!ok) {
    return S_OK;
  }

  _status = resp.status;
  _cand->style().inline_preedit = resp.config.inline_preedit;
  _cand->style().enhanced_position = resp.config.enhanced_position;

  auto context = std::make_shared<weasel::Context>(std::move(resp.context));

  _UpdateLanguageBar(_status);

  bool compositionEnded = false;
  if (_status.composing) {
    _pendingUIContext = context;
    _pendingUIStatus = _status;
    _hasPendingUI = true;
  }

  if (!resp.commit.empty()) {
    if (!_IsComposing()) {
      _StartComposition(_pEditSessionContext,
                        _fCUASWorkaroundEnabled && !resp.config.inline_preedit);
    }
    _InsertText(_pEditSessionContext, resp.commit);
    _EndComposition(_pEditSessionContext, false, !_status.composing);
    compositionEnded = true;
    _committed = TRUE;
  } else {
    _committed = FALSE;
  }

  if (_status.composing && (compositionEnded || !_IsComposing())) {
    _StartComposition(_pEditSessionContext,
                      _fCUASWorkaroundEnabled && !resp.config.inline_preedit);
  } else if (!_status.composing && _IsComposing()) {
    _EndComposition(_pEditSessionContext, true);
  }

  if (_IsComposing() && resp.config.inline_preedit) {
    _ShowInlinePreedit(_pEditSessionContext, context);
  }

  if (_IsComposing() && !compositionEnded) {
    _UpdateCompositionWindow(_pEditSessionContext);
  }

  if (!(_status.composing && _IsComposing())) {
    _UpdateUI(*context, _status);
  }

  return S_OK;
}
