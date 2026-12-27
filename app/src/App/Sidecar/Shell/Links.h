// A page of the web, in the person's browser.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>

#include "Sidecar/Core/Posting.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar {

// Nothing but https opens: some of these addresses are a service's.
void OpenLink(const std::string& url);
// An address on the person's own network, which the sdk made of one that it lists: a device
// answers http there too.
void OpenOnNetwork(const std::string& url);
// An address that somebody wrote to be opened by others: http too.
void OpenWritten(const std::string& url);
// What the sdk opens a sign-in's page with (Sidecar.SetPageOpener): a service, the person's
// own cloud or a plan. It is asked on a thread of the sdk's, and opens on `ui`.
urnet::SidecarPageOpener PageOpener(Post ui);

}  // namespace urnw::sidecar
