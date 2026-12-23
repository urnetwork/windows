// A program (T14): what it does now, its agents, its runs, what a run of it uses, and
// where it came from. The form of a new run, and every change that is reviewed first,
// open as sheets over it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>

#include "Sidecar/Areas/Bot/RunLink.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

void AddProgram(Areas& areas, std::shared_ptr<RunLink> link);

}  // namespace urnw::sidecar::bot
