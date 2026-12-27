// A file, opened from a run or from Sessions (DESIGN-UI.md T43 to T46): the few files it
// may be, its text to edit, and what to do where someone changed it meanwhile.
//
// The route "T44": the ids of the agent, whose folder a path is in, and of the path, the id
// of a draft of the person's where one is named, and the line to open it at, from 1. A fifth,
// "find", says that the second is words to look for and no path.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

void AddFiles(Areas& areas);

}  // namespace urnw::sidecar::bot
