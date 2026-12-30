// Executable spec for the Advanced row's and editor's words
// (App/AdvancedPresentation.h; owner, 2026-12-07): a chip per summary item,
// the exit filter status's line, and a speed check row: its metrics line, its
// one ring and its accessible name (owner, 2026-12-08).
//
//   c++ -std=c++20 -I ../src/App advanced-tests.cpp -o /tmp/advanced-tests && /tmp/advanced-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>

#include "AdvancedPresentation.h"

using urnw::advanced::BackupNoteKey;
using urnw::advanced::Chip;
using urnw::advanced::RowReasonKey;
using urnw::advanced::ChipFor;
using urnw::advanced::ChipForm;
using urnw::advanced::kLineSeparator;
using urnw::advanced::NewAddressLineFor;
using urnw::advanced::kNotMeasured;
using urnw::advanced::ProgressPercent;
using urnw::advanced::SpeedIndicator;
using urnw::advanced::SpeedIndicatorFor;
using urnw::advanced::SpeedIndicatorKey;
using urnw::advanced::SpeedLineText;
using urnw::advanced::SpeedRowLine;
using urnw::advanced::SpeedRowLineFor;
using urnw::advanced::SpeedRowName;
using urnw::advanced::SpeedTestButton;
using urnw::advanced::SpeedTestButtonFor;
using urnw::advanced::SpeedTone;
using urnw::advanced::SpeedToneFor;
using urnw::advanced::StatusLineFor;
using urnw::advanced::SummaryItem;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

