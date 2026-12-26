// The words for where the sidecar and the daemon that has it stand: the ids the
// sdk gives, to the catalog keys of one line, one button and one failure for a
// person. Nothing else is decided here. Which state holds, what a screen may do in
// it and what is offered are the sdk's (plan/VIEW-CONTROLLERS.md,
// plan/DESKTOP-DAEMON.md section 1).
//
// A sidecar's own states and their keys are Android's
// (sidecar/SidecarStatePresentation.kt), case for case; the daemon's are the same
// words in every desktop app.
//
// Pure and header-only: tools/sidecar-core-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>
#include <string_view>
#include <utility>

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
      // nobody has started the person's network yet, or this device does now
      {"set_up", "", "set_up_title"},
      {"set_up", "asked", "sidecar_state_setting_up"},
      // it isn't in the network yet, and who lets it in
      {"waiting", "", "waiting_for_approval"},
      {"waiting", "device", "waiting_line_device"},
      {"waiting", "admin", "waiting_line_admin"},
      {"waiting", "code", "waiting_code_now"},
      {"waiting", "nobody", "waiting_nobody"},
      {"waiting", "removed", "waiting_code_removed"},
      // it restores its storage from an export, or waits after that; and the person has to act
      {"waiting", "restore", "storage_restore_under_way"},
      {"waiting", "restore_words", "storage_restore_needs_you"},
      {"unavailable", "", "sidecar_state_unavailable"},
      {"unavailable", "not_preview", "sidecar_state_not_preview"},
      {"unavailable", "enroll_refused", "sidecar_state_enroll_refused"},
      {"unavailable", "keystore_failed", "sidecar_state_keystore_failed"},
      {"unavailable", "open_failed", "sidecar_state_open_failed"},
      // the server is asked again by itself, so nothing is asked of the person
      {"unavailable", "no_answer", "sidecar_state_no_answer"},
      // a sign-in that names nobody: only a new one mends it
      {"unavailable", "person_unknown", "sidecar_state_not_signed_in"},
  };
  const char* fallback = nullptr;
  for (const Row& row : kRows) {
    if (row.state != state) continue;
    if (row.reason == reason) return row.key;
    if (row.reason.empty()) fallback = row.key;
  }
  return fallback ? fallback : "sidecar_state_unavailable";
}

// Where a computer with a sidecar stands in the person's network, as a state and a reason
// of StateWordsKey: "set_up" or "waiting", "" once it is in it, and while the daemon hasn't
// read that. A restore from an export comes first: it stands in the set-up's place, also
// while nobody has started the network. Then the start, which only the network's first
// device can be at.
inline std::pair<std::string, std::string> NetworkState(std::string_view networkStart, bool waiting,
                                                        std::string_view waitingBy) {
  if (waiting && (waitingBy == "restore" || waitingBy == "restore_words")) {
    return {"waiting", std::string(waitingBy)};
  }
  if (networkStart == "absent") return {"set_up", ""};
  if (networkStart == "asked" || networkStart == "return") return {"set_up", "asked"};
  if (waiting) return {"waiting", std::string(waitingBy)};
  return {};
}

// The key of why the person's storage can't be used now, for a read's error and a review's
// problem: their vault isn't made yet, its key hasn't come, or the storage moves. "" for
// any other id. `named` is whether the device that the move waits for has a name to say.
inline const char* StorageWordsKey(std::string_view id, bool named) {
  if (id == "vault_not_ready") return "storage_being_set_up";
  if (id == "vault_other_device") return "storage_finish_first_device";
  if (id == "vault_key_waiting") return "storage_key_other_device";
  if (id == "vault_key_no_device") return "storage_key_no_device";
  if (id == "storage_switching") return "storage_moving";
  if (id == "storage_switching_waits") return named ? "storage_moving_waits" : "storage_moving_waits_unnamed";
  return "";
}

