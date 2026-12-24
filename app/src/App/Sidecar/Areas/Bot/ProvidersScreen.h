// The companies that serve the network's models (DESIGN-UI.md T60): which are in use,
// paused or stopped, and for each its calls that went past a budget and what is decided
// of it.
//
// The route "T60": "" for the list, or a company's key.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

void AddProviders(Areas& areas);

}  // namespace urnw::sidecar::bot
