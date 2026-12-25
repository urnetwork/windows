// What a Go app is built from, what its build does or found, and the file that was built
// last (T73). An error opens its line in the editor (T44), and Back leads to the next one.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

// "T73", with the Go app's key, its folder, or a file in it.
void AddGoAppBuild(Areas& areas);

}  // namespace urnw::sidecar::bot
