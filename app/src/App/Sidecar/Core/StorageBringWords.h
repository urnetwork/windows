// What the ids of files that come into the storage in use are called, as keys of the words
// (owner decision 1593): what comes along, what stays, what it waits for, and how the rows
// of "Bring files back" and "Full copies" stand. Null for none and for an id that this app
// doesn't know.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// A line's words, and whether they take a count.
struct StorageCountKey {
  const char* key = nullptr;
  bool counted = false;
};

// What comes along (SidecarStorageBroughtPart.KindId).
inline StorageCountKey StorageBroughtKey(std::string_view kind) {
  if (kind == "repositories") return {"storage_brought_repositories", true};
  if (kind == "mail") return {"storage_brought_mail"};
  if (kind == "addresses") return {"storage_brought_addresses"};
  if (kind == "vault") return {"storage_brought_vault"};
  if (kind == "agents") return {"storage_brought_agents"};
  if (kind == "settings") return {"storage_brought_settings"};
  return {};
}

// What the bringing waits for. The one for "holder" takes the device's name.
inline const char* StorageBringWaitsKey(std::string_view waits) {
  if (waits == "holder") return "storage_brought_waits_holder";
  if (waits == "room") return "storage_brought_waits_room";
  if (waits == "room_here") return "storage_brought_waits_room_here";
  if (waits == "app") return "storage_brought_waits_app";
  if (waits == "unmetered") return "storage_brought_waits_unmetered";
  if (waits == "readers") return "storage_brought_waits_readers";
  if (waits == "retry") return "storage_brought_waits_retry";
  return nullptr;
}

// Why something stayed where it was.
inline const char* StorageStaysKey(std::string_view reason) {
  if (reason == "other_member") return "storage_stays_other_member";
  if (reason == "not_admin") return "storage_stays_not_admin";
  if (reason == "readers") return "storage_stays_readers";
  if (reason == "new_readers") return "storage_stays_new_readers";
  if (reason == "rules") return "storage_stays_rules";
  if (reason == "differs") return "storage_stays_differs";
  if (reason == "access") return "storage_stays_access";
  if (reason == "left_out") return "storage_stays_left_out";
  if (reason == "unfinished") return "storage_stays_unfinished";
  if (reason == "git") return "storage_stays_git";
  if (reason == "git_file") return "storage_stays_git_file";
  return nullptr;
}

// The same in the list of what was picked, before anything is chosen: only that somebody new could
// read it, and that git's history can't come back yet. The other reasons are for the end.
inline const char* StorageBackStaysKey(std::string_view reason) {
  return reason == "new_readers" || reason == "git" || reason == "git_file" ? StorageStaysKey(reason) : nullptr;
}

// How a row of what was picked stands against the storage.
inline StorageCountKey StorageBackRowKey(std::string_view state) {
  if (state == "missing") return {"storage_back_missing"};
  if (state == "differs") return {"storage_back_differs", true};
  if (state == "erased") return {"storage_back_erased"};
  if (state == "same") return {"storage_back_same"};
  if (state == "closed") return {"storage_back_closed"};
  return {};
}

// Why the last step did nothing. One that isn't known says to try again.
inline const char* StorageBackErrorKey(std::string_view error) {
  if (error.empty()) return nullptr;
  if (error == "files") return "storage_back_error_files";
  if (error == "folder") return "storage_back_error_folder";
  if (error == "network") return "storage_back_error_network";
  if (error == "words") return "storage_back_error_words";
  if (error == "room") return "storage_back_error_room";
  if (error == "room_there") return "storage_back_error_room_there";
  if (error == "rules") return "storage_back_error_rules";
  return "storage_back_error_retry";
}

// What a copy's words take: nothing, the device's name, until when it has everything, or how
// much of it is there.
enum class StorageCopyTakes { Nothing, Device, Until, Sizes };
struct StorageCopyKey {
  const char* key = nullptr;
  StorageCopyTakes takes = StorageCopyTakes::Nothing;
};
inline StorageCopyKey StorageCopyKeyOf(std::string_view state) {
  if (state == "asked") return {"storage_copy_asked", StorageCopyTakes::Device};
  if (state == "copying") return {"storage_copy_copying", StorageCopyTakes::Sizes};
  // what it lacks because the holder's disk didn't give it has a line of its own
  if (state == "current" || state == "partial") return {"storage_copy_current", StorageCopyTakes::Until};
  if (state == "behind") return {"storage_copy_behind", StorageCopyTakes::Until};
  if (state == "ahead") return {"storage_copy_ahead"};
  if (state == "full") return {"storage_copy_full", StorageCopyTakes::Device};
  if (state == "damaged") return {"storage_copy_damaged"};
  if (state == "leaving") return {"storage_copy_leaving"};
  if (state == "left") return {"storage_copy_left"};
  return {};
}

// Why this device goes on apart from its network's storage, or from where that goes on
// (SidecarStorageSnapshot's apart_id). Null for an id without words, and for a storage of this
// device's own beside the network's: the first row brings its files in (owner decision 1593).
inline const char* StorageApartKey(std::string_view apart) {
  if (apart == "signed_out") return "storage_apart_signed_out";
  if (apart == "further") return "storage_apart_further";
  if (apart == "some_left") return "storage_apart_some_left";
  return nullptr;
}

}  // namespace urnw::sidecar
