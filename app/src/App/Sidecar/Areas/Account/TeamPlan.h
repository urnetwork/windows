// The Team's plan and its seats, for the page that sells them (TeamPlanScreen.cpp) and for
// the Team's own page, which says how the plan stands.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::account {

using PlanController = urnet::SidecarTeamPlanViewController;
using PlanSnapshot = urnet::SidecarTeamPlanSnapshot;

// Opens the plan's controller as this build and the network are. It needs no sidecar: a
// network has none before its first device.
std::function<PlanController(const urnet::Api&)> OpensPlan(const ScreenContext& context);

}  // namespace urnw::sidecar::account
