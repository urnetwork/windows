// A picture that the sdk hands over as bytes, for a page to draw.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>

#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>

namespace urnw::sidecar {

// The picture in the text `data` (base64). Null where Windows can't read it.
winrt::fire_and_forget PictureOf(std::string data,
                                 std::function<void(winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage)> then);

}  // namespace urnw::sidecar
