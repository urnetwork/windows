// The Bot's programs, their plans, templates and skills (DESIGN-UI.md T13 to T18, T25,
// T27, T31, T50 to T59 and T69).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>

#include "Sidecar/Areas/Bot/RunLink.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

void AddPrograms(Areas& areas, std::shared_ptr<RunLink> link);

}  // namespace urnw::sidecar::bot
