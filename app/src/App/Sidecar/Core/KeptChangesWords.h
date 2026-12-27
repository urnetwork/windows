// What the ids of the page "Changes that aren't in your storage" (ST20) say, as keys of the
// words, and what a choice there asks before it is taken.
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
  if (error == "folder") return "unsent_error_folder";
  if (error == "unsure") return "unsent_error_unsure";
  return "unsent_error_failed";
}

// Asked is what can't be taken back, or puts one version in the place of the other.
enum class KeptChangeAsk { Nothing, Keep, KeepDeletes, Take, Delete };
// `take` is the sdk's SidecarStorageConflictTake*, and `removed` that the version deletes the
// file: there is nothing in it to lose.
inline KeptChangeAsk KeptChangeAskOf(std::string_view take, bool mineRemoved, bool theirsRemoved) {
  if (take == "mine") {
    if (mineRemoved) return KeptChangeAsk::KeepDeletes;
    return theirsRemoved ? KeptChangeAsk::Nothing : KeptChangeAsk::Keep;
  }
  if (take == "theirs") return mineRemoved ? KeptChangeAsk::Nothing : KeptChangeAsk::Take;
  if (take == "delete") return mineRemoved ? KeptChangeAsk::Nothing : KeptChangeAsk::Delete;
  return KeptChangeAsk::Nothing;
}

// The folder that the file at `path` is in, "" for none.
inline std::string_view FolderOfPath(std::string_view path) {
  const size_t end = path.find_last_of("\\/");
  if (end == std::string_view::npos) return {};
  // of a file on top of a disk, the disk with its slash
  return path.substr(0, end == 2 && path[1] == ':' ? 3 : end);
}

}  // namespace urnw::sidecar
