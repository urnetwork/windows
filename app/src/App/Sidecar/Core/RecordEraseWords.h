// What the ids of "Erase from the record" are called, as keys of the words (owner decision
// 1614): what goes, what stays, and why nothing went. A line that counts has its number in it.
// Null for an id that this app doesn't know, but for what goes and for a failure: neither is
// ever left unsaid.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

struct EraseLineWords {
  const char* key = nullptr;
  // its words have a place for the number
  bool counts = false;
};

inline EraseLineWords EraseGoesWords(std::string_view id) {
  if (id == "messages") return {"record_erase_goes_messages", true};
  if (id == "files") return {"record_erase_goes_files", true};
  if (id == "tools") return {"record_erase_goes_tools", true};
  if (id == "models") return {"record_erase_goes_models", true};
  return {"record_erase_goes_other", true};
}

inline EraseLineWords EraseStaysWords(std::string_view id) {
  if (id == "rest") return {"record_erase_stays_rest"};
  if (id == "runs") return {"record_erase_stays_runs", true};
  if (id == "helpers") return {"record_erase_stays_helpers", true};
  if (id == "shared") return {"record_erase_stays_shared", true};
  if (id == "calls") return {"record_erase_stays_calls", true};
  if (id == "search") return {"record_erase_stays_search", true};
  if (id == "open") return {"record_erase_stays_open"};
  if (id == "unsent") return {"record_erase_stays_unsent"};
  if (id == "team") return {"record_erase_stays_team"};
  if (id == "author") return {"record_erase_stays_author"};
  if (id == "memory") return {"record_erase_stays_memory"};
  if (id == "words") return {"record_erase_stays_words"};
  if (id == "copies") return {"record_erase_stays_copies"};
  if (id == "facts") return {"record_erase_stays_facts"};
  return {};
}

// Why it didn't go, or not all of it. The ids of a storage that can't be used now have the
// words that they have on every page (StorageWordsKey), and are asked for first.
inline const char* EraseErrorKey(std::string_view id) {
  if (id == "offline") return "record_erase_error_offline";
  if (id == "not_admin") return "record_erase_error_not_admin";
  if (id == "not_confirmed") return "record_erase_error_not_confirmed";
  if (id == "missing") return "record_erase_error_missing";
  if (id == "gone") return "record_erase_error_gone";
  if (id == "forever") return "record_erase_error_forever";
  if (id == "too_large") return "record_erase_error_too_large";
  if (id == "index_unavailable") return "record_erase_error_index_unavailable";
  return "record_erase_error_failed";
}

}  // namespace urnw::sidecar
