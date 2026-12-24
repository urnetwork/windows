// The whole log of a Go app on one device, the newest line last, with a search. It follows
// that line while the person is at it, and stays where they read otherwise.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

// With ArgumentOf({the Go app's key, the device's id, its name}).
inline constexpr char kGoAppLogRoute[] = "go_app_log";
void AddGoAppLog(Areas& areas);

}  // namespace urnw::sidecar::bot
