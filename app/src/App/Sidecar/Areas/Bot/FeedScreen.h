// The agents' feed (T5) with the message to them in its foot (T6): what waits for the
// person's approval, the agents, and what they did and said, the newest first. Where
// there is room it stands beside the run.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>

#include "Sidecar/Areas/Bot/RunLink.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

void AddFeed(Areas& areas, std::shared_ptr<RunLink> link, std::shared_ptr<FeedLink> feed);

// A preview of another of the Bot's screens, which has the feed beside it where the
// window is wide. `run` is in the place of the run itself, and `detail` stands over it.
void AddBotPreview(Areas& areas, const char* name, Areas::Factory run, Areas::Factory detail = {});

}  // namespace urnw::sidecar::bot
