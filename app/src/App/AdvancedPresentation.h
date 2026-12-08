// The Advanced row's and editor's words (owner, 2026-12-07; the mocks
// Drawer.dc.html and AdvancedEditor.dc.html). The settings, their summary, the
// exit filter status and the speed check's rows are all the sdk's; this only
// says which store key shows each and with what numbers.
//
//   * a chip per summary item, in the sdk's (the editor's) order: providers
//     "{min}–{max} providers", or "{count} providers" when the two are one
//     number; "Residential only"; "Unique IP"; "Carrier: {carrier}"; "{count}
//     regions excluded"; "Fixed IP backup". A kind this build does not know
//     shows nothing.
//   * the exit filter status's line: upgrade_required is the Pro line (with
//     the Get Pro flow beside it), no_residential_supply, no_unique_supply and
//     unique_rate_limited their own, and carrier_unsupported the carrier's
//     note; "" and anything else nothing. The device names one status, a
//     Unique IP one first (sdk e51de52c): nothing here ranks them.
//   * a speed check row (owner, 2026-12-08), one component: its metrics line,
//     "42 ms · 24 Mbps", a value not measured yet "—" with its unit, Slow
//     after a slow one's values, No answer in their place, and the line's
//     text role; its one ring, filling with the metric being measured or
//     spinning while a value is still to come; and its accessible name. Its
//     latency in whole milliseconds and its speed in whole Mbps (bytes per
//     second × 8 / 1e6), a speed under one Mbps as one, as they come in.
//
// WinRT-free, so tools/advanced-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace urnw::advanced {

// the summary's kinds (sdk AdvancedSummaryKind*)
inline constexpr std::string_view kKindProviders = "providers";
inline constexpr std::string_view kKindResidentialOnly = "residential_only";
inline constexpr std::string_view kKindUniqueIp = "unique_ip";
inline constexpr std::string_view kKindCarrier = "carrier";
inline constexpr std::string_view kKindExcludedLocations = "excluded_locations";
inline constexpr std::string_view kKindFixedIpBackup = "fixed_ip_backup";

// the exit filter statuses (sdk ExitFilterStatus*)
inline constexpr std::string_view kStatusNone = "";
inline constexpr std::string_view kStatusUpgradeRequired = "upgrade_required";
inline constexpr std::string_view kStatusNoResidentialSupply = "no_residential_supply";
inline constexpr std::string_view kStatusCarrierUnsupported = "carrier_unsupported";
inline constexpr std::string_view kStatusNoUniqueSupply = "no_unique_supply";
inline constexpr std::string_view kStatusUniqueRateLimited = "unique_rate_limited";

// a speed check row's states (sdk ProviderSpeedState*)
inline constexpr std::string_view kSpeedWaiting = "waiting";
inline constexpr std::string_view kSpeedTestingLatency = "testing_latency";
inline constexpr std::string_view kSpeedTestingSpeed = "testing_speed";
inline constexpr std::string_view kSpeedDone = "done";
inline constexpr std::string_view kSpeedNoAnswer = "no_answer";

// One summary item, as the sdk gives it (urnet::AdvancedSummaryItem).
struct SummaryItem {
  std::string kind;
  int64_t minProviders = 0;
  int64_t maxProviders = 0;
  int64_t count = 0;
  std::string carrierName;
};

// How a chip's words are made from its store key.
enum class ChipForm {
  Plain,     // the key as it is
  Range,     // the key with {min} and {max}
  Count,     // a plural key with {count}
  Carrier,   // the key with {carrier}
};

struct Chip {
  std::string_view key;
  ChipForm form = ChipForm::Plain;
  int64_t first = 0;   // {min} or {count}
  int64_t second = 0;  // {max}
  std::string text;    // {carrier}
};

inline std::optional<Chip> ChipFor(SummaryItem const& item) {
  Chip chip;
  if (item.kind == kKindProviders) {
    if (item.minProviders == item.maxProviders) {
      chip.key = "widget_provider_count";
      chip.form = ChipForm::Count;
      chip.first = item.maxProviders;
    } else {
      chip.key = "advanced_chip_providers";
      chip.form = ChipForm::Range;
      chip.first = item.minProviders;
      chip.second = item.maxProviders;
    }
  } else if (item.kind == kKindResidentialOnly) {
    chip.key = "advanced_chip_residential_only";
  } else if (item.kind == kKindUniqueIp) {
    chip.key = "advanced_unique_ip";
  } else if (item.kind == kKindCarrier) {
    chip.key = "advanced_chip_carrier";
    chip.form = ChipForm::Carrier;
    chip.text = item.carrierName;
  } else if (item.kind == kKindExcludedLocations) {
    chip.key = "advanced_chip_excluded_locations";
    chip.form = ChipForm::Count;
    chip.first = item.count;
  } else if (item.kind == kKindFixedIpBackup) {
    chip.key = "advanced_fixed_ip_backup";
  } else {
    return std::nullopt;
  }
  return chip;
}

