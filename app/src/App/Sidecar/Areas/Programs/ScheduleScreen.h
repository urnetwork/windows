// T18: a program's schedule. The form: when it runs and on which device, what a run may
// use, reach and finish, and what it may cost. Then, beside it or over it, all of what
// the approval will allow, whole, with the one button that asks for it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

// The route's argument is the program's id.
void AddSchedule(Areas& areas);

}  // namespace urnw::sidecar::bot
