// A panel that lays its children in lines, a new line where the next does not fit.
// WinUI has none: its wrap grids give every child the same cell. Mirrored by XAML
// where the language is written right to left.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

namespace urnw::sidecar::kit {

struct FlowPanel : winrt::Microsoft::UI::Xaml::Controls::PanelT<FlowPanel> {
  FlowPanel(double columnGap, double rowGap) : columnGap_(columnGap), rowGap_(rowGap) {}

  winrt::Windows::Foundation::Size MeasureOverride(const winrt::Windows::Foundation::Size& available) {
    for (const auto& child : Children()) child.Measure({available.Width, available.Height});
    return Flow(available.Width, false);
  }

  winrt::Windows::Foundation::Size ArrangeOverride(const winrt::Windows::Foundation::Size& given) {
    Flow(given.Width, true);
    return given;
  }

 private:
  // Goes over the children line by line, and says how much they take.
  winrt::Windows::Foundation::Size Flow(float width, bool arrange) {
    double x = 0;
    double y = 0;
    double lineHeight = 0;
    double widest = 0;
    for (const auto& child : Children()) {
      const auto size = child.DesiredSize();
      if (size.Width <= 0) continue;
      if (0 < x && width < x + size.Width) {
        x = 0;
        y += lineHeight + rowGap_;
        lineHeight = 0;
      }
      if (arrange) child.Arrange({static_cast<float>(x), static_cast<float>(y), size.Width, size.Height});
      widest = std::max(widest, x + size.Width);
      lineHeight = std::max(lineHeight, static_cast<double>(size.Height));
      x += size.Width + columnGap_;
    }
    return {static_cast<float>(widest), static_cast<float>(y + lineHeight)};
  }

  const double columnGap_;
  const double rowGap_;
};

}  // namespace urnw::sidecar::kit
