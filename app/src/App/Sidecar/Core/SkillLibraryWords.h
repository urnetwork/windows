// What the ids of the skill library are called, as keys of the words (DESIGN-UI.md T87, T8 and
// T54): where the library is, and why an act on it, or on a skill, wasn't done.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// Where the library is, for one that isn't here. Null for one that is, whose date and size are
// said, and for an id that this app doesn't know. `failed`: the last download came to nothing,
// and none is under way.
inline const char* SkillLibraryStateKey(std::string_view state, bool failed) {
  if (state == "coming") return failed ? "skill_library_failed_download" : "skill_library_coming";
  if (state == "waiting") return "skill_library_waiting";
  if (state == "deleted") return "skill_library_not_here";
  return nullptr;
}

// Why nothing was done. Null where the core's own words say it, as for an id that this app
// doesn't know. Where the storage is the reason, StorageWordsKey has the words.
inline const char* SkillLibraryErrorKey(std::string_view error) {
  if (error == "offline") return "connected_apps_unconfirmed";
  if (error == "not_built") return "sidecar_state_unavailable";
  if (error == "update_required") return "ur_older_than_app";
  if (error == "not_allowed") return "skill_library_error_agent";
  if (error == "gone") return "bot_agent_gone";
  return nullptr;
}

}  // namespace urnw::sidecar
