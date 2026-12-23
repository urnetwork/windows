// A page of the web, in the person's browser.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>

namespace urnw::sidecar {

// Nothing but https opens: some of these addresses are a service's.
void OpenLink(const std::string& url);

}  // namespace urnw::sidecar
