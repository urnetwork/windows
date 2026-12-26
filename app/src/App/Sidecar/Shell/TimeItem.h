// A moment the person picks: a day and a time of day, in their own zone, with the
// system's own pickers. When they last had a device; when a run is due.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar {

// Which moments there are to pick.
enum class TimeRange { Past, Future };

// The question on a card with the pickers. `atMillis` is shown, 0 for no day chosen
// yet; `changed` gets what the person picks, which for the past is never later than now.
// `firstMillis`: on its day the clock begins there and not at the day's start, 0 for none.
// The person may still pick an earlier time.
kit::Item TimeItem(std::string key, const kit::hstring& question, int64_t atMillis, TimeRange range,
                   std::function<void(int64_t atMillis)> changed, int64_t firstMillis = 0);

}  // namespace urnw::sidecar
