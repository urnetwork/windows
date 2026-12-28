// The question before this computer is signed out of its network: what goes with it and
// what stays, and in a question of its own the network's storage (decisions 1187, 1204
// and 1250). The sdk's controller has the steps; this draws the one that stands.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>

#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::account {

// The person's answers. Each yes is given to the version of the snapshot it was drawn from.
struct SignOutActs {
  std::function<void()> signOut;
  std::function<void()> deleteStorage;
  std::function<void()> leaveStorage;
  // out of the app alone: this device stays in its network
  std::function<void()> leave;
  std::function<void()> tryAgain;
  // The pages that help instead. Each ends the question first; null where there is none.
  std::function<void()> recoveryCode;
  std::function<void()> devices;
  std::function<void()> unsavedWork;
  // Storage, with the export of what a removed computer still keeps
  std::function<void()> storage;
};

// What a SheetSlot shows for a step that has a question. Cancel is the slot's.
SheetParts SignOutSheet(const urnet::SidecarSignOutSnapshot& now, const SignOutActs& acts);

}  // namespace urnw::sidecar::account
