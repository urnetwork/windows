// The Advanced row's and editor's words (owner, 2026-12-07; the mocks
// Drawer.dc.html and AdvancedEditor.dc.html). The settings, their summary, the
// exit filter status and the speed check's rows are all the sdk's, the editor's
// from its AdvancedSettingsViewController (sdk 9f44b02a), which also decides
// each row's indicator and tone and the speed check's button; this only says
// which store key shows each and with what numbers, and nothing here decides.
//
//   * a chip per summary item, in the sdk's (the editor's) order: providers
//     "{min}–{max} providers", or "{count} providers" when the two are one
//     number; "Residential only"; "Unique IP"; "Carrier: {carrier}"; "{count}
//     regions excluded"; "Fixed IP backup"; "Nearby locations off";
//     "Post-quantum off". A kind this build does not know shows nothing.
//   * the exit filter status's line: upgrade_required is the Pro line (with
//     the Get Pro flow beside it), no_residential_supply, no_location_supply,
//     no_unique_supply and unique_rate_limited their own, and
//     carrier_unsupported the carrier's note; "" and anything else nothing. The
//     editor shows no_location_supply under its nearby locations switch and
//     carrier_unsupported at the carrier. The device names one status, a
//     Unique IP one first (sdk e51de52c): nothing here ranks them.
//   * a speed check row (owner, 2026-12-08), one component: its metrics line,
//     "42 ms · 24 Mbps", a value not measured yet "—" with its unit, Slow
//     after a slow one's values, No answer in their place, in the text role
//     of the sdk's tone; its ring as the sdk's indicator says, and the ring's
//     words; and its accessible name. The sdk gives the latency in whole
//     milliseconds and the speed in whole Mbps.
//   * the speed check's button, as the sdk's button value says.
//   * the line under New address, as the sdk's note says: what the button
//     needs, what it is doing, or what the last change came to.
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
inline constexpr std::string_view kKindNearbyLocationsOff = "nearby_locations_off";
inline constexpr std::string_view kKindPostQuantumOff = "post_quantum_off";

// the exit filter statuses (sdk ExitFilterStatus*)
inline constexpr std::string_view kStatusNone = "";
inline constexpr std::string_view kStatusUpgradeRequired = "upgrade_required";
inline constexpr std::string_view kStatusNoResidentialSupply = "no_residential_supply";
inline constexpr std::string_view kStatusNoLocationSupply = "no_location_supply";
inline constexpr std::string_view kStatusCarrierUnsupported = "carrier_unsupported";
inline constexpr std::string_view kStatusNoUniqueSupply = "no_unique_supply";
inline constexpr std::string_view kStatusUniqueRateLimited = "unique_rate_limited";

// a speed check row's states (sdk ProviderSpeedState*)
inline constexpr std::string_view kSpeedWaiting = "waiting";
inline constexpr std::string_view kSpeedTestingLatency = "testing_latency";
inline constexpr std::string_view kSpeedTestingSpeed = "testing_speed";
inline constexpr std::string_view kSpeedDone = "done";
inline constexpr std::string_view kSpeedNoAnswer = "no_answer";

// a speed check row's indicator (sdk ProviderSpeedIndicator*)
inline constexpr std::string_view kIndicatorNone = "none";
inline constexpr std::string_view kIndicatorRing = "ring";
inline constexpr std::string_view kIndicatorSpinner = "spinner";
inline constexpr std::string_view kIndicatorDash = "dash";

// a speed check row's tone (sdk ProviderSpeedTone*)
inline constexpr std::string_view kToneNormal = "normal";
inline constexpr std::string_view kToneFaint = "faint";
inline constexpr std::string_view kToneWarning = "warning";

// why a row of the editor is greyed (sdk AdvancedRowReason*)
inline constexpr std::string_view kReasonNone = "";
inline constexpr std::string_view kReasonUniqueIp = "unique_ip";
inline constexpr std::string_view kReasonFixedIpOff = "fixed_ip_off";

