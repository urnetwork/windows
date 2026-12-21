// The device clock is wrong (owner 2026-12-18): when URnetwork measures this
// device's clock more than 5 minutes off, the app says how far off and how to
// fix it (sdk device_clock.go and cant_reach.go, connect platform_clock.go).
//
// Two surfaces show the one message (DeviceClockMessage.h has its words):
//
//   - the prompt, prominently, in place of the "Can't reach URnetwork" prompt
//     (the window's RegionPromptBar): it opens once each time the connect
//     window's stall reason turns to device-clock-wrong (the sdk's
//     DeviceClockWrongOnStall, which the app asks on every stats snapshot),
//     and goes when the reason turns to anything else or the user closes it.
//     The region picker never opens for it: the sdk's CantReachOnStall stays
//     false for a wrong clock, and no connection region helps one;
//   - the banner, less prominently, on the connect page, while a connection is
//     up and WindowStatus.DeviceClockWrong is true.
//
// Both say how far off from WindowStatus.DeviceClockSkewMillis: to the minute,
// positive when the device is ahead, in at most its two largest units that are
// not zero (owner 2026-12-19, "Two largest units": "8 hours", "1 hour, 12
// minutes", "55 years, 11 months"; LargestTwo). DeviceClockFormat.h words them
// with Windows' own formatter.
//
// Pure and portable, no Windows header: tools/device-clock-tests.cpp runs the
// turns on any host, and `urnetworkd selftest` runs them against the SDK's own
// DeviceClockWrongOnStall.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace urnw::device_clock {

// the window's stall reason on a device whose clock is wrong (connect
// WindowStallDeviceClockWrong)
inline constexpr std::string_view kStallReason = "device-clock-wrong";

// |skewMillis| to the nearest minute (the sdk already rounds to it).
constexpr uint64_t RoundedMinutes(int64_t skewMillis) {
  // |INT64_MIN| is 2^63, which an unsigned magnitude holds
  const uint64_t magnitude = skewMillis < 0 ? 0 - static_cast<uint64_t>(skewMillis)
                                            : static_cast<uint64_t>(skewMillis);
  return (magnitude + 30'000) / 60'000;
}

// The units the message can name, largest first.
enum class Unit { Year, Month, Day, Hour, Minute };

// How far off, in the units the message can name: whole years, months, days,
// hours and minutes, as the calendar counts them from `nowMillis` (this
// device's own clock, unix epoch milliseconds, read in UTC) forward by
// |skewMillis| to the nearest minute, as apple's DateComponentsFormatter
// counts a time interval from the current date. A month added to a day the
// next month does not have lands on its last day (January 31 + 1 month is
// February 28 or 29).
struct Parts {
  int64_t years = 0;
  int64_t months = 0;
  int64_t days = 0;
  int64_t hours = 0;
  int64_t minutes = 0;

  bool operator==(const Parts&) const = default;
};

namespace calendar {

// floor(a / b) for b > 0, for times before 1970 too
constexpr int64_t FloorDiv(int64_t a, int64_t b) {
  const int64_t q = a / b;
  return q * b == a || 0 <= a ? q : q - 1;
}

// The proleptic Gregorian calendar's days since 1970-01-01 and back (H.
// Hinnant's days_from_civil and civil_from_days).
constexpr int64_t DaysFromCivil(int64_t year, int64_t month, int64_t day) {
  year -= month <= 2 ? 1 : 0;
  const int64_t era = FloorDiv(year, 400);
  const int64_t yearOfEra = year - era * 400;
  const int64_t dayOfYear = (153 * (month + (2 < month ? -3 : 9)) + 2) / 5 + day - 1;
  const int64_t dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
  return era * 146097 + dayOfEra - 719468;
}

struct Civil {
  int64_t year = 1970;
  int64_t month = 1;  // 1-12
  int64_t day = 1;    // 1-31
};

constexpr Civil CivilFromDays(int64_t days) {
  days += 719468;
  const int64_t era = FloorDiv(days, 146097);
  const int64_t dayOfEra = days - era * 146097;
  const int64_t yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
  const int64_t dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
  const int64_t shifted = (5 * dayOfYear + 2) / 153;
  const int64_t day = dayOfYear - (153 * shifted + 2) / 5 + 1;
  const int64_t month = shifted < 10 ? shifted + 3 : shifted - 9;
  return {yearOfEra + era * 400 + (month <= 2 ? 1 : 0), month, day};
}

constexpr int64_t DaysInMonth(int64_t year, int64_t month) {
  if (month == 2) return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0) ? 29 : 28;
  return month == 4 || month == 6 || month == 9 || month == 11 ? 30 : 31;
}

// `minute` (minutes since the epoch) and `months` calendar months on, at the
// same time of day: the same day of the month, or that month's last day.
constexpr int64_t AddMonths(int64_t minute, int64_t months) {
  const int64_t days = FloorDiv(minute, 1440);
  const Civil from = CivilFromDays(days);
  const int64_t index = from.year * 12 + (from.month - 1) + months;
  const int64_t year = FloorDiv(index, 12);
  const int64_t month = index - year * 12 + 1;
  const int64_t day = from.day < DaysInMonth(year, month) ? from.day : DaysInMonth(year, month);
  return DaysFromCivil(year, month, day) * 1440 + (minute - days * 1440);
}

}  // namespace calendar

