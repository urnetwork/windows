// Storage on this device that isn't in use: an earlier sign-out left it, it is from
// before this device started over, or another person's who signed in here before. The last
// group of Storage and of the first set-up page. Nothing here says whose it is: whoever is
// signed in now may be somebody else.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <optional>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::storage {

using KeptController = urnet::SidecarKeptStorageViewController;
using KeptSnapshot = urnet::SidecarKeptStorageSnapshot;
using KeptStorage = urnet::SidecarKeptStorageRow;

// the key of the group's first item
inline constexpr const char* kLeftStorage = "left-title";

// Nothing where nothing is kept. `ask` is a press of Delete.
void AddLeftStorage(std::vector<kit::Item>& items, const std::optional<KeptSnapshot>& kept,
                    const std::function<void(const KeptStorage& storage)>& ask);

// What goes with it, before it is deleted for good.
kit::Question LeftStorageQuestion(const KeptStorage& storage, std::function<void()> deletes);

// Three of them: the old device's, an earlier sign-in's and another person's.
KeptSnapshot SampleLeftStorage();

}  // namespace urnw::sidecar::storage
