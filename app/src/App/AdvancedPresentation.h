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
//   * a speed check row's status while its test runs: waiting, testing
//     latency, testing speed or no answer, and none once it is done; and its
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

// The words a speed check row shows under its provider while its test runs
// (owner, 2026-12-07: "status updates in real time as the checks are
// running"), and none once the test is done, when the row shows its latency
// and speed. A state this build does not know reads as waiting.
inline std::optional<std::string_view> SpeedStatusFor(std::string_view state) {
  if (state == kSpeedDone) return std::nullopt;
  if (state == kSpeedTestingLatency) return std::string_view{"advanced_speed_testing_latency"};
  if (state == kSpeedTestingSpeed) return std::string_view{"advanced_speed_testing_speed"};
  if (state == kSpeedNoAnswer) return std::string_view{"advanced_speed_no_answer"};
  return std::string_view{"advanced_speed_waiting"};
}

// The words under a speed check row's provider: "No answer" for a provider
// that gave none, and once its test is done "Slow" for a slow provider, in
// both themes (the light theme review: amber figures alone are 1.9 to 3.1:1
// against the ink); none otherwise. A row being tested or waiting says so in
// its latency and speed slots instead (MetricSlot).
inline std::optional<std::string_view> SpeedLineFor(std::string_view state, bool slow) {
  if (state == kSpeedNoAnswer) return std::string_view{"advanced_speed_no_answer"};
  if (state == kSpeedDone && slow) return std::string_view{"advanced_speed_slow"};
  return std::nullopt;
}

// A speed check row's latency or speed slot (owner, 2026-12-07: "a progress
// spinner next to latency and speed to show progress of the test ... the same
// idea as app download indicators in the app stores"):
enum class MetricSlot {
  Value,      // the figure, measured
  Queued,     // an indeterminate ring: the test runs and has not reached it
  Measuring,  // a determinate ring, the metric's progress from 0 to 1
  None,       // a dash: never measured, and no test running
};

namespace detail {
// a state the row is in before its latency: waiting, or one this build does
// not know
inline bool BeforeLatency(std::string_view state) {
  return state != kSpeedTestingLatency && state != kSpeedTestingSpeed && state != kSpeedDone &&
         state != kSpeedNoAnswer;
}
}  // namespace detail

inline MetricSlot LatencySlotFor(std::string_view state, bool hasLatency, bool running) {
  if (hasLatency) return MetricSlot::Value;
  if (state == kSpeedTestingLatency) return MetricSlot::Measuring;
  if (running && detail::BeforeLatency(state)) return MetricSlot::Queued;
  return MetricSlot::None;
}

inline MetricSlot SpeedSlotFor(std::string_view state, bool hasSpeed, bool running) {
  if (hasSpeed) return MetricSlot::Value;
  if (state == kSpeedTestingSpeed) return MetricSlot::Measuring;
  if (running && (detail::BeforeLatency(state) || state == kSpeedTestingLatency)) return MetricSlot::Queued;
  return MetricSlot::None;
}

// The ring's accessible name: the waiting words for a queued slot, the
// testing words for a measuring one (its percentage is the ring's value);
// none for a slot without a ring.
inline std::optional<std::string_view> SlotNameKey(MetricSlot slot, bool latency) {
  if (slot == MetricSlot::Queued) return std::string_view{"advanced_speed_waiting"};
  if (slot == MetricSlot::Measuring) {
    return std::string_view{latency ? "advanced_speed_testing_latency" : "advanced_speed_testing_speed"};
  }
  return std::nullopt;
}

// a measuring slot's progress as a whole percentage, 0 to 100
inline int ProgressPercent(double progress) {
  if (!(progress > 0)) return 0;
  return static_cast<int>(std::lround(std::min(progress, 1.0) * 100.0));
}

// the dash a slot shows that was never measured, with no test running (UTF-8)
inline constexpr std::string_view kNotMeasured = "\xE2\x80\x94";

// A row's latency and speed progress (sdk ProviderSpeedResult.LatencyProgress
// and SpeedProgress, 0 to 1), or none from an sdk that does not give them.
template <typename Result>
double LatencyProgressOf(Result const& result) {
  if constexpr (requires(Result const& r) { r.LatencyProgress; }) {
    return static_cast<double>(result.LatencyProgress);
  } else {
    return 0.0;
  }
}

template <typename Result>
double SpeedProgressOf(Result const& result) {
  if constexpr (requires(Result const& r) { r.SpeedProgress; }) {
    return static_cast<double>(result.SpeedProgress);
  } else {
    return 0.0;
  }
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
