// What the ids of Automatic approvals are called, as keys of the words (DESIGN-COMPUTE 27).
// Null for none and for an id that this app doesn't know.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// Why the check isn't on this device (SidecarSafetyCheckState.ReasonId).
inline const char* SafetyCheckReasonKey(std::string_view reason) {
  if (reason == "memory") return "auto_approvals_check_reason_memory";
  if (reason == "device") return "auto_approvals_check_reason_device";
  if (reason == "browser") return "auto_approvals_browser_asks";
  if (reason == "no_approvals") return "auto_approvals_check_reason_no_approvals";
  if (reason == "off") return "auto_approvals_check_reason_off";
  if (reason == "offline") return "auto_approvals_check_reason_offline";
  if (reason == "space") return "auto_approvals_check_reason_space";
  if (reason == "changed") return "auto_approvals_check_reason_changed";
  if (reason == "absent") return "auto_approvals_check_reason_absent";
  if (reason == "engine") return "auto_approvals_check_reason_engine";
  return nullptr;
}

// What the check did with a request, and with what. `placed`: the record says where it went,
// which the sentence then names.
struct DecidedKey {
  const char* key = nullptr;
  // it takes the place
  bool takesPlace = false;
};
inline DecidedKey AutoApprovalKey(std::string_view outcome, std::string_view kind, bool placed) {
  const bool asked = outcome == "asked";
  if (kind == "support") return {asked ? "auto_approvals_asked_support" : "auto_approvals_did_support"};
  if (placed) {
    if (kind == "address") return {asked ? "auto_approvals_asked_address" : "auto_approvals_did_address", true};
    if (kind == "enclave") return {asked ? "auto_approvals_asked_enclave" : "auto_approvals_did_enclave", true};
    if (kind == "calendar") return {asked ? "auto_approvals_asked_calendar" : "auto_approvals_did_calendar", true};
    if (kind == "service") return {asked ? "auto_approvals_asked_service" : "auto_approvals_did_service", true};
  }
  return {asked ? "auto_approvals_asked_other" : "auto_approvals_did_other"};
}

}  // namespace urnw::sidecar