// a wide string as UTF-8, for a failure's line
std::string Utf8(std::wstring_view text) {
  std::string out;
  for (wchar_t c : text) {
    const auto u = static_cast<uint32_t>(c);
    if (u < 0x80) {
      out += static_cast<char>(u);
    } else if (u < 0x800) {
      out += static_cast<char>(0xC0 | (u >> 6));
      out += static_cast<char>(0x80 | (u & 0x3F));
    } else {
      out += static_cast<char>(0xE0 | ((u >> 12) & 0x0F));
      out += static_cast<char>(0x80 | ((u >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (u & 0x3F));
    }
  }
  return out;
}

// A speed check row as the sheet draws the sdk's (AdvancedSheet::UpdateSpeedRow:
// its state, values, Slow, tone, indicator and progress), with the English
// store's words: dns_lookup_latency "{} ms", provide_share_speed_mbps
// "{} Mbps", the figures 42 ms and 24 Mbps.
struct ShownRow {
  SpeedRowLine line;
  SpeedIndicator indicator = SpeedIndicator::None;
  int percent = 0;
  std::wstring text;
  std::wstring name;
};

std::wstring English(std::optional<std::string_view> key) {
  if (!key) return {};
  if (*key == "advanced_speed_slow") return L"Slow";
  if (*key == "advanced_speed_no_answer") return L"No answer";
  if (*key == "advanced_speed_not_supported") return L"Speed test not supported";
  if (*key == "advanced_speed_waiting") return L"Waiting";
  if (*key == "advanced_speed_testing_latency") return L"Testing latency\u2026";
  if (*key == "advanced_speed_testing_speed") return L"Testing speed\u2026";
  return L"?" + std::wstring(key->begin(), key->end());
}

ShownRow Shown(std::string_view state, bool hasLatency, bool hasSpeed, bool slow, std::string_view tone,
               std::string_view indicator, double progress = 0, bool legacy = false) {
  ShownRow shown;
  shown.line = SpeedRowLineFor(state, hasLatency, hasSpeed, slow, legacy, tone);
  shown.indicator = SpeedIndicatorFor(indicator);
  shown.percent = ProgressPercent(progress);
  const std::wstring dash{kNotMeasured};
  const std::wstring latency = (shown.line.latencyPending ? dash : std::wstring{L"42"}) + L" ms";
  const std::wstring speed = shown.line.speedKey ? English(shown.line.speedKey)
                                                 : (shown.line.speedPending ? dash : std::wstring{L"24"}) + L" Mbps";
  const std::wstring word = English(shown.line.wordKey);
  const std::wstring ringWords = English(SpeedIndicatorKey(shown.indicator, state));
  shown.text = SpeedLineText(shown.line, latency, speed, word);
  shown.name = SpeedRowName(L"Berlin, Germany", shown.line, latency, speed, word, ringWords);
  return shown;
}

void CheckRow(ShownRow const& shown, std::wstring_view text, SpeedTone tone, SpeedIndicator indicator,
              std::wstring_view name, std::string const& what) {
  Check(shown.text == text, what + ": line '" + Utf8(shown.text) + "', not '" + Utf8(text) + "'");
  Check(shown.line.tone == tone, what + ": the line's text role");
  Check(shown.indicator == indicator, what + ": the ring");
  Check(shown.name == name, what + ": read as '" + Utf8(shown.name) + "', not '" + Utf8(name) + "'");
}

SummaryItem Item(std::string kind) {
  SummaryItem item;
  item.kind = std::move(kind);
  return item;
}

void CheckChip(SummaryItem const& item, std::string_view key, ChipForm form, int64_t first, int64_t second,
               std::string const& text, std::string const& what) {
  const auto chip = ChipFor(item);
  Check(chip.has_value(), what + ": a chip");
  if (!chip) return;
  Check(chip->key == key, what + ": key " + std::string(chip->key));
  Check(chip->form == form, what + ": form");
  Check(chip->first == first, what + ": first " + std::to_string(chip->first));
  Check(chip->second == second, what + ": second " + std::to_string(chip->second));
  Check(chip->text == text, what + ": text '" + chip->text + "'");
}

}  // namespace

int main() {
  // providers: a range, or one count when the fewest and the most agree
  SummaryItem range = Item("providers");
  range.minProviders = 3;
  range.maxProviders = 6;
  CheckChip(range, "advanced_chip_providers", ChipForm::Range, 3, 6, "", "3 to 6 providers");
  SummaryItem one = Item("providers");
  one.minProviders = 4;
  one.maxProviders = 4;
  CheckChip(one, "widget_provider_count", ChipForm::Count, 4, 0, "", "exactly 4 providers");

  CheckChip(Item("residential_only"), "advanced_chip_residential_only", ChipForm::Plain, 0, 0, "", "residential");
  CheckChip(Item("unique_ip"), "advanced_unique_ip", ChipForm::Plain, 0, 0, "", "unique ip");
  SummaryItem carrier = Item("carrier");
  carrier.carrierName = "Example Mobile";
  CheckChip(carrier, "advanced_chip_carrier", ChipForm::Carrier, 0, 0, "Example Mobile", "carrier");
  SummaryItem excluded = Item("excluded_locations");
  excluded.count = 2;
  CheckChip(excluded, "advanced_chip_excluded_locations", ChipForm::Count, 2, 0, "", "2 regions excluded");
  CheckChip(Item("fixed_ip_backup"), "advanced_fixed_ip_backup", ChipForm::Plain, 0, 0, "", "fixed ip backup");
  CheckChip(Item("nearby_locations_off"), "advanced_chip_nearby_locations_off", ChipForm::Plain, 0, 0, "", "nearby locations off");
  CheckChip(Item("post_quantum_off"), "advanced_chip_post_quantum_off", ChipForm::Plain, 0, 0, "", "post-quantum off");
  // a kind this build does not know shows nothing
  Check(!ChipFor(Item("")).has_value(), "no chip for an empty kind");
  Check(!ChipFor(Item("speed_limit")).has_value(), "no chip for an unknown kind");

  // the exit filter status
  const auto pro = StatusLineFor("upgrade_required");
  Check(pro && pro->key == "advanced_residential_requires_pro" && pro->getPro,
        "upgrade_required: the Pro line with Get Pro");
  const auto supply = StatusLineFor("no_residential_supply");
  Check(supply && supply->key == "advanced_no_residential_supply" && !supply->getPro,
        "no_residential_supply: its line, no Get Pro");
  const auto place = StatusLineFor("no_location_supply");
  Check(place && place->key == "advanced_no_location_supply" && !place->getPro,
        "no_location_supply: its line, no Get Pro");
  const auto unsupported = StatusLineFor("carrier_unsupported");
  Check(unsupported && unsupported->key == "advanced_carrier_note" && !unsupported->getPro,
        "carrier_unsupported: the carrier's note");
  const auto unique = StatusLineFor("no_unique_supply");
  Check(unique && unique->key == "advanced_no_unique_supply" && !unique->getPro,
        "no_unique_supply: its line, no Get Pro");
  const auto limited = StatusLineFor("unique_rate_limited");
  Check(limited && limited->key == "advanced_unique_rate_limited" && !limited->getPro,
        "unique_rate_limited: its line, no Get Pro");
  Check(!StatusLineFor("").has_value(), "no status: no line");
  Check(!StatusLineFor("speed_limited").has_value(), "an unknown status: no line");

  // the line under New address, by the sdk's note: a change that did not
  // happen is in amber, a state is not
  const auto checkNewAddress = [](std::string_view note, std::string_view key, bool warning) {
    const auto line = NewAddressLineFor(note);
    Check(line && line->key == key && line->warning == warning, "new address: " + std::string(note));
  };
  checkNewAddress("not_connected", "advanced_new_address_not_connected", false);
  checkNewAddress("changing", "advanced_new_address_changing", false);
  checkNewAddress("changed", "advanced_new_address_changed", false);
  checkNewAddress("unconfirmed", "advanced_new_address_unconfirmed", false);
  checkNewAddress("rate_limited", "advanced_new_address_rate_limited", true);
  checkNewAddress("no_supply", "advanced_new_address_no_supply", true);
  checkNewAddress("failed", "advanced_new_address_failed", true);
  Check(!NewAddressLineFor("").has_value(), "new address: no note, no line");
  Check(!NewAddressLineFor("queued").has_value(), "new address: an unknown note, no line");

  // the speed check's button (owner, 2026-12-08), as the sdk's button value
  // says: Test; Stop testing while a test runs, secondary; Test, off, with
  // nothing to test; a value this build does not know, that off Test
  const SpeedTestButton test = SpeedTestButtonFor("test");
  Check(test.key == "advanced_test_providers" && test.enabled && !test.stops, "test: Test, on");
  const SpeedTestButton stop = SpeedTestButtonFor("stop");
  Check(stop.key == "advanced_speed_stop" && stop.enabled && stop.stops,
        "stop: Stop testing, on, stops the test in the secondary style");
  const SpeedTestButton disabled = SpeedTestButtonFor("disabled");
  Check(disabled.key == "advanced_test_providers" && !disabled.enabled && !disabled.stops,
        "disabled: Test, off");
  const SpeedTestButton unknown = SpeedTestButtonFor("paused");
  Check(unknown.key == "advanced_test_providers" && !unknown.enabled && !unknown.stops,
        "a value this build does not know: Test, off");

  // the note under a greyed row, by the sdk's reason (owner, 2026-12-08):
  // Unique IP's words, which win, or Fixed IP's; none while the row picks
  using Key = std::optional<std::string_view>;
  Check(RowReasonKey("unique_ip") == Key{"advanced_unused_with_unique_ip"}, "greyed by Unique IP: its words");
  Check(RowReasonKey("fixed_ip_off") == Key{"advanced_works_with_fixed_ip_on"},
        "greyed by Fixed IP off: \"Works with Fixed IP on.\"");
  Check(!RowReasonKey("").has_value(), "the row picks: no reason note");
  Check(!RowReasonKey("paused").has_value(), "a reason this build does not know: no note");
  // the backup row's one note: the reason, or while it picks the section's
  Check(BackupNoteKey("unique_ip") == "advanced_unused_with_unique_ip", "the backup greyed by Unique IP: its words");
  Check(BackupNoteKey("fixed_ip_off") == "advanced_works_with_fixed_ip_on",
        "the backup greyed by Fixed IP off: \"Works with Fixed IP on.\"");
  Check(BackupNoteKey("") == "advanced_fixed_ip_backup_note", "the backup row picks: the section's note");
  Check(BackupNoteKey("paused") == "advanced_fixed_ip_backup_note",
        "a reason this build does not know: the section's note");

  // the sdk's tone as a text role
  Check(SpeedToneFor("normal") == SpeedTone::Secondary && SpeedToneFor("faint") == SpeedTone::Faint &&
            SpeedToneFor("warning") == SpeedTone::Warning && SpeedToneFor("loud") == SpeedTone::Secondary,
        "normal, faint and warning are their text roles; a tone this build does not know is the secondary text");
  // the sdk's indicator as drawn
  Check(SpeedIndicatorFor("none") == SpeedIndicator::None && SpeedIndicatorFor("ring") == SpeedIndicator::Ring &&
            SpeedIndicatorFor("spinner") == SpeedIndicator::Spinner &&
            SpeedIndicatorFor("dash") == SpeedIndicator::Dash && SpeedIndicatorFor("glow") == SpeedIndicator::None,
        "none, ring, spinner and dash are drawn as they say; an indicator this build does not know is nothing");

  // A speed check row, one component (owner, 2026-12-08), as the sdk draws it:
  // the place, under it one metrics line, "42 ms · 24 Mbps", in the sdk's
  // tone, and the sdk's indicator at the row's right edge.
  const std::wstring kDashes = L"\u2014 ms \u00B7 \u2014 Mbps";
  Check(std::wstring{kNotMeasured} == L"\u2014" && std::wstring{kLineSeparator} == L" \u00B7 ",
        "a pending figure is an em dash; the line's parts are apart by a middle dot");
  // never tested: the dashes in the faint tone, no indicator; read by its place
  CheckRow(Shown("waiting", false, false, false, "faint", "none"), kDashes, SpeedTone::Faint, SpeedIndicator::None,
           L"Berlin, Germany", "never tested");
  // waiting in a running test: the dashes, the spinner, read as waiting
  CheckRow(Shown("waiting", false, false, false, "normal", "spinner"), kDashes, SpeedTone::Secondary,
           SpeedIndicator::Spinner, L"Berlin, Germany, Waiting", "waiting in a running test");
  // not in the running test: the dash, and no words for it
  CheckRow(Shown("waiting", false, false, false, "faint", "dash"), kDashes, SpeedTone::Faint, SpeedIndicator::Dash,
           L"Berlin, Germany", "not in the running test");
  // its latency being measured: the ring at the sdk's progress, the latency's
  // words
  const ShownRow latency = Shown("testing_latency", false, false, false, "normal", "ring", 0.404);
  CheckRow(latency, kDashes, SpeedTone::Secondary, SpeedIndicator::Ring, L"Berlin, Germany, Testing latency\u2026",
           "testing latency");
  Check(latency.percent == 40, "testing latency: the ring at 40% of the sdk's progress");
  // its speed being measured: the latency in, the speed's dash; the speed's
  // words
  const ShownRow speed = Shown("testing_speed", true, false, false, "normal", "ring", 0.75);
  CheckRow(speed, L"42 ms \u00B7 \u2014 Mbps", SpeedTone::Secondary, SpeedIndicator::Ring,
           L"Berlin, Germany, 42 ms, Testing speed\u2026", "testing speed");
  Check(speed.percent == 75, "testing speed: the ring at 75% of the sdk's progress");
  // done: both values, nothing at the edge
  CheckRow(Shown("done", true, true, false, "normal", "none"), L"42 ms \u00B7 24 Mbps", SpeedTone::Secondary,
           SpeedIndicator::None, L"Berlin, Germany, 42 ms, 24 Mbps", "done");
  // done and slow: the warning tone, Slow after the values
  CheckRow(Shown("done", true, true, true, "warning", "none"), L"42 ms \u00B7 24 Mbps \u00B7 Slow",
           SpeedTone::Warning, SpeedIndicator::None, L"Berlin, Germany, 42 ms, 24 Mbps, Slow", "done and slow");
  // done with no speed: the speed's dash and Slow
  CheckRow(Shown("done", true, false, true, "warning", "none"), L"42 ms \u00B7 \u2014 Mbps \u00B7 Slow",
           SpeedTone::Warning, SpeedIndicator::None, L"Berlin, Germany, 42 ms, Slow", "done with no speed");
  // legacy (owner, 2026-12-09: "show them as speed test not supported"): its
  // latency, then the words in place of its speed, in the warning tone, read
  // the same
  CheckRow(Shown("done", true, false, false, "warning", "none", 0, true), L"42 ms \u00B7 Speed test not supported",
           SpeedTone::Warning, SpeedIndicator::None, L"Berlin, Germany, 42 ms, Speed test not supported", "legacy");
  // Slow only once the test is done
  CheckRow(Shown("testing_speed", true, false, true, "normal", "ring", 0.2), L"42 ms \u00B7 \u2014 Mbps",
           SpeedTone::Secondary, SpeedIndicator::Ring, L"Berlin, Germany, 42 ms, Testing speed\u2026",
           "slow while still being tested");
  // no answer: the words in place of the line, in the warning tone
  CheckRow(Shown("no_answer", false, false, true, "warning", "none"), L"No answer", SpeedTone::Warning,
           SpeedIndicator::None, L"Berlin, Germany, No answer", "no answer");
  CheckRow(Shown("no_answer", true, false, true, "warning", "none"), L"No answer", SpeedTone::Warning,
           SpeedIndicator::None, L"Berlin, Germany, No answer", "no answer after a latency");
  // the indicator's words
  Check(SpeedIndicatorKey(SpeedIndicator::Spinner, "waiting") ==
            std::optional<std::string_view>{"advanced_speed_waiting"},
        "the spinner reads the waiting words");
  Check(SpeedIndicatorKey(SpeedIndicator::Ring, "testing_latency") ==
            std::optional<std::string_view>{"advanced_speed_testing_latency"},
        "the ring measuring the latency reads the testing latency words");
  Check(SpeedIndicatorKey(SpeedIndicator::Ring, "testing_speed") ==
            std::optional<std::string_view>{"advanced_speed_testing_speed"},
        "the ring measuring the speed reads the testing speed words");
  Check(!SpeedIndicatorKey(SpeedIndicator::Dash, "waiting").has_value() &&
            !SpeedIndicatorKey(SpeedIndicator::None, "done").has_value(),
        "the dash and nothing have no words");
  Check(ProgressPercent(0) == 0 && ProgressPercent(0.404) == 40 && ProgressPercent(1) == 100 &&
            ProgressPercent(1.7) == 100 && ProgressPercent(-1) == 0,
        "progress reads as a whole percentage, 0 to 100");

  std::cout << gCases << " cases, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
