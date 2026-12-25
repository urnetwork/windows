// The one question before the app ends (owner decision 1260): an enclave that is being made in
// the person's own cloud can't be finished by a later start. All else goes on then, or says that
// it stopped.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <windows.h>

namespace urnw::sidecar {

// Whether the app may end by the person's Quit or for the update they asked for. Asks where that
// loses an enclave, and waits for the answer: the app's messages go on meanwhile, the session's
// end among them. `window` is the app's, or null. UI thread only.
bool MayQuit(HWND window);

}  // namespace urnw::sidecar
