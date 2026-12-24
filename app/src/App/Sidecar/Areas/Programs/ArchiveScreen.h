// T15 and T16: a program leaves this network, as a file or over a link. The whole
// program, or a smaller one that a model makes for a goal and the person reviews; all of
// what leaves with it; and then the file in its place, or the link.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

// T15 to a file and T16 over a link. The route's argument is the program's id.
void AddArchives(Areas& areas);

}  // namespace urnw::sidecar::bot
