// The pages that change the account, or let this device into its network: a Team's, Connected
// apps, the set-up and the ways back. The app keeps no sign-in to the account on this
// computer, where other programs of the same user could read it, so each of them asks for one
// first, once until the app ends. Everything else works by this device's own client.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string_view>

namespace urnw::sidecar {

constexpr bool AsksAccountSignIn(std::string_view screen) {
  for (const std::string_view id :
       {"TM1", "TM2", "TM3", "TM4", "TM5", "TM7", "TM8", "TM9", "team_networks", "team_people",
        "team_invites", "team_join", "team_ask", "team_oauth_clients", "team_audit", "team_webhooks",
        "device_approval", "A4", "A5", "set_up", "storage_restore", "take_back"}) {
    if (id == screen) return true;
  }
  return false;
}

// What costs money asks for that sign-in too, where the sdk hands it over at a person's press
// (sidecar_compute_account_sign_in.go): a device's token buys nothing there. Why, by the state of
// the purchase; without one that waits for it, pay as you go is what was pressed.
inline const char* MoneySignInKey(std::string_view purchaseState) {
  return purchaseState == "account_sign_in" ? "compute_buy_sign_in" : "compute_paygo_sign_in";
}

// How it went, as the sdk's SidecarComputeOutcome*: kept, or closed by the person. Where it
// couldn't be shown nothing was decided, and the button still asks.
inline const char* MoneySignInOutcome(std::optional<bool> kept) {
  if (!kept) return "failed";
  return *kept ? "done" : "cancelled";
}

}  // namespace urnw::sidecar
