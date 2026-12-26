// What the ids of the git repositories on Storage are called, as keys of the words
// (DESIGN-UI.md D-UI-145).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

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

}  // namespace urnw::sidecar
