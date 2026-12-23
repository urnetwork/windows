// The person's own instructions, which every run of theirs starts with (T34): their
// words, with Save once they changed them, and beside a draft the newer text that a save
// would replace.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

void AddInstructions(Areas& areas);

}  // namespace urnw::sidecar::bot
