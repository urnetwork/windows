// What the ids of the page "Old versions of files" (ST19) say, as keys of the words.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// Why it didn't work, null where nothing did go wrong. One this app doesn't know failed.
inline const char* OldVersionsErrorKey(std::string_view error) {
  if (error.empty()) return nullptr;
  if (error == "changed") return "old_versions_error_changed";
  if (error == "gone") return "old_versions_error_gone";
  if (error == "holder_offline") return "old_versions_error_holder_offline";
  if (error == "limit") return "old_versions_error_limit";
  if (error == "locked") return "old_versions_error_locked";
  if (error == "not_allowed") return "old_versions_error_not_allowed";
  if (error == "nothing") return "old_versions_error_nothing";
  if (error == "storage_full") return "old_versions_error_storage_full";
  if (error == "too_large") return "old_versions_error_too_large";
  if (error == "too_late") return "old_versions_error_too_late";
  if (error == "typed") return "old_versions_error_typed";
  if (error == "unavailable") return "old_versions_error_unavailable";
  if (error == "unfollowed") return "old_versions_error_unfollowed";
  if (error == "unlock") return "old_versions_error_unlock";
  if (error == "unsure") return "old_versions_error_unsure";
  if (error == "update_required") return "ur_older_than_app";
  return "old_versions_error_failed";
}

// What is not deleted, null for one that this app has no words for: then it offers no delete.
inline const char* OldVersionsStaysKey(std::string_view stays) {
  if (stays == "small_files") return "old_versions_stays_small_files";
  if (stays == "full_copies") return "old_versions_stays_full_copies";
  if (stays == "may_full_copies") return "old_versions_stays_may_full_copies";
  if (stays == "offline_devices") return "old_versions_stays_offline_devices";
  if (stays == "undo_copies") return "old_versions_stays_undo_copies";
  return nullptr;
}

// Where a deletion stands, "pending" with its date. Null for one this app doesn't know.
inline const char* OldVersionsStateKey(std::string_view state) {
  if (state == "pending") return "old_versions_state_pending";
  if (state == "running") return "old_versions_state_running";
  if (state == "done") return "old_versions_state_done";
  if (state == "stopped") return "old_versions_state_stopped";
  if (state == "refused") return "old_versions_state_refused";
  if (state == "unsure") return "old_versions_state_unsure";
  return nullptr;
}

}  // namespace urnw::sidecar
