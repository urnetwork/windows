// The Bot's sessions (T9): every one the person's devices hold, the newest first, with
// a search over what was said in them; going on with one here (T10), and watching one
// that another device runs.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>

#include "Sidecar/Areas/Bot/RunLink.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

Areas::Factory MakesSessions(std::shared_ptr<RunLink> link);
void AddSessionSamples(Areas& areas);

}  // namespace urnw::sidecar::bot