// The line the exit filter status puts under the Advanced row and in the
// editor, and whether it offers the Get Pro flow beside it.
struct StatusLine {
  std::string_view key;
  bool getPro = false;
};

inline std::optional<StatusLine> StatusLineFor(std::string_view status) {
  StatusLine line;
  if (status == kStatusUpgradeRequired) {
    line.key = "advanced_residential_requires_pro";
    line.getPro = true;
  } else if (status == kStatusNoResidentialSupply) {
    line.key = "advanced_no_residential_supply";
  } else if (status == kStatusCarrierUnsupported) {
    line.key = "advanced_carrier_note";
  } else if (status == kStatusNoUniqueSupply) {
    line.key = "advanced_no_unique_supply";
  } else if (status == kStatusUniqueRateLimited) {
    line.key = "advanced_unique_rate_limited";
  } else {
    return std::nullopt;
  }
  return line;
}

// The speed check's button (owner, 2026-12-08: ""speed check" testing button
// needs to turn into a "stop testing" when testing is running. There needs to
// be a way to stop testing."): Test while no test runs, on with providers
// to test; while one runs Stop testing, in the secondary style, always on, so
// a test can always be stopped.
struct SpeedTestButton {
  std::string_view key;
  bool enabled = false;
  // a click stops the test, and the button takes the secondary style
  bool stops = false;
};

inline SpeedTestButton SpeedTestButtonFor(bool running, bool listed) {
  if (running) return SpeedTestButton{"advanced_speed_stop", true, true};
  return SpeedTestButton{"advanced_test_providers", listed, false};
}

// The Fixed IP backup's row (owner, 2026-12-08: the section shows in every
// mode, not only with Fixed IP on): on once the settings are read, with Fixed
// IP on and Unique IP off (the sdk sets the backup aside under Unique IP). Off,
// it still shows the backup or None, and the section's note says the backup
// works with Fixed IP on.
inline bool BackupRowEnabled(bool read, bool fixedIp, bool uniqueIp) { return read && fixedIp && !uniqueIp; }

// A speed check row (owner, 2026-12-08: "the latency and speed should be
// combined into a single component with a single progress spinner ... the
// spinner should be aligned to the right side of the row. i want a clean and
// thoughtful complete layout for both values"): the place on its first line,
// one metrics line under it, "42 ms · 24 Mbps", and at the row's right
// edge one ring, its box kept when it is empty. A state this build does not
// know reads as waiting.

// The metrics line's text role: the secondary text; the faint text for a row
// never tested while no test runs; the warning text for Slow and No answer.
enum class SpeedTone { Secondary, Faint, Warning };

// The metrics line: both values with their units, "—" in place of the
// figure of one not measured yet; " · Slow" after them once the test is
// done with the provider slow; "No answer" alone in their place.
struct SpeedRowLine {
  // the values not measured yet, each read as "—" with its unit
  bool latencyPending = false;
  bool speedPending = false;
  // the line's word: Slow after the values, or No answer in their place
  // (wordOnly)
  std::optional<std::string_view> wordKey;
  bool wordOnly = false;
  SpeedTone tone = SpeedTone::Secondary;
};

inline SpeedRowLine SpeedRowLineFor(std::string_view state, bool hasLatency, bool hasSpeed, bool slow,
                                    bool running) {
  SpeedRowLine line;
  if (state == kSpeedNoAnswer) {
    line.wordKey = std::string_view{"advanced_speed_no_answer"};
    line.wordOnly = true;
    line.tone = SpeedTone::Warning;
    return line;
  }
  line.latencyPending = !hasLatency;
  line.speedPending = !hasSpeed;
  if (state == kSpeedDone && slow) {
    line.wordKey = std::string_view{"advanced_speed_slow"};
    line.tone = SpeedTone::Warning;
  } else if (!hasLatency && !hasSpeed && !running) {
    line.tone = SpeedTone::Faint;
  }
  return line;
}

