// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Compute/SpendChart.h"

#include <algorithm>
#include <cstdint>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.UI.h>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/ModelWords.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::compute {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;
using kit::hstring;

namespace {

constexpr double kHeight = 80;
// the bar of a day without spending
constexpr double kLeast = 2;
constexpr double kGap = kit::kSegmentGap;
constexpr double kWideGap = kit::kSpaceS;
constexpr size_t kWeek = 7;

// One day: its bar on the ground, under a part as high as the chart that takes the pointer
// and has the words.
controls::Grid MakeDay() {
  controls::Grid day;
  // or the room over a bar takes no pointer
  day.Background(xaml::Media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));
  controls::Border bar;
  bar.VerticalAlignment(xaml::VerticalAlignment::Bottom);
  bar.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  day.Children().Append(bar);
  const controls::TextBlock spoken = kit::MakeText(L"KitDetailTextStyle");
  spoken.TextWrapping(xaml::TextWrapping::NoWrap);
  spoken.Opacity(0);
  spoken.IsHitTestVisible(false);
  day.Children().Append(spoken);
  return day;
}

void DrawDay(const controls::Grid& day, const urnet::SidecarComputeSpendDay& spent, int64_t largest) {
  const bool isSpent = 0 < spent.amount_nano_usd;
  const auto bar = day.Children().GetAt(0).as<controls::Border>();
  bar.Style(kit::StyleOf(isSpent ? L"KitTrackFilledStyle" : L"KitTrackStyle"));
  // square, as a chart's plot is
  bar.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(0));
  const double share = static_cast<double>(std::max<int64_t>(spent.amount_nano_usd, 0)) / static_cast<double>(largest);
  bar.Height(std::max(kLeast, share * kHeight));
  const hstring words = Say("compute_chart_day", InSentence(bot::ModelDayText(spent.day)),
                            InSentence(kit::MoneyText(spent.amount_nano_usd, kit::MoneyForm::Balance)));
  const auto spoken = day.Children().GetAt(1).as<controls::TextBlock>();
  if (spoken.Text() == words) return;
  kit::SetText(spoken, words);
  controls::ToolTipService::SetToolTip(day, winrt::box_value(words));
}

}  // namespace

kit::Item SpendChart(std::string key, std::vector<urnet::SidecarComputeSpendDay> days) {
  const auto make = [] {
    controls::Grid bars;
    bars.Height(kHeight);
    controls::Border card;
    card.Style(kit::StyleOf(L"KitCardStyle"));
    card.Padding(xaml::ThicknessHelper::FromLengths(kit::kSpaceL, kit::kSpaceM, kit::kSpaceL, kit::kSpaceM));
    card.Child(bars);
    return card.as<kit::FrameworkElement>();
  };
  const auto update = [days = std::move(days)](const kit::FrameworkElement& element) {
    const auto bars = element.as<controls::Border>().Child().as<controls::Grid>();
    int64_t largest = 1;
    for (const auto& day : days) largest = std::max(largest, day.amount_nano_usd);
    bars.ColumnSpacing(days.size() <= kWeek ? kWideGap : kGap);
    while (days.size() < bars.Children().Size()) {
      bars.Children().RemoveAtEnd();
      bars.ColumnDefinitions().RemoveAtEnd();
    }
    for (uint32_t i = 0; i < days.size(); ++i) {
      if (i == bars.Children().Size()) {
        const controls::Grid day = MakeDay();
        controls::Grid::SetColumn(day, static_cast<int32_t>(i));
        bars.ColumnDefinitions().Append(controls::ColumnDefinition());
        bars.Children().Append(day);
      }
      DrawDay(bars.Children().GetAt(i).as<controls::Grid>(), days[i], largest);
    }
  };
  return {.key = std::move(key), .part = kit::Custom{.make = make, .update = update}};
}

}  // namespace urnw::sidecar::compute
