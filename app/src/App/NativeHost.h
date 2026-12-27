// The app's program as the native host of URnetwork's browser extension: on a computer
// with the app and no `ur`, the app's own exe is what a browser can start for it. The
// browser speaks to it over stdin and stdout and ends it, so it opens no window, no log
// and no single instance: it asks the running app, and starts the app when the person
// asks for that in the browser. What is said is the sdk's (sidecar_native_host.go).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>

namespace urnw {

// The first thing in wWinMain. Where a browser started this process, serves it until the
// browser is done and gives the process's exit code; else nothing, and the app starts.
std::optional<int> RunAsNativeHost();

}  // namespace urnw
