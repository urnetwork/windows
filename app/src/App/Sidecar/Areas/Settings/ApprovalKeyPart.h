// Settings, Privacy: this computer's approval key, which Windows Hello keeps and the
// daemon in the app asks for, and the person's keys on their other devices (DESIGN.md
// §16.6). The names are the Linux app's (sidecar/settings/ApprovalKey.hpp).
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::settings {

// What its rows ask the page for.
struct ApprovalKeyActs {
  std::function<void()> refresh;
  std::function<void()> dismissOutcome;
  // both ask the person first
  std::function<void()> add;
  // The same for a person who was asked for a recovery code first and goes on without one.
  std::function<void()> addWithoutCode;
  // the page where a recovery code is made
  std::function<void()> makeCode;
  // `key` is empty for this computer's
  std::function<void(const std::string& key, const kit::hstring& device)> remove;
};

// Adds the part, or nothing until the keys were read.
void AddApprovalKey(std::vector<kit::Item>& items, const urnet::SidecarPresenceKeySnapshot* snapshot,
                    const ApprovalKeyActs& acts);

kit::Question AskToAddApprovalKey(std::function<void()> add);
kit::Question AskToRemoveApprovalKey(const kit::hstring& device, std::function<void()> remove);

// Why the key did not sign, or can't be made: a SidecarPresenceKey* value. One of a later
// daemon is said as a failure.
kit::hstring ApprovalKeyWords(const std::string& reason);

}  // namespace urnw::sidecar::settings