// The key of why there is no sidecar here, from the desktop daemon's snapshot: its
// reason, the action that helps (which side of a version clash is older) and the one
// under way. `inApp`: this process runs the daemon, so the line doesn't speak of an
// `ur` that the person may never have installed. The app's own start never does.
inline const char* DaemonWordsKey(std::string_view reason, std::string_view action, std::string_view busy,
                                  bool inApp) {
  if (busy == "start") return "sidecar_state_starting";
  if (busy == "pair") return "sidecar_state_setting_up";
  // what somebody signed in here before pressed still runs: neither what nor whose is said
  if (busy == "other") return "ur_busy_other";
  // the system asks them in a window of its own
  if (busy == "unlock_dialog") return "ur_unlock_dialog";
  if (reason == "other_version") {
    if (action == "update_ur") return "ur_older_than_app";
    if (action == "update_app") return "ur_newer_than_app";
  }
  struct Row {
    std::string_view reason;
    const char* key;
    // in place of it while this process runs the daemon
    const char* inAppKey = nullptr;
  };
  static constexpr Row kRows[] = {
      {"signed_out", "sidecar_state_not_signed_in"},
      {"no_device", "sidecar_state_setting_up"},
      {"unsupported", "ur_unsupported"},
      {"no_daemon", "sidecar_state_unavailable"},
      {"start_failed", "sidecar_state_open_failed"},
      {"refused", "ur_refused", "sidecar_state_unavailable"},
      {"no_sidecar", "ur_not_ready", "sidecar_state_open_failed"},
      {"locked", "ur_unlock_line"},
      {"keystore_lost", "sidecar_state_keystore_lost"},
      {"not_paired", "ur_not_set_up"},
      {"other_sign_in", "ur_other_sign_in", "sidecar_state_other_sign_in"},
      {"revoked", "sidecar_state_revoked"},
      {"failed", "ur_no_answer", "sidecar_state_unavailable"},
  };
  for (const Row& row : kRows) {
    if (row.reason == reason) return inApp && row.inAppKey ? row.inAppKey : row.key;
  }
  return "sidecar_state_unavailable";
}

// The daemon's action while this computer's keys are locked, with a sidecar or without. The
// ten idle minutes alone never bring it: the next thing the person asks for opens the keys
// again by itself, and only where that couldn't is it the person's to press.
inline constexpr std::string_view kUnlock = "unlock";

// The key of the daemon's action as a button, or null where the person does it
// elsewhere (a sign-in) and the line above says so. An older ur is updated elsewhere
// too, and Retry then looks at once.
inline const char* DaemonActionKey(std::string_view action) {
  if (action == "retry" || action == "update_ur") return "retry";
  if (action == "update_app") return "dev_check_updates";
  if (action == "pair") return "ur_set_up_computer";
  if (action == kUnlock) return "ur_unlock";
  return nullptr;
}

// Why the network's first device can't be set up: the network is a Team, and nobody has
// bought its plan yet. The page offers the plan then.
inline constexpr std::string_view kTeamUnpaid = "team_unpaid";

// The key of why the last action failed, or null while there is nothing to say.
inline const char* DaemonActionErrorKey(std::string_view error, bool inApp) {
  if (error.empty()) return nullptr;
  if (error == "pair_refused" || error == "failed") return "sidecar_state_enroll_refused";
  if (error == "pair_limit") return "ur_set_up_limit";
  if (error == kTeamUnpaid) return "sidecar_state_team_unpaid";
  if (error == "pair_unready") return inApp ? "sidecar_state_starting" : "ur_set_up_unready";
  if (error == "wrong_pass") return "ur_unlock_wrong_pass";
  // where the snapshot says until when, that is said instead
  if (error == "too_many_tries") return "compute_redeem_rate_limited";
  if (error == "still_locked") return "ur_unlock_still_locked";
  if (error == "unlock_refused") return "ur_unlock_refused";
  if (error == "daemon_lost") return inApp ? "sidecar_state_unavailable" : "ur_ended";
  return "sidecar_state_unavailable";
}

}  // namespace urnw::sidecar
