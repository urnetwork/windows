// What a person reads where a limit of the network refuses something, by the sdk's text for
// it (SidecarLimitText): which limit and how much of it is used, then what helps.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar {

// Both sentences, "" for no limit. This app sells every plan and credit itself, so what a
// purchase lifts says so.
kit::hstring LimitText(const std::optional<urnet::SidecarLimitText>& limit);

}  // namespace urnw::sidecar
