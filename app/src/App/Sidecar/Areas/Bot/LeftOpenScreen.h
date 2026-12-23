// What the runs left open (T35), one thing of it, and the review of its Finish (T36),
// Drop (T37) or Restore. What can be done with a thing is what its fields say, and
// nothing is done that was not shown first.
//
// The route's argument names one to open at: a run's own work, by the run, its agent and
// the thing, or a problem of a program, by the program and the thing.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>

#include "Sidecar/Areas/Bot/RunLink.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

void AddLeftOpen(Areas& areas, std::shared_ptr<RunLink> link);

}  // namespace urnw::sidecar::bot
