// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/TimeParts.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <optional>
#include <string_view>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Windows.Foundation.h>

#include "Sidecar/Areas/Programs/ProgramParts.h"
#include "Sidecar/Areas/Programs/ProgramRules.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::Foundation::DateTime;
using winrt::Windows::Foundation::IReference;
using winrt::Windows::Foundation::TimeSpan;

namespace {

// as the sdk names them, in the order shown
constexpr std::array<const char*, 7> kDays{"mon", "tue", "wed", "thu", "fri", "sat", "sun"};

// The day's short name in the app's language, 0 for Monday.
hstring WeekdayWords(size_t index) {
  // 2024 began on a Monday
  SYSTEMTIME day{};
  day.wYear = 2024;
  day.wMonth = 1;
  day.wDay = static_cast<WORD>(1 + index);
  wchar_t text[64] = {};
  const std::wstring language{winrt::to_hstring(PrimaryLanguage())};
  if (!::GetDateFormatEx(language.c_str(), 0, &day, L"ddd", text, 64, nullptr)) return winrt::to_hstring(kDays[index]);
  return hstring{text};
}

bool HasDay(const urnet::SidecarProgramScheduleForm& when, std::string_view day) {
  const auto& days = ValuesOf(when.days);
  return std::find(days.begin(), days.end(), day) != days.end();
}

// Noon of the day here, which is that day in the picker whatever the clock changes.
std::optional<DateTime> NoonOf(const std::string& date) {
  const auto day = DayOf(date);
  if (!day) return {};
  SYSTEMTIME local{};
  local.wYear = static_cast<WORD>(static_cast<int>(day->year()));
  local.wMonth = static_cast<WORD>(static_cast<unsigned>(day->month()));
  local.wDay = static_cast<WORD>(static_cast<unsigned>(day->day()));
  local.wHour = 12;
  SYSTEMTIME utc{};
  FILETIME file{};
  if (!::TzSpecificLocalTimeToSystemTime(nullptr, &local, &utc) || !::SystemTimeToFileTime(&utc, &file)) return {};
  return winrt::clock::from_FILETIME(file);
}
std::string DateOf(const DateTime& at) {
  const FILETIME file = winrt::clock::to_FILETIME(at);
  SYSTEMTIME utc{};
  SYSTEMTIME local{};
  if (!::FileTimeToSystemTime(&file, &utc) || !::SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) return {};
  return DateText(std::chrono::year(local.wYear) / std::chrono::month(local.wMonth) / std::chrono::day(local.wDay));
}

// A card with its question over one picker.
template <class Picker>
kit::FrameworkElement MakePicker(const Picker& picker) {
  controls::StackPanel panel;
  panel.Spacing(kTight);
  panel.Children().Append(kit::MakeText(L"KitBodyTextStyle"));
  picker.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
  panel.Children().Append(picker);
  controls::Border card;
  card.Style(kit::StyleOf(L"KitCardStyle"));
  card.Padding(xaml::ThicknessHelper::FromLengths(kEdge, 12, kEdge, 12));
  card.Child(panel);
  return card;
}
template <class Picker>
Picker PickerOf(const kit::FrameworkElement& element, const hstring& label, bool open) {
  const auto parts = element.as<controls::Border>().Child().as<controls::StackPanel>().Children();
  parts.GetAt(0).as<controls::TextBlock>().Text(label);
  const auto picker = parts.GetAt(1).as<Picker>();
  xaml::Automation::AutomationProperties::SetName(picker, label);
  picker.IsEnabled(open);
  return picker;
}

kit::Item DateItem(std::string key, const hstring& label, const std::string& date, bool open,
                   std::function<void(const std::string&)> changed) {
  return {.key = std::move(key),
          .part = kit::Custom{
              .make =
                  [changed = std::move(changed)] {
                    controls::CalendarDatePicker picker;
                    picker.DateChanged([changed](const auto&, const controls::CalendarDatePickerDateChangedEventArgs& args) {
                      const auto day = args.NewDate();
                      if (!day) return;
                      if (const std::string picked = DateOf(day.Value()); !picked.empty()) changed(picked);
                    });
                    return MakePicker(picker);
                  },
              .update =
                  [label, date, open](const kit::FrameworkElement& element) {
                    const auto picker = PickerOf<controls::CalendarDatePicker>(element, label, open);
                    const auto shown = picker.Date();
                    // what already shows is left: setting it again would report it as the person's
                    if (shown && DateOf(shown.Value()) == date) return;
                    const auto noon = NoonOf(date);
                    // a day that is over stays the one that shows, until another is picked
                    const DateTime now = winrt::clock::now();
                    picker.MinDate(noon ? std::min(*noon, now) : now);
                    if (noon) {
                      picker.Date(IReference<DateTime>(*noon));
                    } else {
                      picker.Date(nullptr);
                    }
                  }}};
}

}  // namespace

hstring NeedWords(const std::string& problem) {
  if (problem == urnet::SidecarScheduleNeedsTime) return Loc("programs_time");
  if (problem == urnet::SidecarScheduleNeedsRunner) return Loc("device");
  if (problem == urnet::SidecarScheduleNeedsDays) return Loc("programs_day");
  if (problem == urnet::SidecarScheduleNeedsDate) return Loc("programs_date");
  if (problem == urnet::SidecarScheduleNeedsZone) return Loc("settings_calendar_zone");
  if (problem == urnet::SidecarScheduleNeedsDue) return Loc("programs_due_by");
  if (problem == urnet::SidecarScheduleNeedsRunBudget) return Loc("programs_run_budget");
  if (problem == urnet::SidecarScheduleNeedsMonthBudget) return Loc("programs_month_budget");
  if (problem == urnet::SidecarScheduleNeedsFinish) return Loc("programs_branch");
  return {};
}

