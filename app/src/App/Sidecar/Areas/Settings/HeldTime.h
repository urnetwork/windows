// When the person last had a device: a day and a time of day, in their own zone.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::settings {

// The question on a card with the system's own pickers. `heldAtMillis` is shown, 0
// for no day chosen yet; `changed` gets what the person picks, never later than now.
kit::Item HeldTimeItem(std::string key, const kit::hstring& question, int64_t heldAtMillis,
                       std::function<void(int64_t heldAtMillis)> changed);

}  // namespace urnw::sidecar::settings
