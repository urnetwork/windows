// Identicon rasterization for WinUI: the canonical SDK png (the
// PostQuantumIdentityViewController's, rendered off the UI thread at 2x the
// display size) decoded into a BitmapImage, cached per (key hash, display
// size), plus a rounded badge element for the provider-locations row. The
// WinUI counterpart of the linux IdenticonCache / apple IdenticonView.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <map>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>

#include "PostQuantumIdentity.h"

namespace urnw {

// Identicon raster cache, keyed by (key hash, display size) -- the raster
// derives from the key, which the hash captures. Decodes the controller's
// canonical SDK png at 2x the display size; never renders.
class IdenticonCache {
 public:
  // The BitmapImage for the controller's `png` of a key at a display size,
  // cached per (hash, size); null while `png` is empty (not rendered yet), and
  // then not cached. The BitmapImage is created immediately and filled
  // asynchronously (SetSourceAsync), so a caller assigns it to an
  // ImageBrush/Image now and it appears when decoding completes -- Render()
  // stays synchronous.
  winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage Get(
      const std::vector<uint8_t>& png, const std::string& hash, int displaySize);
  void Clear() { cache_.clear(); }

 private:
  std::map<std::string, winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage> cache_;
};

// A rounded (radius = size / 6, the standard identicon rounding everywhere)
// kBadgeIdenticonSize element rendering the identity's identicon
// (badgeIdenticonPng), for the trailing badge next to a provider client id;
// empty until the controller has rendered it. Returns a FrameworkElement, not
// the base UIElement, because the callers place it with Grid::SetColumn, whose
// overload takes a FrameworkElement.
winrt::Microsoft::UI::Xaml::FrameworkElement MakeIdenticonBadge(
    IdenticonCache& cache, const ProviderIdentityRow& identity);

}  // namespace urnw
