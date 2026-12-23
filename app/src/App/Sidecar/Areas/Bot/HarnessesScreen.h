// The Bot's harnesses (T2): this device's, the person's other devices and enclaves,
// what runs on each, and the sheet that creates another (T3).
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

void AddHarnesses(Areas& areas);

}  // namespace urnw::sidecar::bot
