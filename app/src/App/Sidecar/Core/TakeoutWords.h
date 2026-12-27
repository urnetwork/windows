// The page of the readable copy (ST21): what it shows in each state, when a copy that the
// person asked for begins, and what its ids say, as keys of the words. The ids are the sdk's
// (sidecar_takeout.go). Null for what this app doesn't know: that row is left out.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace urnw::sidecar {

enum class TakeoutFace { Unknown, Ask, Running, Stopped, Done };

inline TakeoutFace TakeoutFaceOf(std::string_view state) {
  if (state == "idle" || state == "counting" || state == "ready") return TakeoutFace::Ask;
  // one that waits for the connection goes on by itself
  if (state == "running" || state == "waiting") return TakeoutFace::Running;
  if (state == "stopped") return TakeoutFace::Stopped;
  if (state == "done") return TakeoutFace::Done;
  return TakeoutFace::Unknown;
}

// The person picked a folder for the copy. It begins once the snapshot has looked at that
// folder and says that it can, and not at all where something stands in the way.
enum class TakeoutStart { Wait, Begin, Stop };

struct TakeoutPicked {
  // the snapshot is of the folder that was picked
  bool isPlace = false;
  // which is still looked at
  bool isReading = false;
  bool canBegin = false;
  // of this folder, not of what was tried before it
  bool hasError = false;
};

inline TakeoutStart TakeoutStartOf(const TakeoutPicked& now) {
  if (now.hasError) return TakeoutStart::Stop;
  if (!now.isPlace || now.isReading) return TakeoutStart::Wait;
  return now.canBegin ? TakeoutStart::Begin : TakeoutStart::Stop;
}

inline const char* TakeoutPartKey(std::string_view part) {
  if (part == "files") return "takeout_part_files";
  if (part == "repositories") return "takeout_part_repositories";
  if (part == "mail") return "takeout_part_mail";
  if (part == "logins") return "takeout_part_logins";
  if (part == "sessions") return "takeout_part_sessions";
  if (part == "programs") return "takeout_part_programs";
  if (part == "settings") return "takeout_part_settings";
  return nullptr;
}

// What isn't in the copy. `counted` ones say how many there are.
struct TakeoutLeftWords {
  const char* key = nullptr;
  bool counted = false;
};

inline TakeoutLeftWords TakeoutLeftKey(std::string_view left) {
  if (left == "old_versions") return {"takeout_left_old_versions", true};
  if (left == "elsewhere") return {"takeout_left_elsewhere", true};
  if (left == "mail_elsewhere") return {"takeout_left_mail_elsewhere"};
  if (left == "calendars") return {"takeout_left_calendars"};
  if (left == "passkeys") return {"takeout_left_passkeys"};
  if (left == "logins") return {"takeout_left_logins"};
  if (left == "logins_here") return {"takeout_left_logins_here"};
  if (left == "team") return {"takeout_left_team", true};
  if (left == "team_closed") return {"takeout_left_team_closed", true};
  if (left == "groups") return {"takeout_left_groups", true};
  if (left == "members") return {"takeout_left_members", true};
  if (left == "drafts") return {"takeout_left_drafts", true};
  if (left == "unread") return {"takeout_left_unread", true};
  return {};
}

// What belongs in the copy and can't be read is told in rows: the first ones, and the rest once
// the person asks for them.
constexpr size_t kTakeoutMissingShown = 5;

inline size_t TakeoutMissingRows(size_t listed, bool all) {
  return all ? listed : std::min(listed, kTakeoutMissingShown);
}

// How many a copy that has ended goes without beyond its rows. Nothing while some of them are
// still folded away.
inline int64_t TakeoutMissingMore(int64_t missing, size_t listed, size_t shown) {
  if (shown < listed) return 0;
  return std::max<int64_t>(0, missing - static_cast<int64_t>(shown));
}

// Why it didn't begin, or stopped: null for no error. The unlock's own ids go to
// TakeoutUnlockKey first.
inline const char* TakeoutErrorKey(std::string_view error) {
  if (error.empty()) return nullptr;
  if (error == "folder") return "takeout_error_folder";
  if (error == "folder_gone") return "takeout_error_folder_gone";
  if (error == "folder_other") return "takeout_error_folder_other";
  if (error == "no_room") return "takeout_error_no_room";
  if (error == "network") return "takeout_error_network";
  if (error == "locked") return "takeout_error_locked";
  if (error == "busy") return "takeout_error_busy";
  if (error == "typed") return "takeout_error_typed";
  if (error == "unlock") return "takeout_error_unlock";
  if (error == "person_only") return "takeout_error_person_only";
  if (error == "unavailable") return "takeout_error_unavailable";
  return "takeout_error_failed";
}

// What the computer's unlock says where nothing was copied: its own words where they fit
// here, but not those that speak of a saved login.
inline const char* TakeoutUnlockKey(std::string_view unlock) {
  if (unlock == "UNLOCK_STILL_OPEN") return "unlock_still_open";
  if (unlock == "UNLOCK_TOO_MANY") return "unlock_too_many";
  if (unlock == "UNLOCK_NOT_SET_UP") return "unlock_not_set_up";
  if (unlock == "UNLOCK_NO_DISPLAY") return "unlock_no_display";
  return "takeout_error_unlock";
}

// The copy's own folder isn't where it was: the person can say where it is now.
inline bool TakeoutFolderMoved(std::string_view error) { return error == "folder_gone" || error == "folder_other"; }

}  // namespace urnw::sidecar
