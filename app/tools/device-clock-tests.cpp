// Executable spec for the device clock message (Common/DeviceClock.h,
// App/DeviceClockMessage.h; owner 2026-12-18): the prompt's turns and the
// banner, the skew's parts and sign, the message's words from the generated
// catalogs, and the wiring of the connect page, the window and the service's
// selftest. The sdk's own rule (DeviceClockWrongOnStall, CantReachOnStall) is
// tested there and, against the SDK the MSI ships, by `urnetworkd selftest`,
// which also checks Windows' words for the skew; here the turns take the
// sdk's answers as inputs. Runs on any host with a C++20 compiler, against
// the app sources and the generated strings, so it needs no SDK build and no
// Windows:
//
//   c++ -std=c++20 -I ../src/App -I ../src/Common device-clock-tests.cpp -o /tmp/device-clock-tests && /tmp/device-clock-tests ..
//
// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "DeviceClock.h"
#include "DeviceClockMessage.h"

namespace {

int gFailures = 0;
int gCases = 0;
std::string gCurrentCase;

void Fail(const std::string& message) {
  ++gFailures;
  std::cout << "  FAIL [" << gCurrentCase << "] " << message << "\n";
}

void Case(const std::string& name) {
  ++gCases;
  gCurrentCase = name;
}

std::string ReadFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    Fail("cannot read " + path);
    return {};
  }
  std::ostringstream out;
  out << in.rdbuf();
  return out.str();
}

bool Contains(const std::string& text, const std::string& needle) {
  return text.find(needle) != std::string::npos;
}

size_t Count(const std::string& text, const std::string& needle) {
  size_t count = 0;
  for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + 1)) ++count;
  return count;
}

// A catalog's value for `name`, its XML entities decoded; empty when absent.
std::string ReswValue(const std::string& resw, const std::string& name) {
  const std::string open = "<data name=\"" + name + "\" xml:space=\"preserve\">";
  const size_t data = resw.find(open);
  if (data == std::string::npos) return {};
  const size_t start = resw.find("<value>", data);
  const size_t end = resw.find("</value>", start);
  if (start == std::string::npos || end == std::string::npos) return {};
  std::string value = resw.substr(start + 7, end - start - 7);
  for (const auto& [entity, text] : std::vector<std::pair<std::string, std::string>>{
           {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}, {"&amp;", "&"}}) {
    for (size_t at = value.find(entity); at != std::string::npos; at = value.find(entity, at + 1)) {
      value.replace(at, entity.size(), text);
    }
  }
  return value;
}

// ASCII only: the English catalog's words for these keys
std::wstring WidenAscii(const std::string& text) { return std::wstring(text.begin(), text.end()); }
std::string NarrowAscii(const std::wstring& text) {
  std::string out;
  for (wchar_t c : text) out += c < 0x80 ? static_cast<char>(c) : '?';
  return out;
}

// The sdk's rule, as sdk cant_reach.go states it, for the turns below.
bool TurnedToClockWrong(const std::string& previous, const std::string& reason) {
  return reason == urnw::device_clock::kStallReason && previous != urnw::device_clock::kStallReason;
}

}  // namespace

