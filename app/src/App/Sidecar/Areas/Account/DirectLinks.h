// "Direct connections", one switch for the whole network under Bridge's devices (DESIGN-UI.md BR1).
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::account {

// Nothing until the switch was read: it takes no room on the page before that. `setOn` hears what a press asks for.
void AddDirectLinks(std::vector<kit::Item>& items, const urnet::SidecarDirectLinksSnapshot* links,
                    std::function<void(bool on)> setOn);

}  // namespace urnw::sidecar::account
