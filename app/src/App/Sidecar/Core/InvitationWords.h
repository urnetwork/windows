// Why an invitation to a Team can't be used (TM2), as keys of the words: when it was read,
// and when the person joined with it.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// A SidecarTeamErrorInvite* id. Null for any other.
inline const char* InvitationErrorKey(std::string_view error) {
  if (error == "invite_invalid") return "team_invitation_invalid";
  if (error == "invite_expired") return "team_invitation_expired";
  if (error == "invite_other_email") return "team_invitation_other_email";
  if (error == "invite_inviter_sign_in") return "team_invitation_inviter_sign_in";
  if (error == "invite_already_member") return "team_invitation_already_member";
  if (error == "invite_keys_used") return "team_invitation_keys_used";
  // this device is in that Team, so there is nothing to join
  if (error == "invite_here") return "team_join_here";
  return nullptr;
}

// Why it was not read, which another try may answer.
inline const char* InvitationUnreadKey(std::string_view error) {
  return error == "rate_limited" ? "team_invitation_limited" : "team_invitation_failed";
}

}  // namespace urnw::sidecar
