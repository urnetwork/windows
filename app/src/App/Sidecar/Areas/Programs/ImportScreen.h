// T17: a program from a file, before it is added: what the file says of itself, and for
// each of its agents the model it needs, what it may use here and what it may spend. It
// comes without trust, without a schedule and without its history.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

// The route's argument is the file's path.
void AddImport(Areas& areas);

// The person picks a program's file, and T17 opens on it.
void PickImport(const ScreenContext& context);

}  // namespace urnw::sidecar::bot
