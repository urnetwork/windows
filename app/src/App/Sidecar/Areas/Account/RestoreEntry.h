// The ways to "Restore from an export": its row on the first set-up page, and what stands in
// place of the set-up and of the page of a device that waits once a restore has begun.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <vector>

#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Screen.h"

namespace urnw::sidecar::account {

struct RestoreEntry {
  bool offered = false;
  // it has begun and isn't over
  bool begun = false;
  // the person has to pick the export again, or to enter the words
  bool needsPerson = false;
  // all that is left is a new recovery code, which its own page makes
  bool newCode = false;

  bool operator==(const RestoreEntry&) const = default;
};

RestoreEntry RestoreEntryOf(const urnet::SidecarStorageRestoreSnapshot* now);

// The row that opens the page, for a card. One that `offers` it says whom it is for.
kit::Item RestoreItem(const ScreenContext& context, bool offers);

// In place of the page for a restore that has begun.
void AddRestoreBegun(std::vector<kit::Item>& items, std::vector<kit::Action>& foot, const RestoreEntry& entry,
                     const ScreenContext& context);

}  // namespace urnw::sidecar::account
