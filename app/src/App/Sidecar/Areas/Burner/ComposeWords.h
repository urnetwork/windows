// What Burner says of a message on its way (DESIGN.md 18.5): what sending it would
// meet at a domain, what became of it there, and why it was not sent.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::burner {

struct Said {
  kit::hstring text;
  kit::Tone tone = kit::Tone::Neutral;
};

Said SendLineText(const urnet::SidecarMailSendLine& line);
Said OutcomeText(const urnet::SidecarMailSentDomain& domain);
// Why a message was not sent, by the sdk's id.
kit::hstring SendRefusalText(std::string_view errorId);

}  // namespace urnw::sidecar::burner
