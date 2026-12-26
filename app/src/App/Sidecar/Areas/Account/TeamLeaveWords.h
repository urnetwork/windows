// Why the person can't leave their Team, or didn't (owner decision 1431), why a removal waits,
// and what a Team still needs of somebody who deletes their account (1446), by the sdk's ids,
// as keys of the words.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar::account {

// Null for none. Each says whether the person is still in the Team, so one that this app
// doesn't know says that they are: the sdk has an id of its own for an answer that was lost.
inline const char* LeaveErrorKey(std::string_view error) {
  if (error.empty()) return nullptr;
  if (error == "last_owner") return "team_leave_error_last_owner";
  if (error == "admins_unsigned") return "team_leave_error_admins_unsigned";
  if (error == "too_few_admins") return "team_leave_error_too_few_admins";
  if (error == "changed") return "team_leave_error_changed";
  if (error == "offline") return "team_leave_error_offline";
  if (error == "unknown" || error == "ambiguous") return "team_leave_error_unknown";
  if (error == "sign_in_again") return "api_error_sign_in_again";
  return "team_leave_error_failed";
}

// Why nobody was removed, for a removal that waits: null for any other failure, which has the
// server's own words.
inline const char* RemovalWaitsKey(std::string_view error) {
  if (error == "admins_unsigned") return "team_remove_waits_unsigned";
  if (error == "too_few_admins") return "team_remove_waits_too_few";
  if (error == "log_unread") return "team_remove_waits_log";
  return nullptr;
}

// What the person does in a Team before they delete their account, with the Team's name in it.
// A reason that this app doesn't know says to look there first.
inline const char* DeletionTeamKey(std::string_view reason) {
  if (reason == "admins_unsigned") return "delete_account_team_unsigned";
  if (reason == "too_few_admins") return "delete_account_team_too_few";
  return "delete_account_team_unread";
}

}  // namespace urnw::sidecar::account