// the note under New address (sdk AdvancedNewAddressNote*)
inline constexpr std::string_view kNewAddressNone = "";
inline constexpr std::string_view kNewAddressNotConnected = "not_connected";
inline constexpr std::string_view kNewAddressChanging = "changing";
inline constexpr std::string_view kNewAddressChanged = "changed";
inline constexpr std::string_view kNewAddressRateLimited = "rate_limited";
inline constexpr std::string_view kNewAddressNoSupply = "no_supply";
inline constexpr std::string_view kNewAddressUnconfirmed = "unconfirmed";
inline constexpr std::string_view kNewAddressFailed = "failed";

// the speed check's button (sdk ProviderSpeedButton*)
inline constexpr std::string_view kButtonTest = "test";
inline constexpr std::string_view kButtonStop = "stop";
inline constexpr std::string_view kButtonDisabled = "disabled";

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
  } else if (item.kind == kKindNearbyLocationsOff) {
    chip.key = "advanced_chip_nearby_locations_off";
  } else if (item.kind == kKindPostQuantumOff) {
    chip.key = "advanced_chip_post_quantum_off";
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
  } else if (status == kStatusNoLocationSupply) {
    line.key = "advanced_no_location_supply";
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
// be a way to stop testing."), as the sdk's button value says: Test; Stop
// testing while a test runs, in the secondary style; Test, off, with nothing
// to test. A value this build does not know is that off Test.
struct SpeedTestButton {
  std::string_view key;
  bool enabled = false;
  // a click stops the test, and the button takes the secondary style
  bool stops = false;
};

inline SpeedTestButton SpeedTestButtonFor(std::string_view button) {
  if (button == kButtonStop) return SpeedTestButton{"advanced_speed_stop", true, true};
  if (button == kButtonTest) return SpeedTestButton{"advanced_test_providers", true, false};
  return SpeedTestButton{"advanced_test_providers", false, false};
}

// The line under the New address button, and whether it is in the exit filter
// status's amber: a change that did not happen is, a state is not. None for no
// note, or for one this build does not know.
struct NewAddressLine {
  std::string_view key;
  bool warning = false;
};

inline std::optional<NewAddressLine> NewAddressLineFor(std::string_view note) {
  if (note == kNewAddressNotConnected) return NewAddressLine{"advanced_new_address_not_connected", false};
  if (note == kNewAddressChanging) return NewAddressLine{"advanced_new_address_changing", false};
  if (note == kNewAddressChanged) return NewAddressLine{"advanced_new_address_changed", false};
  if (note == kNewAddressUnconfirmed) return NewAddressLine{"advanced_new_address_unconfirmed", false};
  if (note == kNewAddressRateLimited) return NewAddressLine{"advanced_new_address_rate_limited", true};
  if (note == kNewAddressNoSupply) return NewAddressLine{"advanced_new_address_no_supply", true};
  if (note == kNewAddressFailed) return NewAddressLine{"advanced_new_address_failed", true};
  return std::nullopt;
}

// The note under a greyed row, by the reason the sdk gives for greying it
// (AdvancedRowReason*): Unique IP's words, which win; Fixed IP's for the
// backup row while Fixed IP is off. None for a row that picks, or for a reason
// this build does not know.
inline std::optional<std::string_view> RowReasonKey(std::string_view reason) {
  if (reason == kReasonUniqueIp) return std::string_view{"advanced_unused_with_unique_ip"};
  if (reason == kReasonFixedIpOff) return std::string_view{"advanced_works_with_fixed_ip_on"};
  return std::nullopt;
}

// The one note under the Fixed IP backup row (owner, 2026-12-08): the reason
// it is greyed, or while it picks the section's own note ("Used only if the
// fixed exit goes offline. ..."). The row's own state, greyed or not, is the
// sdk's (FixedIpBackupEnabled).
inline std::string_view BackupNoteKey(std::string_view reason) {
  return RowReasonKey(reason).value_or("advanced_fixed_ip_backup_note");
}

// A speed check row (owner, 2026-12-08: "the latency and speed should be
// combined into a single component with a single progress spinner ... the
// spinner should be aligned to the right side of the row. i want a clean and
// thoughtful complete layout for both values"): the place on its first line,
// one metrics line under it, "42 ms · 24 Mbps", and at the row's right
// edge one indicator, its box kept when it is empty.

// The metrics line's text role, as the sdk's tone says: the secondary text;
// the faint text; the warning text. A tone this build does not know is the
// secondary text.
enum class SpeedTone { Secondary, Faint, Warning };

inline SpeedTone SpeedToneFor(std::string_view tone) {
  if (tone == kToneWarning) return SpeedTone::Warning;
  if (tone == kToneFaint) return SpeedTone::Faint;
  return SpeedTone::Secondary;
}

// The metrics line: both values with their units, "—" in place of the
// figure of one not measured yet; "Speed test not supported" in place of a
// legacy provider's speed (owner, 2026-12-09: "show them as speed test not
// supported"), after its latency; " · Slow" after them once the test is done
// with the provider slow; "No answer" alone in their place.
struct SpeedRowLine {
  // the values not measured yet, each read as "—" with its unit
  bool latencyPending = false;
  bool speedPending = false;
  // the words in place of the speed: a legacy provider's
  std::optional<std::string_view> speedKey;
  // the line's word: Slow after the values, or No answer in their place
  // (wordOnly)
  std::optional<std::string_view> wordKey;
  bool wordOnly = false;
  SpeedTone tone = SpeedTone::Secondary;
};

inline SpeedRowLine SpeedRowLineFor(std::string_view state, bool hasLatency, bool hasSpeed, bool slow, bool legacy,
                                    std::string_view tone) {
  SpeedRowLine line;
  line.tone = SpeedToneFor(tone);
  if (state == kSpeedNoAnswer) {
    line.wordKey = std::string_view{"advanced_speed_no_answer"};
    line.wordOnly = true;
    return line;
  }
  line.latencyPending = !hasLatency;
  if (legacy) {
    line.speedKey = std::string_view{"advanced_speed_not_supported"};
  } else {
    line.speedPending = !hasSpeed;
  }
  if (state == kSpeedDone && slow) line.wordKey = std::string_view{"advanced_speed_slow"};
  return line;
}

// The row's indicator, as the sdk's says: a ring filling with the measured
// metric's progress; a spinner while the row waits in a running test with a
// value to come; a dash while a test runs that the row is not in; else
// nothing. A value this build does not know is nothing.
enum class SpeedIndicator { None, Ring, Spinner, Dash };

inline SpeedIndicator SpeedIndicatorFor(std::string_view indicator) {
  if (indicator == kIndicatorRing) return SpeedIndicator::Ring;
  if (indicator == kIndicatorSpinner) return SpeedIndicator::Spinner;
  if (indicator == kIndicatorDash) return SpeedIndicator::Dash;
  return SpeedIndicator::None;
}

// The indicator's words, its accessible name and the end of the row's: the
// ring's are the measurement it fills with, latency then speed, by the row's
// state; the spinner's waiting; none for the dash and for nothing.
inline std::optional<std::string_view> SpeedIndicatorKey(SpeedIndicator indicator, std::string_view state) {
  switch (indicator) {
    case SpeedIndicator::Ring:
      return state == kSpeedTestingSpeed ? std::string_view{"advanced_speed_testing_speed"}
                                         : std::string_view{"advanced_speed_testing_latency"};
    case SpeedIndicator::Spinner:
      return std::string_view{"advanced_speed_waiting"};
    case SpeedIndicator::Dash:
    case SpeedIndicator::None:
      break;
  }
  return std::nullopt;
}

// the ring's progress (the sdk's IndicatorProgress, 0 to 1) as a whole
// percentage, 0 to 100: display only
inline int ProgressPercent(double progress) {
  if (!(progress > 0)) return 0;
  return static_cast<int>(std::lround(std::min(progress, 1.0) * 100.0));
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

}  // namespace urnw::advanced
