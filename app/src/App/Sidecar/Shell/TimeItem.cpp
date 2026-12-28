// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/TimeItem.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.System.UserProfile.h>

namespace urnw::sidecar {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace globalization = winrt::Windows::Globalization;
using winrt::Windows::Foundation::DateTime;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::Foundation::IReference;
using winrt::Windows::Foundation::TimeSpan;

namespace {

int64_t MillisOf(const DateTime& at) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(winrt::clock::to_sys(at).time_since_epoch()).count();
}
DateTime TimeOf(int64_t millis) {
  return winrt::clock::from_sys(std::chrono::sys_time<std::chrono::milliseconds>(std::chrono::milliseconds(millis)));
}

// It counts the days and hours of the person's zone, whatever its clock changes.
globalization::Calendar LocalCalendar() {
  return globalization::Calendar(winrt::Windows::System::UserProfile::GlobalizationPreferences::Languages(),
                                 globalization::CalendarIdentifiers::Gregorian(),
                                 globalization::ClockIdentifiers::TwentyFourHour());
}

TimeSpan TimeOfDay(int64_t millis) {
  const globalization::Calendar calendar = LocalCalendar();
  calendar.SetDateTime(TimeOf(millis));
  return std::chrono::hours(calendar.Hour()) + std::chrono::minutes(calendar.Minute());
}

int64_t MomentOf(const DateTime& day, const TimeSpan& time) {
  const globalization::Calendar calendar = LocalCalendar();
  calendar.SetDateTime(day);
  const auto minutes = std::chrono::duration_cast<std::chrono::minutes>(time).count();
  calendar.Hour(static_cast<int32_t>(minutes / 60));
  calendar.Minute(static_cast<int32_t>(minutes % 60));
  calendar.Second(0);
  calendar.Nanosecond(0);
  return MillisOf(calendar.GetDateTime());
}

// What the clock shows for a day alone: its start, or the first full minute from
// `firstMillis` on where that is on the same day.
TimeSpan StartOf(const DateTime& day, int64_t firstMillis) {
  constexpr TimeSpan kLast = std::chrono::hours(23) + std::chrono::minutes(59);
  if (firstMillis <= MomentOf(day, TimeSpan::zero()) || MomentOf(day, kLast) < firstMillis) return TimeSpan::zero();
  const TimeSpan first = TimeOfDay(firstMillis);
  return MomentOf(day, first) < firstMillis ? std::min(first + TimeSpan(std::chrono::minutes(1)), kLast) : first;
}

// The two pickers, and the question over them.
controls::TextBlock QuestionOf(const controls::StackPanel& panel) {
  return panel.Children().GetAt(0).as<controls::TextBlock>();
}
controls::CalendarDatePicker DayOf(const controls::StackPanel& panel) {
  return panel.Children().GetAt(1).as<controls::CalendarDatePicker>();
}
controls::TimePicker ClockOf(const controls::StackPanel& panel) {
  return panel.Children().GetAt(2).as<controls::TimePicker>();
}

controls::StackPanel PanelOf(const kit::FrameworkElement& element) {
  return element.as<controls::Border>().Child().as<controls::StackPanel>();
}

kit::FrameworkElement MakeTime(TimeRange range, const std::function<void(int64_t)>& changed) {
  controls::StackPanel panel;
  panel.Spacing(kit::kSpaceS);
  panel.Children().Append(kit::MakeText(L"KitBodyTextStyle"));
  controls::CalendarDatePicker day;
  day.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  panel.Children().Append(day);
  controls::TimePicker clock;
  clock.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  panel.Children().Append(clock);

  const auto report = [weak = winrt::make_weak(panel), range, changed] {
    const auto panel = weak.get();
    if (!panel) return;
    const auto day = DayOf(panel).Date();
    const auto time = ClockOf(panel).SelectedTime();
    if (!day) return;
    // the day alone means from its start, which is then what the clock shows
    if (!time) {
      ClockOf(panel).SelectedTime(
          IReference<TimeSpan>(StartOf(day.Value(), winrt::unbox_value_or<int64_t>(panel.Tag(), 0))));
      return;
    }
    const int64_t picked = MomentOf(day.Value(), time.Value());
    changed(range == TimeRange::Past ? std::min(picked, MillisOf(winrt::clock::now())) : picked);
  };
  day.DateChanged([report](const auto&, const auto&) { report(); });
  clock.SelectedTimeChanged([report](const auto&, const auto&) { report(); });

  controls::Border card;
  card.Style(kit::StyleOf(L"KitCardStyle"));
  card.Padding(xaml::ThicknessHelper::FromLengths(kit::kSpaceL, kit::kSpaceM, kit::kSpaceL, kit::kSpaceM));
  card.Child(panel);
  return card;
}

void ShowTime(const controls::StackPanel& panel, const kit::hstring& question, int64_t atMillis, TimeRange range) {
  QuestionOf(panel).Text(question);
  const controls::CalendarDatePicker day = DayOf(panel);
  const controls::TimePicker clock = ClockOf(panel);
  xaml::Automation::AutomationProperties::SetName(day, question);
  xaml::Automation::AutomationProperties::SetName(clock, question);
  if (range == TimeRange::Past) {
    day.MaxDate(winrt::clock::now());
  } else {
    day.MinDate(winrt::clock::now());
  }
  if (atMillis == 0) return;
  const DateTime at = TimeOf(atMillis);
  const TimeSpan time = TimeOfDay(atMillis);
  // what already shows is left: setting it again would report it as the person's
  const auto shownTime = clock.SelectedTime();
  const auto shownDay = day.Date();
  if (shownDay && shownTime && MomentOf(shownDay.Value(), shownTime.Value()) == MomentOf(at, time)) return;
  if (!shownTime || shownTime.Value() != time) clock.SelectedTime(IReference<TimeSpan>(time));
  day.Date(IReference<DateTime>(at));
}

}  // namespace

kit::Item TimeItem(std::string key, const kit::hstring& question, int64_t atMillis, TimeRange range,
                   std::function<void(int64_t atMillis)> changed, int64_t firstMillis) {
  return {.key = std::move(key),
          .part = kit::Custom{.make = [range, changed = std::move(changed)] { return MakeTime(range, changed); },
                              .update = [question, atMillis, range, firstMillis](const kit::FrameworkElement& element) {
                                PanelOf(element).Tag(winrt::box_value(firstMillis));
                                ShowTime(PanelOf(element), question, atMillis, range);
                              }}};
}

}  // namespace urnw::sidecar
