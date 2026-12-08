// The feedback form's Send button, decided pure so
// tools/feedback-send-tests.cpp can pin it on any host against the header the
// app compiles.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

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

}  // namespace urnw
