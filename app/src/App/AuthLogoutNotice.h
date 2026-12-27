// The words for a sign-in that ended, by the ids of the shared host
// (Sidecar/Host/SidecarHost.h): what the sign-in page says of a sign-out that the person
// didn't ask for here, and what the window says while this computer stays signed in and
// the account asks for its sign-in. Which of them holds, and when it is over, is the
// sdk's to say.
//
// Pure: tools/sessions-tests.cpp verifies it on any host, with the sdk's own ids.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::authlogout {

// The store key of a urnet::SidecarSignOutNotice* value, "" for nothing to say.
constexpr const char* SignOutNoticeKey(std::string_view id) {
  if (id == "signed_out_remotely") return "sessions_signed_out_remotely";
  if (id == "network_deleted") return "deleted_network_either";
  if (id == "erase_failed") return "deleted_network_failed";
  if (id == "erase_waits") return "deleted_network_waits";
  // with the Team's name
  if (id == "left_team") return "team_left";
  return "";
}

// The two sentences of a urnet::SidecarAccountNotice* value, in reading order. The window
// joins them with a space.
constexpr const char* AccountSignInLeadKey(std::string_view id) {
  return id == "signed_out_remotely" ? "sessions_signed_out_remotely" : "";
}
constexpr const char* AccountSignInLineKey(std::string_view id) {
  return id.empty() ? "" : "sessions_sign_in_required";
}

}  // namespace urnw::authlogout