hstring TimeOfDayWords(int64_t hour, int64_t minute) {
  SYSTEMTIME at{};
  // the day says nothing, and the system wants one
  at.wYear = 2024;
  at.wMonth = at.wDay = 1;
  at.wHour = static_cast<WORD>(hour);
  at.wMinute = static_cast<WORD>(minute);
  wchar_t text[64] = {};
  if (!::GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &at, nullptr, text, 64)) return {};
  return kit::OwnDigits(winrt::to_string(text));
}

hstring DateWords(const std::string& date) {
  const auto noon = NoonOf(date);
  if (!noon) return {};
  return DayText(std::chrono::duration_cast<std::chrono::milliseconds>(winrt::clock::to_sys(*noon).time_since_epoch()).count());
}

hstring HoursWords(int64_t hours) { return SayCount("programs_every_hours", hours, CountIn(hours)); }
hstring LengthWords(int64_t minutes) { return minutes == 0 ? Loc("off") : MinutesText(minutes); }

hstring WhenWords(const urnet::SidecarProgramScheduleForm& when) {
  const std::wstring at = InSentence(TimeOfDayWords(when.hour, when.minute));
  hstring first = Loc("programs_time_other");
  if (when.every == urnet::SidecarScheduleDaily) {
    first = Say("programs_daily_at", at);
  } else if (when.every == urnet::SidecarScheduleWeekly) {
    std::vector<hstring> days;
    for (size_t i = 0; i < kDays.size(); ++i) {
      if (HasDay(when, kDays[i])) days.push_back(WeekdayWords(i));
    }
    first = Say("programs_weekly_at", std::wstring{ListedText(days)}, at);
  } else if (when.every == urnet::SidecarScheduleHourly) {
    first = HoursWords(when.hours);
  } else if (when.every == urnet::SidecarScheduleOnce) {
    const hstring date = DateWords(when.date);
    first = Say("programs_once_at", InSentence(date.empty() ? winrt::to_hstring(when.date) : date), at);
  }
  hstring due;
  if (when.has_due && when.every == urnet::SidecarScheduleHourly) {
    due = Say("programs_due_after", InSentence(MinutesText(when.due_minutes)));
  } else if (when.has_due) {
    due = Say("bot_deadline_due", InSentence(TimeOfDayWords(when.due_hour, when.due_minute)));
  }
  return FactsLine({first, due});
}

kit::Item TimeOfDayItem(std::string key, const hstring& label, int64_t hour, int64_t minute, bool open,
                        std::function<void(int64_t, int64_t)> changed) {
  return {.key = std::move(key),
          .part = kit::Custom{
              .make =
                  [changed = std::move(changed)] {
                    controls::TimePicker picker;
                    picker.SelectedTimeChanged(
                        [changed](const auto&, const controls::TimePickerSelectedValueChangedEventArgs& args) {
                          const auto time = args.NewTime();
                          if (!time) return;
                          const auto minutes = std::chrono::duration_cast<std::chrono::minutes>(time.Value()).count();
                          changed(minutes / 60, minutes % 60);
                        });
                    return MakePicker(picker);
                  },
              .update =
                  [label, hour, minute, open](const kit::FrameworkElement& element) {
                    const auto picker = PickerOf<controls::TimePicker>(element, label, open);
                    const TimeSpan time = std::chrono::hours(hour) + std::chrono::minutes(minute);
                    const auto shown = picker.SelectedTime();
                    if (!shown || shown.Value() != time) picker.SelectedTime(IReference<TimeSpan>(time));
                  }}};
}

void AddWhen(std::vector<kit::Item>& items, const urnet::SidecarProgramScheduleForm& when, bool open,
             const WhenActs& acts) {
  if (when.every.empty()) {
    // one these controls can't show: a choice above takes its place
    items.push_back({.key = "other", .part = kit::Note{Loc("programs_time_other")}});
    return;
  }
  if (when.every == urnet::SidecarScheduleHourly) {
    items.push_back({.key = "hours",
                     .part = kit::Group{{{.key = "hours",
                                          .title = Loc("programs_hourly"),
                                          .end = kit::End::Go(HoursWords(when.hours)),
                                          .enabled = open,
                                          .press = acts.pickHours}}}});
    return;
  }
  if (when.every == urnet::SidecarScheduleWeekly) {
    kit::Filters days{.toggled = [day = acts.day, open](const std::string& id, bool on) {
      if (open) day(id, on);
    }};
    for (size_t i = 0; i < kDays.size(); ++i) {
      days.filters.push_back({.key = kDays[i], .label = WeekdayWords(i), .on = HasDay(when, kDays[i])});
    }
    items.push_back({.key = "days", .part = std::move(days)});
  }
  if (when.every == urnet::SidecarScheduleOnce) {
    items.push_back(DateItem("date", Loc("programs_date"), when.date, open, acts.date));
  }
  items.push_back(TimeOfDayItem("time", Loc("programs_time"), when.hour, when.minute, open, acts.time));
}

kit::Item PickItem(std::string key, const std::vector<int64_t>& choices, int64_t chosen,
                   const std::function<hstring(int64_t)>& words, std::function<void(int64_t)> picked) {
  kit::Group group;
  for (const int64_t choice : choices) {
    group.rows.push_back({.key = key + "-" + std::to_string(choice),
                          .title = words(choice),
                          .end = kit::End::Choice(choice == chosen),
                          .press = [picked, choice] { picked(choice); }});
  }
  return {.key = std::move(key), .part = std::move(group)};
}

}  // namespace urnw::sidecar::bot
