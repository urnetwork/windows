// What the ids of the git repositories on Storage are called, as keys of the words
// (DESIGN-UI.md D-UI-145).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace urnw::sidecar {

// The name as it is sent: without the spaces around it.
inline std::string RepositoryNameOf(std::string_view typed) {
  const size_t first = typed.find_first_not_of(" \t");
  if (first == std::string_view::npos) return {};
  return std::string(typed.substr(first, typed.find_last_not_of(" \t") - first + 1));
}

// What this device may do in one, null where it may do everything, which needs no words.
inline const char* RepositoryAccessKey(std::string_view access) {
  if (access == "write") return nullptr;
  if (access == "read") return "storage_repository_reads";
  return "storage_repository_closed";
}

// Why none was made, null once one was.
inline const char* RepositoryRefusalKey(std::string_view refusal) {
  if (refusal.empty()) return nullptr;
  if (refusal == "taken") return "storage_repository_error_taken";
  if (refusal == "elsewhere") return "storage_repository_error_elsewhere";
  if (refusal == "unfinished") return "storage_repository_error_unfinished";
  if (refusal == "name") return "storage_repository_error_name";
  if (refusal == "no_team") return "storage_repository_error_no_team";
  if (refusal == "directory") return "storage_repository_error_directory";
  if (refusal == "full") return "storage_repository_error_full";
  if (refusal == "holder_offline") return "storage_repository_error_holder_offline";
  if (refusal == "unreachable") return "storage_repository_error_unreachable";
  if (refusal == "max_count") return "storage_repository_error_max_count";
  if (refusal == "device") return "storage_repository_error_device";
  if (refusal == "cant_read") return "storage_repository_error_cant_read";
  if (refusal == "not_enrolled") return "storage_repository_error_not_enrolled";
  if (refusal == "unavailable") return "storage_repository_error_unavailable";
  return "storage_repository_error_failed";
}

// ---- a teammate's repository ----

// What a person may do in one, or asks for (SidecarAccess*). Null for nothing, and for one
// that isn't known here: nobody is told that they have less or more than they have.
inline const char* SharedAccessKey(std::string_view access) {
  if (access == "reader") return "team_rule_way_read";
  if (access == "writer") return "team_rule_way_write";
  if (access == "deposit") return "repo_access_add_only";
  return nullptr;
}

// For how long access can be asked for. Null for a length without words of its own.
inline const char* AccessHoursKey(int64_t hours) {
  if (hours == 1) return "filelink_hour";
  if (hours == 24) return "filelink_day";
  if (hours == 7 * 24) return "filelink_week";
  if (hours == 30 * 24) return "filelink_month";
  return nullptr;
}

// Where the person stands with one (SidecarTeamProject*). Null where there is nothing to
// say, or where the words take a date or an access.
inline const char* TeamRepositoryStateKey(std::string_view state, bool closed) {
  if (state == "approved") return "repo_access_approved";
  if (state == "denied") return "repo_access_denied";
  if (state == "expired") return "repo_access_expired";
  if (state == "ended") return "repo_access_ended";
  if (state == "own") return "bot_file_yours";
  if (state == "none" && closed) return "repo_access_closed";
  return nullptr;
}

// Why something wasn't done (SidecarTeamProjectError*), null for "". `named`: the device
// that answers has a name, which "elsewhere" takes.
inline const char* TeamRepositoryErrorKey(std::string_view error, bool named) {
  if (error.empty()) return nullptr;
  if (error == "limit") return "repo_access_error_limit";
  if (error == "closed") return "repo_access_error_closed";
  if (error == "gone") return "repo_access_error_gone";
  if (error == "elsewhere") return named ? "repo_access_error_elsewhere" : "repo_access_error_gone";
  if (error == "off") return "repo_access_error_off";
  // neither done nor failed
  if (error == "unsure") return "repo_access_error_unsure";
  if (error == "not_confirmed") return "repo_access_error_not_confirmed";
  if (error == "offline") return "bot_thr_offline";
  if (error == "update_required") return "ur_older_than_app";
  return "filelink_error_failed";
}

// What was done (SidecarTeamProjectAct*). "end" takes the person's name.
inline const char* TeamRepositoryDoneKey(std::string_view act) {
  if (act == "ask") return "repo_access_asked";
  if (act == "take_back") return "repo_access_taken_back";
  if (act == "show") return "storage_repository_shown";
  if (act == "hide") return "repo_access_hidden";
  if (act == "end") return "repo_access_end_done";
  return nullptr;
}

}  // namespace urnw::sidecar
