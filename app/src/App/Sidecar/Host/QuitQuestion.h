// The one question before the app ends: an enclave that is being made in the person's own cloud
// can't be finished by a later start (owner decision 1260), and a mail that this computer is still
// sending waits for one (1319). All else goes on then, or says that it stopped.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <windows.h>

namespace urnw::sidecar {

// Whether the app may end by the person's Quit or for the update they asked for. Asks where that
// loses an enclave or stops a mail, and waits for the answer: the app's messages go on meanwhile, the session's
// end among them. `window` is the app's, or null. UI thread only.
bool MayQuit(HWND window);

}  // namespace urnw::sidecar
