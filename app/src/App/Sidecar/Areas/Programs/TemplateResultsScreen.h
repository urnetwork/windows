// An installed template's checks with their findings (T52), and what its evaluation
// measured (T53).
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

// Each route's argument is the program's id.
void AddTemplateResults(Areas& areas);

}  // namespace urnw::sidecar::bot
