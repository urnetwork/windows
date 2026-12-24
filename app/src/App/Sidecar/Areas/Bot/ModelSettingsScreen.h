// The settings of the models (DESIGN-UI.md T49), with where they may run (T62) and which
// of them are allowed beside it or over it. How their calls leave is T24.
//
// The route "T49".
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>

#include "Sidecar/Areas/Bot/RunLink.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

void AddModelSettings(Areas& areas, std::shared_ptr<RunLink> link);

}  // namespace urnw::sidecar::bot
