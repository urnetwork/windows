// What a change of a Team's access that waits for signatures does, as a key of the words. Null
// for one that this app has no words for: it is listed as that, and nobody signs it here.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

inline const char* TeamChangeTitleKey(std::string_view change) {
  if (change == "roles") return "team_change_roles";
  if (change == "member_admit") return "team_change_member_admit";
  if (change == "member_remove") return "team_remove";
  if (change == "device_admit") return "team_change_device_admit";
  if (change == "enclave_admit") return "team_change_enclave_admit";
  if (change == "device_revoke") return "team_change_device_revoke";
  if (change == "suspend") return "team_change_suspend";
  if (change == "unsuspend") return "team_change_unsuspend";
  if (change == "role_rights") return "team_change_role_rights";
  if (change == "role_follow") return "team_change_role_follow";
  if (change == "recovery_code") return "team_change_recovery_code";
  return nullptr;
}

}  // namespace urnw::sidecar
