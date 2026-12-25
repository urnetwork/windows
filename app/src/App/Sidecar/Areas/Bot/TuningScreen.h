// Settings, Models, Tuning (the core's DESIGN-THIRD-PASS.md, 55.9): finds, for a model the
// person has, the settings that solve more for less. The models by what pays for them, one
// model's page beside the list or over it, and in its place the one that sends a result.
//
// The route "tuning": "" for the list, or the key of a model's row for its page.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

void AddTuning(Areas& areas);

}  // namespace urnw::sidecar::bot
