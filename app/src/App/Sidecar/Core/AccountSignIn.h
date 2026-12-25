// The pages that change the account, or let this device into its network: a Team's, Connected
// apps, the set-up and the ways back. The app keeps no sign-in to the account on this
// computer, where other programs of the same user could read it, so each of them asks for one
// first, once until the app ends. Everything else works by this device's own client.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

constexpr bool AsksAccountSignIn(std::string_view screen) {
  for (const std::string_view id :
       {"TM1", "TM2", "TM3", "TM4", "TM5", "TM7", "TM8", "TM9", "team_networks", "team_people", "team_join",
        "team_ask", "team_oauth_clients", "team_audit", "team_webhooks", "device_approval", "A4", "A5", "set_up",
        "storage_restore", "take_back"}) {
    if (id == screen) return true;
  }
  return false;
}

}  // namespace urnw::sidecar
