// The device clock message's words (Common/DeviceClock.h has when it shows):
// the store's sentence for a clock ahead or behind, with how far off in
// Windows' own words (Common/DeviceClockFormat.h), and under it the line about
// two systems that disagree on the hardware clock's time zone, which the store
// tags Windows and Linux only. The prompt and the banner show the same text,
// and tapping either opens Windows' date and time settings.
//
// Pure and portable: tools/device-clock-tests.cpp composes it from the
// generated English catalog on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <format>
#include <string>
#include <string_view>

namespace urnw::device_clock {

// the store's keys (localizations keys/device_clock_*.yaml); the sentences'
// {duration} lowers to "{}" for std::format
inline constexpr const char* kAheadKey = "device_clock_ahead";
inline constexpr const char* kBehindKey = "device_clock_behind";
inline constexpr const char* kDualBootKey = "device_clock_fix_dual_boot";

// what tapping the message opens: Settings > Time & language > Date & time,
// where "Set time automatically" is
inline constexpr const wchar_t* kSettingsUri = L"ms-settings:dateandtime";

// the sentence for the skew's sign: ahead when positive (sdk
// WindowStatus.DeviceClockSkewMillis)
constexpr const char* KeyFor(int64_t skewMillis) {
  return 0 < skewMillis ? kAheadKey : kBehindKey;
}

// The message: the sentence, with `duration` (the skew's magnitude in words),
// and the dual boot line under it. `localize(key)` is the catalog's text
// (urnw::Localized).
template <typename Localize>
std::wstring MessageFor(int64_t skewMillis, std::wstring_view duration, Localize localize) {
  const std::wstring sentence = localize(KeyFor(skewMillis));
  std::wstring message = std::vformat(sentence, std::make_wformat_args(duration));
  message += L"\n";
  message += localize(kDualBootKey);
  return message;
}

}  // namespace urnw::device_clock
