// "in 3 days", "tomorrow": a day to come as Windows itself writes it in the app's language,
// by the ICU that ships in Windows (Common/DeviceClockFormat.h). A Windows without it says
// the day's date.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>

#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar {

// `days` from today, 0 for today itself. It stands in the middle of a sentence.
kit::hstring RelativeDayText(int64_t days);

}  // namespace urnw::sidecar
