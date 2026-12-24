// The picture of a coin's payment, for a camera: near-black on white in every theme, with
// the quiet zone inside its frame. The words under it say the same, so a screen reader
// passes it by.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>

#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::compute {

kit::FrameworkElement MakePayCode();
// Of an element that MakePayCode made. A text too long for a code shows none.
void DrawPayCode(const kit::FrameworkElement& code, const std::string& text);

}  // namespace urnw::sidecar::compute
