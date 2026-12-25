// Storage on this device that isn't in use: an earlier sign-out left it, it is from
// before this device started over, the person went back to an older one from it, or it is
// another person's who signed in here before. The first three can be used again. The last
// group of Storage and of the first set-up page. Nothing here says whose it is: whoever is
// signed in now may be somebody else.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::storage {

using KeptController = urnet::SidecarKeptStorageViewController;
using KeptSnapshot = urnet::SidecarKeptStorageSnapshot;
using KeptStorage = urnet::SidecarKeptStorageRow;

// the key of the group's first item
inline constexpr const char* kLeftStorage = "left-title";

struct LeftStorageActs {
  // a press of Delete
  std::function<void(const KeptStorage& storage)> ask;
  // a press of "Use this storage": the way back to the device that it is of, by its id
  std::function<void(const std::string& oldSidecarId)> use;
};

// Nothing where nothing is kept.
void AddLeftStorage(std::vector<kit::Item>& items, const std::optional<KeptSnapshot>& kept,
                    const LeftStorageActs& acts);

// What goes with it, before it is deleted for good.
kit::Question LeftStorageQuestion(const KeptStorage& storage, std::function<void()> deletes);

// Four of them: the old device's, the one it went back from, an earlier sign-in's and
// another person's.
KeptSnapshot SampleLeftStorage();

}  // namespace urnw::sidecar::storage
