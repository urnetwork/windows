// The feedback form's Send button, and the line a send that did not go
// through shows, decided pure so tools/feedback-send-tests.cpp can pin them on
// any host against the header the app compiles.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

#include "ApiErrorKind.h"

namespace urnw {

// What the Send button shows.
struct FeedbackSendButton {
  // false while the request is out, so one press is one report, and while the
  // form has nothing to send
  bool enabled;
  // store key of the button label (and its automation name)
  std::string_view labelKey;
};

// The button only went disabled while the request was out and kept reading
// "Send", so a slow send looked like a dead button. It reads "Sending…" until
// the answer lands; either answer puts "Send" back (on a failure the text
// stays, so Send is the retry).
//
// `formSendable` is the sdk's rule for the form (urnet::feedbackSendEnabled:
// some text or a rating). The button used to be enabled for an empty form,
// which sent feedback with no text and no stars.
inline FeedbackSendButton FeedbackSendButtonFor(bool sending, bool formSendable) {
  if (sending) return {false, "feedback_sending"};
  return {formSendable, "send"};
}

// What a send that did not go through says, on the window-level snackbar. The
// form keeps its text and rating either way, so Send is the retry.
struct FeedbackSendFailure {
  // store key of the line
  std::string_view lineKey;
  // the feedback may have arrived: a warning rather than an error
  bool unconfirmed;
};

// `callKind` is the sdk's kind of the call's failure (apierror::FailureOf),
// "" when the server answered and refused it. A send whose outcome is unknown
// may have arrived, and a second is a second feedback: it says it couldn't
// confirm, and to check before sending again (owner decision 2). One that ran
// nothing says to sign in again or that the service is busy.
inline FeedbackSendFailure FeedbackSendFailureFor(std::string_view callKind) {
  if (apierror::MayHaveTakenEffect(callKind)) return {"feedback_send_outcome_unknown", true};
  if (const char* shared = apierror::SharedKeyFor(callKind)) return {shared, false};
  return {"error_sending_feedback", false};
}

}  // namespace urnw
