// One of the person's agents (T8): what it is and does, and a row for each thing it
// has, which opens a page of its own.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>

#include "Sidecar/Areas/Bot/RunLink.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

// Its route's argument is the agent's name.
void AddAgent(Areas& areas, std::shared_ptr<RunLink> link, std::shared_ptr<FeedLink> feed);

}  // namespace urnw::sidecar::bot
