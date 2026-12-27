// "Deletions to check" (DESIGN-UI D-UI-102): logins and mail that a removed device had
// deleted. Nobody can tell whether the person wanted that, so nothing of it is gone, and
// they are asked once for each of those devices. Its page has the answers; Other devices and
// Burner, which has the mail and the logins, lead there.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <optional>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::settings {

using RemovedDeletions = urnet::SidecarRemovedDeletionsViewController;
using RemovedDeletionsSnapshot = urnet::SidecarRemovedDeletionsSnapshot;

// The page's route.
inline constexpr const char* kRemovedDeletions = "removed_deletions";

RemovedDeletions OpenRemovedDeletions(const urnet::Sidecar& sidecar, const urnet::Api& api);
// The row that leads to the page, only while something waits for the person's answer.
std::optional<kit::Row> RemovedDeletionsRow(const std::optional<RemovedDeletionsSnapshot>& now,
                                            std::function<void()> open);
// The same on Other devices, which also says where it couldn't be read.
void AddRemovedDeletionsRow(std::vector<kit::Item>& items, const std::optional<RemovedDeletionsSnapshot>& now,
                            std::function<void()> open, std::function<void()> retry);

// ---- to look at with no account ----
RemovedDeletionsSnapshot SampleRemovedDeletions();

}  // namespace urnw::sidecar::settings
