// What the ids of the page "Changes that aren't in your storage" (ST20) say, as keys of the
// words, and what a choice there says and asks. Which there are is the sdk's.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// Why the storage doesn't have the change. One this app doesn't know: it was refused.
inline const char* KeptChangeReasonKey(std::string_view reason) {
  if (reason == "changed") return "unsent_reason_changed";
  if (reason == "not_allowed") return "unsent_reason_not_allowed";
  if (reason == "repository_gone") return "unsent_reason_repository_gone";
  if (reason == "no_room") return "unsent_reason_no_room";
  if (reason == "not_storable") return "unsent_reason_not_storable";
  if (reason == "failed") return "unsent_reason_failed";
  if (reason == "uncertain") return "unsent_reason_uncertain";
  if (reason == "content_lost") return "unsent_reason_content_lost";
  return "unsent_reason_refused";
}

// Why a choice did nothing, null for none. One this app doesn't know failed.
inline const char* KeptChangeErrorKey(std::string_view error) {
  if (error.empty()) return nullptr;
  if (error == "moved") return "unsent_error_moved";
  if (error == "waits") return "unsent_error_waits";
  if (error == "holder_offline") return "unsent_error_holder_offline";
  if (error == "no_room") return "unsaved_queue_full";
  if (error == "folder") return "unsent_error_folder";
  if (error == "unsure") return "unsent_error_unsure";
  if (error == "update_required") return "ur_older_than_app";
  return "unsent_error_failed";
}

// What a choice's button says, by urnet::SidecarStorageConflictChoice's label. Null for one
// this app doesn't know, which it then doesn't offer.
inline const char* KeptChangeLabelKey(std::string_view label) {
  if (label == "again") return "unsent_again";
  if (label == "mine") return "bot_file_keep";
  if (label == "keep_deleted") return "unsent_keep_deleted";
  if (label == "bring_back") return "unsent_keep_back";
  if (label == "theirs") return "bot_file_take";
  if (label == "keep_file") return "unsent_take_kept";
  if (label == "both") return "bot_file_copy";
  if (label == "delete") return "delete";
  if (label == "forget") return "unsent_forget";
  return nullptr;
}

// The question before a choice, by what it asks: its title and its line. Nulls for one this
// app doesn't know, whose choice it doesn't offer either.
struct KeptChangeQuestion {
  const char* title = nullptr;
  const char* line = nullptr;
};
inline KeptChangeQuestion KeptChangeQuestionOf(std::string_view asks, bool keepsNoOldVersions) {
  const char* kept = keepsNoOldVersions ? "unsent_keep_line_none" : "unsent_keep_line";
  if (asks == "keep") return {"unsent_keep_title", kept};
  if (asks == "keep_deleted") return {"unsent_keep_deleted_title", kept};
  if (asks == "take") return {"unsent_take_title", "unsent_take_line"};
  if (asks == "delete") return {"unsent_delete_title", "unsent_delete_line"};
  return {};
}

// The folder that the file at `path` is in, "" for none.
inline std::string_view FolderOfPath(std::string_view path) {
  const size_t end = path.find_last_of("\\/");
  if (end == std::string_view::npos) return {};
  // of a file on top of a disk, the disk with its slash
  return path.substr(0, end == 2 && path[1] == ':' ? 3 : end);
}

}  // namespace urnw::sidecar
