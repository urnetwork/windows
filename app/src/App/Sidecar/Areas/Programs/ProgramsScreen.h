// The member's programs (T13): what works or waits first. A row opens the program, the
// bar under it its plan, and Needs you the run that asked. In a longer list they stand by
// what they do now, and in a very long one with a search and filters over rows that come
// a page at a time.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>

#include "Sidecar/Areas/Bot/RunLink.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

void AddProgramList(Areas& areas, std::shared_ptr<RunLink> link);

}  // namespace urnw::sidecar::bot
