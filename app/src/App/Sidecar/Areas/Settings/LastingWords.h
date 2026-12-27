// What a lasting approval says of its yes and of taking it back, on Lasting approvals and on
// Assistants, which lists and removes as that page does.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::settings {

// Why it can't be taken back here, "" where it can.
kit::hstring LastingBlocked(const urnet::SidecarStandingApproval& approval);
// What came of the last Take back. One that isn't known never reads as done.
kit::hstring LastingOutcome(const std::string& id, const urnet::SidecarStandingApproval* approval);
// Where the person said yes; "" where that device's name isn't known.
kit::hstring LastingApproved(const urnet::SidecarStandingApproval& approval);

}  // namespace urnw::sidecar::settings
