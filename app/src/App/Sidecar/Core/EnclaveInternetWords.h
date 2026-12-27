// How a rented computer reaches the internet, by the ids of the controller's snapshot, as keys
// of the words (decision 1577). The way that the computer has now is the row's value, and the
// one that was chosen is never told as that.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// Null where nobody knows. An exit's sentence has its name in it.
inline const char* InternetWayKey(std::string_view mode) {
  if (mode == "auto") return "approval_word_internet_exits";
  if (mode == "exit") return "models_exits_exit";
  if (mode == "none") return "approval_word_internet_none";
  if (mode == "direct") return "approval_word_internet_straight";
  return nullptr;
}

// How it stands, and why that isn't what was chosen, null for neither. The sentences of
// "unasked" and "changing" have the chosen way in them.
inline const char* InternetNoteKey(std::string_view state, std::string_view reason, std::string_view chosen) {
  const bool known = InternetWayKey(chosen) != nullptr;
  if (state == "unavailable") return "sidecar_state_unavailable";
  if (state == "unasked") return known ? "bridge_internet_unasked" : "sidecar_state_unavailable";
  if (reason == "changing") return known ? "bridge_internet_changing" : nullptr;
  if (reason == "unread") return "bridge_internet_unread";
  if (reason == "not_applied") return "bridge_internet_not_applied";
  return nullptr;
}

// Where a change stands that was asked for: it waits for the approval, or didn't go through.
inline const char* InternetStepKey(std::string_view step) {
  if (step == "working") return "bridge_internet_waits";
  if (step == "failed") return "compute_launch_failed";
  return nullptr;
}

// Why a way can't be chosen now, null where it can. One that is off for a reason this app
// doesn't know can't be chosen either.
inline const char* InternetWhyNotKey(bool available, std::string_view why) {
  if (available) return nullptr;
  if (why == "policy") return "models_exits_refused_policy";
  if (why == "after_input") return "bridge_internet_after_input";
  if (why == "unasked") return "bridge_internet_ask_later";
  return "sidecar_state_unavailable";
}

// What follows from the way that was asked for, null for nothing.
inline const char* InternetWarningKey(std::string_view warning) {
  if (warning == "took_input") return "approval_note_does_internet_after";
  if (warning == "provider_sees") return "approval_note_does_straight";
  return nullptr;
}

// ---- the person's provider keys, for its agents ---------------------------------

// What the person reads before the switch goes on, beside the question.
struct EnclaveKeysWarning {
  // null for none
  const char* key = nullptr;
  // false for a warning that this app doesn't know: then there is no button
  bool canAgree = true;
};
inline EnclaveKeysWarning EnclaveKeysWarningOf(std::string_view warning) {
  if (warning.empty()) return {};
  if (warning == "cathedral") return {.key = "bridge_enclave_keys_cathedral"};
  return {.canAgree = false};
}

}  // namespace urnw::sidecar
