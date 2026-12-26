// What the ids of a file's link are called, as keys of the words (owner decision 1433).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string_view>

namespace urnw::sidecar {

// Why a link was not made, ended or opened; null where nothing went wrong.
inline const char* FileLinkErrorKey(std::string_view error) {
  if (error.empty()) return nullptr;
  if (error == "offline") return "filelink_error_offline";
  if (error == "file_changed") return "filelink_error_file_changed";
  if (error == "no_file") return "filelink_error_no_file";
  if (error == "no_space") return "filelink_error_no_space";
  if (error == "no_link") return "filelink_error_no_link";
  if (error == "other_network") return "filelink_error_other_network";
  if (error == "not_allowed") return "filelink_error_not_allowed";
  if (error == "not_served") return "filelink_error_not_served";
  if (error == "ended") return "filelink_error_ended";
  if (error == "spent") return "filelink_error_spent";
  if (error == "changed") return "filelink_error_changed";
  if (error == "cut_off") return "filelink_error_cut_off";
  if (error == "exists") return "filelink_error_exists";
  return "filelink_error_failed";
}

// Whether the same thing asked once more can go well.
inline bool FileLinkMayTryAgain(std::string_view error) {
  if (error == "offline" || error == "cut_off" || error == "not_served" || error == "file_changed") return true;
  // one that isn't known here too
  const char* key = FileLinkErrorKey(error);
  return key && std::string_view(key) == "filelink_error_failed";
}

// How long a link works besides its own end. Where the app is itself what serves it
// (`inApp`), it ends with the app.
inline const char* FileLinkWhileKey(std::string_view whileId, bool inApp) {
  if (whileId == "computer_on" && !inApp) return "filelink_while_computer";
  return whileId == "app_open" ? "filelink_while_app" : "filelink_while_app_runs";
}

// How often a link may be opened, null for a number that isn't offered here.
inline const char* FileLinkUsesKey(int64_t uses) {
  if (uses == 0) return "filelink_uses_any";
  if (uses == 1) return "filelink_uses_once";
  return uses == 10 ? "filelink_uses_ten" : nullptr;
}

}  // namespace urnw::sidecar
