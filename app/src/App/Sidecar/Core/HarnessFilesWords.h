// The files that a harness keeps itself and that may hold a redacted value, as keys of the
// words: what a file is, how it stands, and what is said with it and before it is rewritten.
// Of a later core's id it says no more than that the file still holds the value.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// SidecarPrivacyStore.Kind
inline const char* HarnessFileKey(std::string_view kind) {
  if (kind == "transcript") return "private_file_transcript";
  if (kind == "subagent") return "private_file_subagent";
  if (kind == "spill") return "private_file_spill";
  if (kind == "snapshot") return "private_file_snapshot";
  if (kind == "paste") return "private_file_paste";
  if (kind == "history") return "private_file_history";
  if (kind == "debug") return "private_file_debug";
  if (kind == "shell_snapshot") return "private_file_shell_snapshot";
  if (kind == "database") return "private_file_database";
  return "private_file_other";
}

// SidecarPrivacyStore*, SidecarPrivacyStore.StatusId. The first two say in how many places.
inline const char* HarnessFileStatusKey(std::string_view status) {
  if (status == "found") return "private_file_found";
  if (status == "redacted") return "private_file_redacted";
  if (status == "next") return "private_file_next";
  if (status == "in_use") return "private_file_in_use";
  if (status == "gone") return "private_file_gone";
  if (status == "ask_again") return "private_file_ask_again";
  if (status == "version") return "private_file_version";
  if (status == "format") return "private_file_format";
  if (status == "database") return "private_file_in_database";
  if (status == "linked") return "private_file_linked";
  if (status == "size") return "private_file_size";
  if (status == "permission") return "private_file_permission";
  return "private_file_kept";
}
inline bool HarnessFileCounts(std::string_view status) { return status == "found" || status == "redacted"; }

// SidecarPrivacyStoreNote*, of one file or of all of a tool's. Null where this app has no
// words for it.
inline const char* HarnessFileNoteKey(std::string_view note, bool all) {
  if (note == "left") return all ? "private_files_note_left" : "private_file_note_left";
  if (note == "sealed") return all ? "private_files_note_sealed" : "private_file_note_sealed";
  if (note == "snapshot") return all ? "private_files_note_snapshot" : "private_file_note_snapshot";
  return nullptr;
}

// SidecarPrivacyStoresNote*: what a search as a whole has to say. Null for nothing.
inline const char* HarnessFilesNoteKey(std::string_view note) {
  if (note == "more") return "private_files_more";
  if (note == "unread") return "private_files_unread";
  if (note == "not_found") return "private_files_not_found";
  return nullptr;
}

// SidecarPrivacyStoresSearch*: the button that looks on, or once more. Null for none.
inline const char* HarnessFilesSearchKey(std::string_view search) {
  if (search == "go_on") return "private_files_go_on";
  if (search == "again") return "waiting_look_again";
  return nullptr;
}

}  // namespace urnw::sidecar
