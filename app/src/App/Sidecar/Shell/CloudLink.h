// The way back from AWS's console: the link that the system opens the app with.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>

namespace urnw::sidecar {

class SidecarHost;

// Gives the link to the one sign-in that waits for it. False where none does: the link is
// then as any other. It is a secret of a few minutes, so nothing here keeps or logs it.
bool TakeCloudLink(const SidecarHost& host, const std::string& link);

}  // namespace urnw::sidecar
