// Why the person can't leave their Team, or didn't (owner decision 1431), by the id of the
// sdk's leave controller, as a key of the words.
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

}  // namespace urnw::sidecar::account
