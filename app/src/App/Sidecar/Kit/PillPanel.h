// A row's title with its pill after it, or under it where the two don't fit on one line:
// neither is cut for the other. Mirrored by XAML where the language is written right to left.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <limits>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

namespace urnw::sidecar::kit {

// Its first child is the title and its second, where there is one, the pill.
struct PillPanel : winrt::Microsoft::UI::Xaml::Controls::PanelT<PillPanel> {
  explicit PillPanel(double gap) : gap_(static_cast<float>(gap)) {}

  winrt::Windows::Foundation::Size MeasureOverride(const winrt::Windows::Foundation::Size& available) {
    constexpr float kAny = std::numeric_limits<float>::infinity();
    const auto children = Children();
    if (children.Size() == 0) return {0, 0};
    const auto title = children.GetAt(0);
    if (children.Size() == 1) {
      title.Measure(available);
      return title.DesiredSize();
    }
    const auto pill = children.GetAt(1);
    pill.Measure({kAny, kAny});
    const auto mark = pill.DesiredSize();
    title.Measure({kAny, kAny});
    // a row that is only its pill has none before it
    gapNow_ = title.DesiredSize().Width <= 0 ? 0 : gap_;
    beside_ = title.DesiredSize().Width + gapNow_ + mark.Width <= available.Width;
    if (!beside_) title.Measure({available.Width, kAny});
    const auto name = title.DesiredSize();
    if (beside_) return {name.Width + gapNow_ + mark.Width, std::max(name.Height, mark.Height)};
    return {std::min(std::max(name.Width, mark.Width), available.Width), name.Height + kUnder + mark.Height};
  }

  winrt::Windows::Foundation::Size ArrangeOverride(const winrt::Windows::Foundation::Size& given) {
    const auto children = Children();
    if (children.Size() == 0) return given;
    const auto title = children.GetAt(0);
    if (children.Size() == 1) {
      title.Arrange({0, 0, given.Width, given.Height});
      return given;
    }
    const auto pill = children.GetAt(1);
    const auto name = title.DesiredSize();
    const auto mark = pill.DesiredSize();
    if (beside_) {
      title.Arrange({0, (given.Height - name.Height) / 2, name.Width, name.Height});
      pill.Arrange({name.Width + gapNow_, (given.Height - mark.Height) / 2, mark.Width, mark.Height});
    } else {
      title.Arrange({0, 0, given.Width, name.Height});
      pill.Arrange({0, name.Height + kUnder, std::min(mark.Width, given.Width), mark.Height});
    }
    return given;
  }

 private:
  static constexpr float kUnder = 4;
  const float gap_;
  float gapNow_ = 0;
  bool beside_ = true;
};

}  // namespace urnw::sidecar::kit