int main(int argc, char** argv) {
  const std::string appDir = 1 < argc ? argv[1] : "..";
  namespace clock = urnw::device_clock;
  constexpr int64_t kMinute = 60'000;
  constexpr int64_t kEightHours = 8 * 60 * kMinute;

  constexpr int64_t kDay = 24 * 60 * kMinute;
  namespace calendar = clock::calendar;

  Case("the calendar: days since 1970-01-01 and back, before 1970 too");
  {
    if (calendar::DaysFromCivil(1970, 1, 1) != 0 || calendar::DaysFromCivil(2000, 3, 1) != 11017 ||
        calendar::DaysFromCivil(1969, 12, 31) != -1) {
      Fail("DaysFromCivil is off");
    }
    for (const int64_t days : {int64_t{-719468}, int64_t{-1}, int64_t{0}, int64_t{11016},
                               calendar::DaysFromCivil(2026, 12, 21), calendar::DaysFromCivil(2028, 2, 29)}) {
      const calendar::Civil civil = calendar::CivilFromDays(days);
      if (calendar::DaysFromCivil(civil.year, civil.month, civil.day) != days) {
        Fail(std::format("CivilFromDays({}) = {}-{}-{} does not come back", days, civil.year,
                         civil.month, civil.day));
      }
    }
    if (calendar::FloorDiv(-1, 1440) != -1 || calendar::FloorDiv(-1440, 1440) != -1 ||
        calendar::FloorDiv(1439, 1440) != 0) {
      Fail("FloorDiv does not round down");
    }
  }

  Case("the skew's parts: the calendar's years, months, days, hours and minutes from now, to the minute");
  {
    const int64_t december = calendar::DaysFromCivil(2026, 12, 21) * kDay + 12 * 60 * kMinute;
    struct Row {
      int64_t skew;
      int64_t now;
      clock::Parts parts;
    };
    for (const Row& row : {
             Row{kEightHours, december, {0, 0, 0, 8, 0}},
             Row{-kEightHours, december, {0, 0, 0, 8, 0}},
             Row{(26 * 60 + 12) * kMinute, december, {0, 0, 1, 2, 12}},
             Row{kEightHours - 29'000, december, {0, 0, 0, 8, 0}},
             Row{kEightHours - 31'000, december, {0, 0, 0, 7, 59}},
             Row{29'999, december, {0, 0, 0, 0, 0}},
             Row{30'000, december, {0, 0, 0, 0, 1}},
             // 2026-12-21 noon + 400 days is 2028-01-25 noon
             Row{-400 * kDay, december, {1, 1, 4, 0, 0}},
             // a clock reset to the epoch, behind by the days to 2026-12-21
             Row{-calendar::DaysFromCivil(2026, 12, 21) * kDay, 0, {56, 11, 20, 0, 0}},
             // a month lands on the next month's last day: January 31 + 28 days
             Row{28 * kDay, calendar::DaysFromCivil(2027, 1, 31) * kDay, {0, 1, 0, 0, 0}},
             // a month not yet reached: one minute short of February 15 noon
             Row{31 * kDay - kMinute, calendar::DaysFromCivil(2027, 1, 15) * kDay + 12 * 60 * kMinute,
                 {0, 0, 30, 23, 59}},
             // a year from February 29
             Row{365 * kDay, calendar::DaysFromCivil(2028, 2, 29) * kDay, {1, 0, 0, 0, 0}},
             // a device clock before 1970
             Row{2 * kDay, -kDay, {0, 0, 2, 0, 0}},
             // the owner's example: a clock at 1971-01-01, 2026-12-21 the real date
             Row{calendar::DaysFromCivil(2026, 12, 21) * kDay - calendar::DaysFromCivil(1971, 1, 1) * kDay,
                 calendar::DaysFromCivil(1971, 1, 1) * kDay, {55, 11, 20, 0, 0}},
         }) {
      const clock::Parts got = clock::PartsOf(row.skew, row.now);
      if (!(got == row.parts)) {
        Fail(std::format("PartsOf({}, {}) = {}y {}mo {}d {}h {}m", row.skew, row.now, got.years,
                         got.months, got.days, got.hours, got.minutes));
      }
    }
  }

  Case("the words name at most the two largest units that are not zero (owner 2026-12-19)");
  {
    using clock::Measure;
    using clock::Unit;
    struct Row {
      clock::Parts parts;
      std::vector<Measure> want;
    };
    for (const Row& row : {
             Row{{0, 0, 0, 8, 0}, {{8, Unit::Hour}}},
             Row{{0, 0, 0, 1, 12}, {{1, Unit::Hour}, {12, Unit::Minute}}},
             Row{{0, 0, 1, 2, 12}, {{1, Unit::Day}, {2, Unit::Hour}}},
             Row{{55, 11, 3, 4, 5}, {{55, Unit::Year}, {11, Unit::Month}}},
             Row{{1, 0, 5, 0, 0}, {{1, Unit::Year}, {5, Unit::Day}}},
             Row{{0, 0, 0, 0, 6}, {{6, Unit::Minute}}},
             Row{{0, 0, 0, 0, 0}, {{0, Unit::Minute}}},
         }) {
      const clock::Measures got = clock::LargestTwo(row.parts);
      const bool same = got.count == row.want.size() &&
                        std::equal(row.want.begin(), row.want.end(), got.items.begin());
      if (!same) {
        std::string text;
        for (size_t index = 0; index < got.count; ++index) {
          text += std::format("{}{}x{}", index ? ", " : "", got.items[index].value,
                              static_cast<int>(got.items[index].unit));
        }
        Fail(std::format("LargestTwo({}y {}mo {}d {}h {}m) = [{}]", row.parts.years, row.parts.months,
                         row.parts.days, row.parts.hours, row.parts.minutes, text));
      }
    }
    // the rule is constexpr: the window words a snapshot with no allocation of its own
    static_assert(clock::LargestTwo(clock::PartsOf(8LL * 60 * 60'000, 0)).count == 1);
  }

  Case("the two units are the skew's own, truncated: never rounded up into the next");
  {
    using clock::Measure;
    using clock::Unit;
    const int64_t december = calendar::DaysFromCivil(2026, 12, 21) * kDay;
    struct Row {
      int64_t skew;
      int64_t now;
      Measure first;
      Measure second;
      size_t count;
    };
    for (const Row& row : {
             // the owner's three: "8 hours", "1 hour, 12 minutes", "55 years, 11 months"
             Row{kEightHours, december, {8, Unit::Hour}, {}, 1},
             Row{72 * kMinute, december, {1, Unit::Hour}, {12, Unit::Minute}, 2},
             Row{december - calendar::DaysFromCivil(1971, 1, 1) * kDay,
                 calendar::DaysFromCivil(1971, 1, 1) * kDay, {55, Unit::Year}, {11, Unit::Month}, 2},
             // 1 day, 23 hours and 45 minutes is "1 day, 23 hours", not "1 day, 24 hours"
             Row{(24 * 60 + 23 * 60 + 45) * kMinute, december, {1, Unit::Day}, {23, Unit::Hour}, 2},
             // a minute short of 56 years is 55 years and 11 months, not "55 years, 12 months"
             // and not 56 years: from 1971-01-01 to 2026-12-31 23:59
             Row{(calendar::DaysFromCivil(2026, 12, 31) - calendar::DaysFromCivil(1971, 1, 1)) * kDay +
                     (23 * 60 + 59) * kMinute,
                 calendar::DaysFromCivil(1971, 1, 1) * kDay, {55, Unit::Year}, {11, Unit::Month}, 2},
             // a minute short of the next unit stays short of it: never "1 hour", "17 hours"
             // or "2 days" (only the skew itself is rounded, to the minute, as the sdk does)
             Row{59 * kMinute, december, {59, Unit::Minute}, {}, 1},
             Row{2 * kEightHours + 59 * kMinute, december, {16, Unit::Hour}, {59, Unit::Minute}, 2},
             Row{(2 * 24 * 60 - 1) * kMinute, december, {1, Unit::Day}, {23, Unit::Hour}, 2},
         }) {
      const clock::Measures got = clock::LargestTwo(clock::PartsOf(row.skew, row.now));
      const bool same = got.count == row.count && got.items[0] == row.first &&
                        (row.count < 2 || got.items[1] == row.second);
      if (!same) {
        Fail(std::format("LargestTwo(PartsOf({}, {})) = {} measures: {}x{}, {}x{}", row.skew, row.now,
                         got.count, got.items[0].value, static_cast<int>(got.items[0].unit),
                         got.items[1].value, static_cast<int>(got.items[1].unit)));
      }
    }
  }

  Case("the sentence for the sign: ahead when positive, behind when negative");
  if (std::string(clock::KeyFor(kEightHours)) != "device_clock_ahead" ||
      std::string(clock::KeyFor(-kEightHours)) != "device_clock_behind") {
    Fail("KeyFor picks the wrong sentence");
  }

  // ---- the turns ----------------------------------------------------------
  struct Turns {
    clock::Notice notice;
    std::string previous;
    clock::Shown Note(const std::string& reason, bool connected, bool clockWrong, int64_t skew) {
      const clock::Shown shown = notice.Note({.turned = TurnedToClockWrong(previous, reason),
                                              .diagnosis = TurnedToClockWrong("", reason),
                                              .connected = connected,
                                              .clockWrong = clockWrong,
                                              .skewMillis = skew});
      previous = reason;
      return shown;
    }
  };
  const std::string wrong{clock::kStallReason};

  Case("the prompt opens once each time the diagnosis turns to device-clock-wrong");
  {
    Turns turns;
    if (!(turns.Note("evaluating", false, true, kEightHours) == clock::Shown{})) {
      Fail("shows something before the diagnosis");
    }
    if (!(turns.Note(wrong, false, true, kEightHours) ==
          clock::Shown{.prompt = true, .skewMillis = kEightHours})) {
      Fail("the turn does not open the prompt with the skew");
    }
    if (!turns.Note(wrong, false, true, kEightHours).prompt) Fail("closes while the diagnosis holds");
    if (turns.Note("platform-unreachable", false, false, 0).prompt) {
      Fail("stays open after the diagnosis turned away");
    }
    if (!turns.Note(wrong, false, true, -kEightHours).prompt) Fail("does not open at the next turn");
  }

  Case("closed by the user, it stays closed until the next turn");
  {
    Turns turns;
    turns.Note(wrong, false, true, kEightHours);
    turns.notice.Closed();
    if (turns.Note(wrong, false, true, kEightHours).prompt) Fail("reopens while the diagnosis holds");
    turns.Note("evaluating", false, true, kEightHours);
    if (!turns.Note(wrong, false, true, kEightHours).prompt) Fail("does not reopen at the next turn");
  }

  Case("a turn whose status carries no skew yet opens with the first that does");
  {
    // the diagnosis and the measure are read at different moments (sdk
    // GetWindowStatus): the message never says "0 minutes"
    Turns turns;
    if (turns.Note(wrong, false, false, 0).prompt) Fail("opens with no skew to say");
    if (!(turns.Note(wrong, false, true, kEightHours) ==
          clock::Shown{.prompt = true, .skewMillis = kEightHours})) {
      Fail("does not open with the first skew");
    }
    if (!(turns.Note(wrong, false, false, 0) == clock::Shown{.prompt = true, .skewMillis = kEightHours})) {
      Fail("an open prompt loses its skew to a status without one");
    }
    // and a pending turn ends with its diagnosis
    Turns other;
    other.Note(wrong, false, false, 0);
    other.Note("", false, false, 0);
    if (other.Note("", false, true, kEightHours).prompt) Fail("a turn that ended opened later");
  }

  Case("connected on a wrong clock: the banner, never with the prompt");
  {
    Turns turns;
    if (!(turns.Note("", true, true, -kEightHours) ==
          clock::Shown{.banner = true, .skewMillis = -kEightHours})) {
      Fail("no banner while connected on a wrong clock");
    }
    if (!(turns.Note("", true, false, 0) == clock::Shown{})) Fail("a banner on a right clock");
    if (turns.Note("", false, true, kEightHours).banner) Fail("a banner while not connected");
    if (turns.Note("", true, true, 0).banner) Fail("a banner with no skew to say");
    // a degraded connection's window can stall on the clock: the prompt, not both
    const clock::Shown both = turns.Note(wrong, true, true, kEightHours);
    if (!both.prompt || both.banner) Fail("the prompt and the banner show together");
  }

  // ---- the words ------------------------------------------------------------
  const std::string stringsDir = appDir + "/src/App/Strings/";
  const std::string english = ReadFile(stringsDir + "en/Resources.resw");

  Case("the English catalog has the store's words, word for word");
  {
    const std::map<std::string, std::string> want = {
        {"device_clock_ahead",
         "This device's clock is {} ahead. Turn on setting the date and time automatically, then "
         "connect again."},
        {"device_clock_behind",
         "This device's clock is {} behind. Turn on setting the date and time automatically, then "
         "connect again."},
        {"device_clock_fix_dual_boot",
         "If this computer also runs another operating system, or this is a virtual machine, they "
         "may disagree about the time zone of the hardware clock: set both to keep it in UTC."},
    };
    for (const auto& [key, text] : want) {
      if (ReswValue(english, key) != text) Fail(key + " reads \"" + ReswValue(english, key) + "\"");
    }
    const std::string tagged = ReadFile(stringsDir + "windows-keys.txt");
    for (const char* key : {clock::kAheadKey, clock::kBehindKey, clock::kDualBootKey}) {
      if (!Contains(tagged, std::string("\n") + key + "\n")) Fail(std::string(key) + " is not tagged windows");
    }
  }

  Case("the message: the sentence with its duration, the dual boot line under it");
  {
    const auto localize = [&](const char* key) { return WidenAscii(ReswValue(english, key)); };
    const std::wstring ahead = clock::MessageFor(kEightHours, L"8 hours", localize);
    const std::string wantAhead =
        "This device's clock is 8 hours ahead. Turn on setting the date and time automatically, "
        "then connect again.\nIf this computer also runs another operating system, or this is a "
        "virtual machine, they may disagree about the time zone of the hardware clock: set both "
        "to keep it in UTC.";
    if (NarrowAscii(ahead) != wantAhead) Fail("ahead reads \"" + NarrowAscii(ahead) + "\"");
    const std::wstring behind = clock::MessageFor(-kEightHours, L"8 hours", localize);
    if (!NarrowAscii(behind).starts_with("This device's clock is 8 hours behind. Turn on")) {
      Fail("behind reads \"" + NarrowAscii(behind) + "\"");
    }
  }

  Case("every locale has the three keys, and each sentence takes its duration once");
  {
    size_t locales = 0;
    for (const auto& entry : std::filesystem::directory_iterator(stringsDir)) {
      if (!entry.is_directory()) continue;
      const std::string locale = entry.path().filename().string();
      const std::string resw = ReadFile(entry.path().string() + "/Resources.resw");
      ++locales;
      for (const char* key : {clock::kAheadKey, clock::kBehindKey}) {
        const std::string sentence = ReswValue(resw, key);
        if (Count(sentence, "{}") != 1 || Count(sentence, "{") != 1 || Count(sentence, "}") != 1) {
          Fail(locale + " " + key + " does not take its duration once: \"" + sentence + "\"");
          continue;
        }
        try {
          // std::format reads only the braces: UTF-8 bytes stand in for the
          // wide text MRT hands the app
          const std::string duration = "8 hours";
          (void)std::vformat(sentence, std::make_format_args(duration));
        } catch (const std::format_error& error) {
          Fail(locale + " " + key + ": " + error.what());
        }
      }
      if (ReswValue(resw, clock::kDualBootKey).empty()) Fail(locale + " has no dual boot line");
    }
    if (locales < 30) Fail(std::format("only {} locale catalogs", locales));
  }

  // ---- the wiring -------------------------------------------------------------
  const std::string src = appDir + "/src/";
  const std::string connect = ReadFile(src + "App/ConnectPage.cpp");
  const std::string window = ReadFile(src + "App/MainWindow.xaml.cpp");
  const std::string windowHeader = ReadFile(src + "App/MainWindow.xaml.h");
  const std::string xaml = ReadFile(src + "App/MainWindow.xaml");
  const std::string sdkHost = ReadFile(src + "App/SdkHost.cpp");
  const std::string format = ReadFile(src + "Common/DeviceClockFormat.cpp");
  const std::string selftest = ReadFile(src + "Service/SelfTest.cpp");

  Case("the connect page asks the sdk on every snapshot, and the window decides");
  for (const char* line :
       {"w_.NoteDeviceClock({",
        ".turned = urnet::deviceClockWrongOnStall(previousStallReason, windowStallReason_),",
        ".diagnosis = urnet::deviceClockWrongOnStall(\"\", windowStallReason_),",
        ".clockWrong = stats.deviceClockWrong,", ".skewMillis = stats.deviceClockSkewMillis,"}) {
    if (!Contains(connect, line)) Fail(std::string("ConnectPage does not say ") + line);
  }
  if (Count(connect, "ShowCantReachPrompt(") != 1 ||
      !Contains(connect, "if (urnet::cantReachOnStall(previousStallReason, windowStallReason_)) {\n"
                         "    w_.ShowCantReachPrompt(/*byDiagnosis=*/true);")) {
    Fail("the connect page raises the can't-reach prompt by anything but the sdk's CantReachOnStall");
  }
  if (Contains(connect, "OpenConnectionRegion")) Fail("the connect page opens the region picker");

  Case("SdkHost reads the measure with the stall reason, and both clamps clear it");
  if (!Contains(sdkHost, "s.deviceClockWrong = ws->DeviceClockWrong;") ||
      !Contains(sdkHost, "s.deviceClockSkewMillis = ws->DeviceClockSkewMillis;")) {
    Fail("SdkHost does not read WindowStatus's device clock fields");
  }
  if (Count(sdkHost, "s.deviceClockWrong = false;") != 2 || Count(sdkHost, "s.deviceClockSkewMillis = 0;") != 2) {
    Fail("the rpc-only and service-down clamps do not both clear the device clock");
  }

  Case("the prompt takes the can't-reach prompt's place, and keeps it");
  if (!Contains(window, "const urnw::device_clock::Shown shown = deviceClockNotice_.Note(snapshot);")) {
    Fail("the window does not decide by the notice");
  }
  if (!Contains(window, "if (regionPromptShowsClock_ && bar.IsOpen()) return;")) {
    Fail("a can't-reach failure replaces the clock message");
  }
  if (!Contains(window, "if (auto action = bar.ActionButton()) action.Visibility(Visibility::Collapsed);") ||
      !Contains(window, "bar.ActionButton().Visibility(Visibility::Visible);")) {
    Fail("the region picker's action shows with the clock message, or stays hidden after it");
  }
  if (!Contains(window, "if (regionPromptEnd_.NoteConnection(connected, platformUnreachable) && "
                        "!regionPromptShowsClock_) {")) {
    Fail("the can't-reach prompt's end closes the clock message");
  }
  if (!Contains(window, "self->deviceClockNotice_.Closed();")) Fail("a close by the user is not kept");
  if (!Contains(xaml, "x:Name=\"DeviceClockNotice\"") ||
      !Contains(xaml, "<InfoBar x:Name=\"DeviceClockNotice\" IsOpen=\"False\" IsClosable=\"False\"\n"
                      "                                         Visibility=\"Collapsed\"\n"
                      "                                         Margin=\"12,8\" Severity=\"Informational\" />")) {
    Fail("no quieter banner on the connect page");
  }
  if (!Contains(windowHeader, "void NoteDeviceClock(urnw::device_clock::Snapshot const& snapshot);")) {
    Fail("MainWindow does not declare NoteDeviceClock");
  }

  Case("the words: Windows' formatter in the UI language, and the store's sentences");
  if (!Contains(window, "const std::string language = urnw::PrimaryLanguage();") ||
      !Contains(window, "urnw::device_clock::FormatSkew(skewMillis, language);") ||
      !Contains(window, "urnw::device_clock::MessageFor(")) {
    Fail("the message is not worded by FormatSkew in the UI language and MessageFor");
  }
  for (const char* part : {"LoadLibraryExW(L\"icu.dll\", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)",
                           "\"unumf_openForSkeletonAndLocale\"", "unit-width-full-name",
                           "\"ulistfmt_openForType\"", "kListTypeUnits, kListWidthWide",
                           "::StrFromTimeIntervalW(", "::GetDurationFormatEx("}) {
    if (!Contains(format, part)) Fail(std::string("DeviceClockFormat.cpp does not use ") + part);
  }

  Case("ICU words the two largest units, years and months among them");
  if (!Contains(format, "const Measures measures = LargestTwo(PartsOf(skewMillis, nowMillis));")) {
    Fail("DeviceClockFormat.cpp does not word LargestTwo's measures");
  }
  for (const char* unit : {"year", "month", "day", "hour", "minute"}) {
    const std::string skeleton = std::string("L\"measure-unit/duration-") + unit + " unit-width-full-name\"";
    if (Count(format, skeleton) != 1) Fail("DeviceClockFormat.cpp has no one skeleton for the " + std::string(unit));
  }
  if (!Contains(format, "return FormatSkew(skewMillis, language, NowMillis());") ||
      !Contains(format, "std::chrono::system_clock::now()")) {
    Fail("FormatSkew does not count the years and months from this device's clock");
  }

  Case("tapping the message opens the date and time settings");
  if (std::wstring(clock::kSettingsUri) != L"ms-settings:dateandtime") Fail("the wrong settings page");
  if (!Contains(window, "winrt::Windows::Foundation::Uri(urnw::device_clock::kSettingsUri)") ||
      Count(window, "self->OpenDateTimeSettings();") != 2 ||
      !Contains(window, "wire(RegionPromptBar(), /*prompt=*/true);") ||
      !Contains(window, "wire(DeviceClockNotice(), /*prompt=*/false);")) {
    Fail("the prompt and the banner do not both open the settings on a tap and on Enter or Space");
  }

  Case("the projects build the sources, and the selftest runs the section");
  if (!Contains(ReadFile(src + "Common/Common.vcxproj"), "<ClCompile Include=\"DeviceClockFormat.cpp\" />") ||
      !Contains(ReadFile(src + "Common/Common.vcxproj"), "<ClInclude Include=\"DeviceClock.h\" />") ||
      !Contains(ReadFile(src + "App/App.vcxproj"), "<ClInclude Include=\"DeviceClockMessage.h\" />")) {
    Fail("a project does not list the device clock sources");
  }
  if (!Contains(selftest, "  TestDeviceClock();\n")) Fail("the selftest does not run TestDeviceClock");

  std::cout << gCases << " cases, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
