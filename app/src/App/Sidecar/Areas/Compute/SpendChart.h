// What a network spent on each of the last days, a bar for a day and every service
// together. Pointing at a day anywhere over its bar says it and its amount, and so does a
// screen reader that comes to it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::compute {

kit::Item SpendChart(std::string key, std::vector<urnet::SidecarComputeSpendDay> days);

}  // namespace urnw::sidecar::compute
