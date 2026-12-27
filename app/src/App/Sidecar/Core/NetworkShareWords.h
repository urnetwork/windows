// What the ids of a share with another network are called, as keys of the words (owner
// decision 1434). Null for none and for an id that this app doesn't know: it is never said
// to work.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// Why this person or this device can't share with other networks.
inline const char* NetworkShareBlockedKey(std::string_view blocked) {
  if (blocked == "not_admin") return "netshare_blocked_not_admin";
  if (blocked == "device") return "netshare_blocked_device";
  if (blocked == "plan") return "netshare_blocked_plan";
  return nullptr;
}

// Why a share is paused, refused or ended. The ones for "renewal" and "ended_here" take a
// device's name; the latter has words of its own where that isn't known.
// One that is paused for its maker's sake goes on once they are an admin again: on the side
// that takes it that is the person who accepted it.
inline const char* NetworkShareReasonKey(std::string_view reason, std::string_view state, std::string_view side) {
  if (reason == "maker_left" && state == "paused") {
    return side == "taken" ? "netshare_reason_accepter_no_admin" : "netshare_reason_maker_no_admin";
  }
  if (reason == "own_plan") return "netshare_reason_own_plan";
  if (reason == "own_standing") return "netshare_reason_own_standing";
  if (reason == "other_network") return "netshare_reason_other_network";
  if (reason == "renewal") return "netshare_reason_renewal";
  if (reason == "time") return "netshare_reason_time";
  if (reason == "ended_there") return "netshare_reason_ended_there";
  if (reason == "ended_here") return "netshare_reason_ended_here";
  if (reason == "maker_left") return "netshare_reason_maker_left";
  if (reason == "addresses_changed") return "netshare_reason_addresses_changed";
  if (reason == "targets_gone") return "netshare_reason_targets_gone";
  if (reason == "no_room") return "netshare_reason_no_room";
  if (reason == "too_large") return "netshare_reason_too_large";
  return nullptr;
}

// What is wrong with a code that was entered, null while it is read and once it is good.
inline const char* NetworkShareLookErrorKey(std::string_view state) {
  if (state.empty() || state == "reading" || state == "ready") return nullptr;
  if (state == "own") return "netshare_look_own";
  if (state == "no_room") return "netshare_look_no_room";
  if (state == "too_large") return "netshare_look_too_large";
  if (state == "offline") return "netshare_offline";
  return "netshare_no_code";
}

inline const char* NetworkShareKindKey(std::string_view kind) {
  if (kind == "device") return "netshare_kind_device";
  if (kind == "service") return "netshare_kind_service";
  if (kind == "subnet") return "netshare_kind_subnet";
  return nullptr;
}

// An act's button, and what the question says of it.
struct NetworkShareAct {
  const char* label = nullptr;
  const char* line = nullptr;
  // it takes something away
  bool danger = false;
};
inline NetworkShareAct NetworkShareActOf(std::string_view act) {
  if (act == "turn_on") return {"netshare_turn_on", nullptr, false};
  if (act == "use") return {"netshare_use", "netshare_use_line", false};
  if (act == "end") return {"netshare_end", "netshare_end_line", true};
  if (act == "withdraw") return {"netshare_withdraw", "netshare_withdraw_line", true};
  if (act == "remove") return {"remove", "netshare_remove_line", false};
  return {};
}

// What our servers learn by an act, null where that is nothing new.
inline const char* NetworkShareServersLearnKey(std::string_view learn) {
  if (learn == "turn_on") return "netshare_servers_turn_on";
  if (learn == "use") return "netshare_servers_use";
  return nullptr;
}

inline const char* NetworkShareLifetimeKey(std::string_view lifetime) {
  if (lifetime == "hour") return "filelink_hour";
  if (lifetime == "day") return "filelink_day";
  if (lifetime == "week") return "filelink_week";
  if (lifetime == "month") return "filelink_month";
  return nullptr;
}

// What came of an act. One that isn't known says that nobody knows.
inline const char* NetworkShareNoticeKey(std::string_view outcome) {
  if (outcome.empty()) return nullptr;
  if (outcome == "invited") return "netshare_notice_invited";
  if (outcome == "accepted") return "netshare_notice_accepted";
  if (outcome == "on") return "netshare_notice_on";
  if (outcome == "using") return "netshare_notice_using";
  if (outcome == "ended") return "netshare_notice_ended";
  if (outcome == "withdrawn") return "netshare_notice_withdrawn";
  if (outcome == "removed") return "netshare_notice_removed";
  if (outcome == "changed") return "netshare_notice_changed";
  if (outcome == "not_confirmed") return "netshare_notice_not_confirmed";
  if (outcome == "not_allowed") return "netshare_blocked_not_admin";
  if (outcome == "plan") return "netshare_blocked_plan";
  if (outcome == "standing") return "netshare_reason_own_standing";
  if (outcome == "storage_offline") return "unsent_error_holder_offline";
  if (outcome == "no_room") return "netshare_look_no_room";
  if (outcome == "too_large") return "netshare_look_too_large";
  if (outcome == "no_code") return "netshare_no_code";
  if (outcome == "offline") return "netshare_offline";
  return "netshare_notice_unsure";
}

}  // namespace urnw::sidecar
