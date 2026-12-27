// What a redaction doesn't reach, in the same words on the Privacy page and in a session: the
// places that no program reads, earlier exports, and each place that a value went to as it was.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::settings {

// Each place it went as it was, with the advice to replace it.
void AddCopies(std::vector<kit::hstring>& lines, const std::vector<urnet::SidecarPrivacyCaveat>& copies);

// After an answer that redacted something; empty before one.
std::vector<kit::hstring> ReachLines(const urnet::SidecarPrivacySnapshot& now);

}  // namespace urnw::sidecar::settings
