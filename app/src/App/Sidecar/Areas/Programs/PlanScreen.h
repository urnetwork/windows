// The plan of a run (T25): its goal, how far it is, what it waits for, and every step.
// The items of a long step (T27) open beside the steps or over them, by state, by name,
// or a run of them at a time.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>

#include "Sidecar/Areas/Bot/RunLink.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

void AddPlan(Areas& areas, std::shared_ptr<RunLink> link);

}  // namespace urnw::sidecar::bot
