// The email address of an agent, a part of its page (T8): the person makes it, copies it and
// deletes it, and is asked before the first and the last. How it stands and what can be done
// is the sdk's.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

using AddressController = urnet::SidecarAgentMailAddressViewController;
using AddressSnapshot = urnet::SidecarAgentMailAddressSnapshot;

struct AgentAddressActs {
  // Runs a call on the part's controller.
  std::function<void(std::function<void(const AddressController&)> run)> act;
  // The page's question.
  std::function<void(kit::Question question)> ask;
  std::function<void(const kit::hstring& address)> copy;
};

// Nothing while it isn't known how it stands or the network has no mail. `ended`: an agent
// that has ended has this part only for the address that is still there.
void AddAgentAddress(std::vector<kit::Item>& items, const AddressSnapshot& now, bool ended,
                     const AgentAddressActs& acts);

// How it stands by a SidecarAgentMailAddress* value, with what can be done then.
AddressSnapshot SampleAgentAddress(const char* stateId);

}  // namespace urnw::sidecar::bot
