// One Go app: what it does on each of the person's devices and may do, its addresses, the
// last lines of its log and what it did (T76), with Stop.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

// "T76", with the Go app's key, its folder, or a file in it.
void AddGoApp(Areas& areas);

}  // namespace urnw::sidecar::bot
