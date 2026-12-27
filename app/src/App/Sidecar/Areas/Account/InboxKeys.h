// The keys that a removal may take along for good, each named before the yes: of a person
// or their role in a Team, of a device, and of this device's own sign-out.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::account {

using InboxKeysLosses = std::optional<urnet::SidecarInboxKeysLossList>;

// A project by its name, where this device knows it.
kit::hstring InboxKeysName(const std::string& kind, const std::string& name);
kit::hstring InboxKeysText(const std::string& kind, const std::string& keys);

// Under `title` a row for each; nothing at all for none.
void AddInboxKeysLosses(std::vector<kit::Item>& items, const InboxKeysLosses& losses, const kit::hstring& title);

// The yes of its own that losing them takes. Nobody gives it for the person.
kit::Item LoseKeysItem(const kit::hstring& yes, bool on, bool enabled, std::function<void(bool on)> set);

}  // namespace urnw::sidecar::account
