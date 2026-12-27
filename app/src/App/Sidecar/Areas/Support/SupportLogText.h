// This computer's logs in the sheet that shows them before they go (DESIGN-UI.md S2): the
// whole text, in parts of 16 KB, of which only those in view have an element.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::support {

// Reads one part of the text by its number. `then` runs on the UI thread, or never once the
// page is gone.
using LogPartReader = std::function<void(int64_t index, std::function<void(const std::string& text)> then)>;

kit::FrameworkElement MakeLogText(int64_t partCount, LogPartReader read);

}  // namespace urnw::sidecar::support
