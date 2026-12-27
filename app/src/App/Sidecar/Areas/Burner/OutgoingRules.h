// The words for the ids of mail that leaves the network by an answer from a category or by
// forwarding, as BurnerRules.h has them for the rest of Burner. Plain values in and out:
// app/tools/sidecar-outgoing-tests.cpp runs it.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string_view>

#include "Sidecar/Areas/Burner/BurnerRules.h"

namespace urnw::sidecar::burner {

namespace place {
inline constexpr const char* kForwarding = "B18-forwarding";
}  // namespace place

// Why mail to a category can't be answered (SidecarMailReplyCategory* of a message,
// SidecarMailComposeStateCategory* of the form); null for any other id.
constexpr const char* ReplyCategoryKey(std::string_view id) {
  if (id == "category_paused") return "burner_reply_category_paused";
  if (id == "category_ended") return "burner_reply_category_ended";
  return nullptr;
}

// How forwarding stands, on its row in Mail tools (SidecarMailForwardingOff, On, Paused);
// null while it isn't known.
constexpr const char* ForwardingKey(std::string_view stateId) {
  if (stateId == "off") return "off";
  if (stateId == "on") return "on";
  if (stateId == "paused") return "burner_paused";
  return nullptr;
}

// Why it is paused (PausedReasonId), in a sentence that has the address.
constexpr const char* ForwardingPausedKey(std::string_view reasonId) {
  return reasonId == "stopped" ? "burner_forwarding_paused_stopped" : "burner_forwarding_paused_refused";
}

// Why the last act on it was not done (SidecarMailErrorForward*).
constexpr const char* ForwardingRefusalKey(std::string_view errorId) {
  if (errorId == "MAIL_FORWARD_ADDRESS") return "burner_forwarding_error_address";
  if (errorId == "MAIL_FORWARD_CODE") return "burner_forwarding_error_code";
  if (errorId == "MAIL_FORWARD_NO_CODE") return "burner_forwarding_error_no_code";
  if (errorId == "MAIL_FORWARD_SOURCE") return "burner_forwarding_error_source";
  if (errorId == "MAIL_FORWARD_NOT_SENT") return "burner_forwarding_error_not_sent";
  return ChangeRefusalKey(errorId);
}

// Whether the act that was asked last is about the code that waits: what it came to stands
// at the code's field.
constexpr bool IsAboutCode(std::string_view taskKind) { return taskKind == "confirm" || taskKind == "drop_code"; }

// The tries that a code has at first. They are told from the first wrong one on.
inline constexpr int64_t kCodeTryCount = 5;

}  // namespace urnw::sidecar::burner