constexpr Parts PartsOf(int64_t skewMillis, int64_t nowMillis) {
  const int64_t start = calendar::FloorDiv(nowMillis, 60'000);
  const int64_t end = start + static_cast<int64_t>(RoundedMinutes(skewMillis));
  const calendar::Civil from = calendar::CivilFromDays(calendar::FloorDiv(start, 1440));
  const calendar::Civil to = calendar::CivilFromDays(calendar::FloorDiv(end, 1440));
  // the whole months from start to end: to's month, or the one before it when
  // start's day and time of day are not reached in to's month
  int64_t months = (to.year - from.year) * 12 + (to.month - from.month);
  if (0 < months && end < calendar::AddMonths(start, months)) --months;
  const int64_t rest = end - calendar::AddMonths(start, months);
  return {.years = months / 12,
          .months = months % 12,
          .days = rest / 1440,
          .hours = rest / 60 % 24,
          .minutes = rest % 60};
}

// One unit the message names, and its count.
struct Measure {
  int64_t value = 0;
  Unit unit = Unit::Minute;

  bool operator==(const Measure&) const = default;
};

// What the message says: at most the two largest units that are not zero
// (owner 2026-12-19, "Two largest units"), largest first, each in full words,
// the smaller ones left out (1 year, 0 months and 5 days is "1 year, 5 days";
// 1 day, 2 hours and 12 minutes is "1 day, 2 hours"). A skew under half a
// minute, which the sdk never reports as wrong, is 0 minutes.
struct Measures {
  std::array<Measure, 2> items{};
  size_t count = 0;

  bool operator==(const Measures&) const = default;
};

constexpr Measures LargestTwo(const Parts& parts) {
  Measures measures;
  const std::array<Measure, 5> all{{{parts.years, Unit::Year},
                                    {parts.months, Unit::Month},
                                    {parts.days, Unit::Day},
                                    {parts.hours, Unit::Hour},
                                    {parts.minutes, Unit::Minute}}};
  for (const Measure& measure : all) {
    if (measure.value == 0) continue;
    measures.items[measures.count++] = measure;
    if (measures.count == measures.items.size()) break;
  }
  if (measures.count == 0) measures.items[measures.count++] = Measure{0, Unit::Minute};
  return measures;
}

// One window status snapshot, as the connect page reads it.
struct Snapshot {
  // the sdk's DeviceClockWrongOnStall(previous reason, this reason): the
  // reason has just turned to device-clock-wrong
  bool turned = false;
  // the reason is device-clock-wrong now (DeviceClockWrongOnStall("", reason))
  bool diagnosis = false;
  // a connection is up (the aggregate health reads Connected or Degraded)
  bool connected = false;
  // WindowStatus.DeviceClockWrong and WindowStatus.DeviceClockSkewMillis
  bool clockWrong = false;
  int64_t skewMillis = 0;
};

// What the snapshot shows.
struct Shown {
  // the prompt is open with the clock message
  bool prompt = false;
  // the connect page's banner shows the clock message
  bool banner = false;
  // the skew the message words; never 0 while either shows
  int64_t skewMillis = 0;

  bool operator==(const Shown&) const = default;
};

// The prompt's turns. Not thread-safe: the UI thread's.
class Notice {
 public:
  Shown Note(const Snapshot& snapshot) {
    if (snapshot.skewMillis != 0) skewMillis_ = snapshot.skewMillis;
    // once per turn, as the can't-reach prompt is raised; a turn whose status
    // has no skew yet (the diagnosis and the measure are read at different
    // moments) opens the prompt with the first status that has one
    if (snapshot.turned) pending_ = true;
    if (!snapshot.diagnosis) {
      pending_ = false;
      open_ = false;
    }
    if (pending_ && snapshot.skewMillis != 0) {
      pending_ = false;
      open_ = true;
    }
    Shown shown;
    shown.prompt = open_;
    shown.banner = !open_ && snapshot.connected && snapshot.clockWrong && snapshot.skewMillis != 0;
    if (shown.prompt || shown.banner) shown.skewMillis = skewMillis_;
    return shown;
  }

  // The user closed the prompt: it stays closed until the next turn.
  void Closed() {
    open_ = false;
    pending_ = false;
  }

 private:
  bool pending_ = false;
  bool open_ = false;
  // the latest skew a status carried
  int64_t skewMillis_ = 0;
};

}  // namespace urnw::device_clock
