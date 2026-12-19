// How far off the device clock is, in words (DeviceClock.h): |skewMillis| as
// Windows itself writes a duration, in the UI language, in full words, to the
// minute ("8 hours", "1 hour, 12 minutes", "8 Stunden").
//
// Windows' own formatter is the ICU that ships in Windows (icu.dll, Windows 10
// 1903 and later): each of the days, hours and minutes that are not zero as a
// measure in full words (unumf, skeleton "measure-unit/duration-hour
// unit-width-full-name"), joined by the language's list of units (ulistfmt).
// It is loaded at run time, so a Windows without one of its functions falls
// back instead of refusing to start: to the shell's duration (StrFromTimeInterval,
// "8 hr 3 min", in Windows' display language) while it fits its 49 days, then
// to the language's duration format (GetDurationFormatEx, "8:03:00").
//
// `urnetworkd selftest` checks each formatter on the Windows it runs on.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace urnw::device_clock {

// |skewMillis| in words, in `language` (a BCP 47 tag, as urnw::PrimaryLanguage
// gives it, "pt-BR"). Never empty.
std::wstring FormatSkew(int64_t skewMillis, std::string_view language);

// The formatters FormatSkew tries, in order.
enum class Formatter {
  // Windows' ICU: full words in `language`
  Icu,
  // the shell's StrFromTimeInterval: abbreviated, in Windows' display language;
  // up to 2^32 - 1 ms
  ShellInterval,
  // GetDurationFormatEx with the language's own duration format
  LocaleDuration,
};

// One formatter alone, for the selftest: empty when it is not available on this
// Windows, or cannot write this skew.
std::wstring FormatSkewWith(Formatter formatter, int64_t skewMillis, std::string_view language);

}  // namespace urnw::device_clock
