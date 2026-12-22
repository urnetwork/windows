// The words for where the sidecar and the daemon that has it stand: the ids the
// sdk gives, to the catalog keys of one line, one button and one failure for a
// person. Nothing else is decided here. Which state holds, what a screen may do in
// it and what is offered are the sdk's (plan/VIEW-CONTROLLERS.md,
// plan/DESKTOP-DAEMON.md section 1).
//
// The states before "unavailable" and their keys are Android's
// (sidecar/SidecarStatePresentation.kt), case for case; the reasons of a desktop's
// daemon are the Linux app's too (sidecar/StateWords.hpp).
//
// Pure and header-only: tools/sidecar-core-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// The key of the state's line. An id this app does not know reads as not set up
// or not available, never as working.
inline const char* StateWordsKey(std::string_view state, std::string_view reason) {
  struct Row {
    std::string_view state;
    // "" answers for a reason with no line of its own
    std::string_view reason;
    const char* key;
  };
  static constexpr Row kRows[] = {
      {"off", "", "sidecar_state_off"},
      {"not_signed_in", "", "sidecar_state_not_signed_in"},
      {"paused", "", "sidecar_state_paused"},
      {"starting", "", "sidecar_state_starting"},
      {"locked", "", "sidecar_state_locked"},
      {"setting_up", "", "sidecar_state_setting_up"},
      {"unenrolled", "", "sidecar_state_unenrolled"},
      {"unenrolled", "expired", "sidecar_state_signing_in_again"},
      {"unenrolled", "refused", "sidecar_state_signing_in_again"},
      {"unenrolled", "parent_lost", "sidecar_state_signing_in_again"},
      {"unenrolled", "session_ended", "sidecar_state_session_ended"},
      {"unenrolled", "keystore_lost", "sidecar_state_keystore_lost"},
      {"offline", "", "sidecar_state_offline"},
      {"offline", "subprotocol_store_failed", "sidecar_state_store_failed"},
      {"online", "", "sidecar_state_online"},
      {"revoked", "", "sidecar_state_revoked"},
      {"unavailable", "", "sidecar_state_unavailable"},
      {"unavailable", "not_preview", "sidecar_state_not_preview"},
      {"unavailable", "enroll_refused", "sidecar_state_enroll_refused"},
      {"unavailable", "keystore_failed", "sidecar_state_keystore_failed"},
      {"unavailable", "open_failed", "sidecar_state_open_failed"},
      // a desktop's daemon, attached before and not answering now
      {"reconnecting", "", "sidecar_state_offline"},
      // and why there is none
      {"unavailable", "signed_out", "sidecar_state_not_signed_in"},
      {"unavailable", "no_device", "sidecar_state_setting_up"},
      {"unavailable", "not_installed", "sidecar_state_not_installed"},
      {"unavailable", "no_daemon", "sidecar_state_no_daemon"},
      {"unavailable", "start_failed", "sidecar_state_open_failed"},
      {"unavailable", "no_sidecar", "sidecar_state_open_failed"},
      {"unavailable", "other_version", "sidecar_state_other_version"},
      // an app cannot unlock it: the person does, in a terminal
      {"unavailable", "locked", "sidecar_state_daemon_locked"},
      {"unavailable", "keystore_lost", "sidecar_state_keystore_lost"},
      {"unavailable", "not_paired", "sidecar_state_unenrolled"},
      {"unavailable", "other_sign_in", "sidecar_state_other_sign_in"},
      {"unavailable", "revoked", "sidecar_state_revoked"},
  };
  const char* fallback = nullptr;
  for (const Row& row : kRows) {
    if (row.state != state) continue;
    if (row.reason == reason) return row.key;
    if (row.reason.empty()) fallback = row.key;
  }
  return fallback ? fallback : "sidecar_state_unavailable";
}

// The key of the daemon's action as a button, or null where the person does it
// elsewhere (an update, an install, a sign-in, an unlock) and the state's line is
// all there is.
inline const char* DaemonActionKey(std::string_view action) {
  if (action == "retry") return "retry";
  if (action == "pair") return "sidecar_pair_action";
  if (action == "restart") return "sidecar_restart_action";
  return nullptr;
}

// The key of why the last action failed, or null while there is nothing to say.
inline const char* DaemonActionErrorKey(std::string_view error) {
  if (error.empty()) return nullptr;
  if (error == "pair_limit") return "client_limit_reached";
  if (error == "pair_refused") return "sidecar_state_enroll_refused";
  // pair_unready, restart_failed, daemon_lost, failed, and any a later sdk adds
  return "sidecar_state_open_failed";
}

}  // namespace urnw::sidecar
