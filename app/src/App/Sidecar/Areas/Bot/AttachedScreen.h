// Every task that went to a session of another harness (T19), and one of them whole:
// what was asked, what its harness asks, what it says, and what can still be done with
// it.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

// The route "T19", with a run's key for its page, and the previews.
void AddAttachedRuns(Areas& areas);

}  // namespace urnw::sidecar::bot