// The row's one ring: filling with the progress of the metric being measured;
// spinning while the test runs and the row has a value still to come but
// nothing being measured; empty otherwise.
enum class SpeedIndicator { None, Indeterminate, Latency, Speed };

inline SpeedIndicator SpeedIndicatorFor(std::string_view state, bool hasLatency, bool hasSpeed, bool running) {
  if (state == kSpeedTestingLatency) return SpeedIndicator::Latency;
  if (state == kSpeedTestingSpeed) return SpeedIndicator::Speed;
  // a row done, or one that gave no answer, has nothing still to come
  const bool toCome = state != kSpeedDone && state != kSpeedNoAnswer && (!hasLatency || !hasSpeed);
  return running && toCome ? SpeedIndicator::Indeterminate : SpeedIndicator::None;
}

// The ring's words, its accessible name and the end of the row's: being
// tested while it fills, waiting while it spins; none while it is empty.
inline std::optional<std::string_view> SpeedIndicatorKey(SpeedIndicator indicator) {
  switch (indicator) {
    case SpeedIndicator::Latency:
      return std::string_view{"advanced_speed_testing_latency"};
    case SpeedIndicator::Speed:
      return std::string_view{"advanced_speed_testing_speed"};
    case SpeedIndicator::Indeterminate:
      return std::string_view{"advanced_speed_waiting"};
    case SpeedIndicator::None:
      break;
  }
  return std::nullopt;
}

// a measured metric's progress (sdk ProviderSpeedResult.LatencyProgress or
// SpeedProgress, 0 to 1, only rising) as a whole percentage, 0 to 100
inline int ProgressPercent(double progress) {
  if (!(progress > 0)) return 0;
  return static_cast<int>(std::lround(std::min(progress, 1.0) * 100.0));
}

// The filling ring's value, 0 to 100: the progress of the metric it measures.
inline int SpeedIndicatorPercent(SpeedIndicator indicator, double latencyProgress, double speedProgress) {
  if (indicator == SpeedIndicator::Latency) return ProgressPercent(latencyProgress);
  if (indicator == SpeedIndicator::Speed) return ProgressPercent(speedProgress);
  return 0;
}

// the figure of a value not measured yet, its unit kept: "— ms"
inline constexpr std::wstring_view kNotMeasured = L"\u2014";
// between the metrics line's parts
inline constexpr std::wstring_view kLineSeparator = L" \u00B7 ";
// between the parts of the row's accessible name
inline constexpr std::wstring_view kNameSeparator = L", ";

// The metrics line from its parts as the store formats them: the latency's and
// the speed's figures with their units ("42 ms", "— Mbps") and the line's
// word, "42 ms · 24 Mbps · Slow"; the word alone in place of the
// values.
inline std::wstring SpeedLineText(SpeedRowLine const& line, std::wstring_view latency, std::wstring_view speed,
                                  std::wstring_view word) {
  if (line.wordOnly) return std::wstring{word};
  std::wstring text{latency};
  text += kLineSeparator;
  text += speed;
  if (line.wordKey) {
    text += kLineSeparator;
    text += word;
  }
  return text;
}

// The row's accessible name ("row reads place then values or state"): the
// place, each measured value, then the state's words: the line's word (No
// answer in place of the values, Slow after them) or else the ring's (being
// tested, waiting). A pending value's dash is never read.
inline std::wstring SpeedRowName(std::wstring_view place, SpeedRowLine const& line, std::wstring_view latency,
                                 std::wstring_view speed, std::wstring_view word, std::wstring_view ringWords) {
  std::wstring name{place};
  const auto add = [&name](std::wstring_view part) {
    if (part.empty()) return;
    name += kNameSeparator;
    name += part;
  };
  if (!line.wordOnly) {
    if (!line.latencyPending) add(latency);
    if (!line.speedPending) add(speed);
  }
  add(line.wordKey ? word : ringWords);
  return name;
}

// whole milliseconds, for dns_lookup_latency's {ms}
inline int64_t LatencyMillis(double millis) {
  if (!(millis > 0)) return 0;
  return static_cast<int64_t>(std::llround(millis));
}

// whole Mbps, for provide_share_speed_mbps's {count}: a speed under one Mbps
// reads as one rather than as none
inline int64_t SpeedMbps(int64_t bytesPerSecond) {
  if (bytesPerSecond <= 0) return 0;
  const int64_t mbps = static_cast<int64_t>(std::llround(static_cast<double>(bytesPerSecond) * 8.0 / 1e6));
  return mbps < 1 ? 1 : mbps;
}

}  // namespace urnw::advanced
