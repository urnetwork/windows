// One of the person's imports (T57): where it stands, what it spent, what it did, and what
// can be done with it; and its update, whole, before it is made (T58).
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>

#include "Sidecar/Areas/Bot/RunLink.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

// The route's argument is the import's name.
void AddSkillImport(Areas& areas, std::shared_ptr<RunLink> link);

}  // namespace urnw::sidecar::bot
