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

using urnw::advanced::BackupRowEnabled;
using urnw::advanced::Chip;
using urnw::advanced::ChipFor;
using urnw::advanced::ChipForm;
using urnw::advanced::kLineSeparator;
using urnw::advanced::kNotMeasured;
using urnw::advanced::LatencyMillis;
using urnw::advanced::ProgressPercent;
using urnw::advanced::SpeedIndicator;
using urnw::advanced::SpeedIndicatorFor;
using urnw::advanced::SpeedIndicatorKey;
using urnw::advanced::SpeedIndicatorPercent;
using urnw::advanced::SpeedLineText;
using urnw::advanced::SpeedMbps;
using urnw::advanced::SpeedRowLine;
using urnw::advanced::SpeedRowLineFor;
using urnw::advanced::SpeedRowName;
using urnw::advanced::SpeedTestButton;
using urnw::advanced::SpeedTestButtonFor;
using urnw::advanced::SpeedTone;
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

// A speed check row as the sheet shows it (AdvancedSheet::UpdateSpeedRow), with
// the English store's words: dns_lookup_latency "{} ms",
// provide_share_speed_mbps "{} Mbps", the figures 42 ms and 24 Mbps.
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
  if (*key == "advanced_speed_waiting") return L"Waiting";
  if (*key == "advanced_speed_testing_latency") return L"Testing latency\u2026";
  if (*key == "advanced_speed_testing_speed") return L"Testing speed\u2026";
  return L"?" + std::wstring(key->begin(), key->end());
}

ShownRow Shown(std::string_view state, bool hasLatency, bool hasSpeed, bool slow, bool running,
               double latencyProgress = 0, double speedProgress = 0) {
  ShownRow shown;
  shown.line = SpeedRowLineFor(state, hasLatency, hasSpeed, slow, running);
  shown.indicator = SpeedIndicatorFor(state, hasLatency, hasSpeed, running);
  shown.percent = SpeedIndicatorPercent(shown.indicator, latencyProgress, speedProgress);
  const std::wstring dash{kNotMeasured};
  const std::wstring latency = (shown.line.latencyPending ? dash : std::wstring{L"42"}) + L" ms";
  const std::wstring speed = (shown.line.speedPending ? dash : std::wstring{L"24"}) + L" Mbps";
  const std::wstring word = English(shown.line.wordKey);
  const std::wstring ringWords = English(SpeedIndicatorKey(shown.indicator));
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

  // the speed check's button (owner, 2026-12-08): Test while no test runs, off
  // with nothing to test; Stop testing while one runs, always on, secondary
  const SpeedTestButton idle = SpeedTestButtonFor(false, true);
  Check(idle.key == "advanced_test_providers" && idle.enabled && !idle.stops,
        "no test running, providers listed: Test, on");
  const SpeedTestButton nothing = SpeedTestButtonFor(false, false);
  Check(nothing.key == "advanced_test_providers" && !nothing.enabled && !nothing.stops,
        "no test running, nothing to test: Test, off as before");
  const SpeedTestButton running = SpeedTestButtonFor(true, true);
  Check(running.key == "advanced_speed_stop" && running.enabled && running.stops,
        "a test running: Stop testing, on, stops it in the secondary style");
  const SpeedTestButton emptied = SpeedTestButtonFor(true, false);
  Check(emptied.key == "advanced_speed_stop" && emptied.enabled && emptied.stops,
        "a test running with its list emptied: Stop testing, still on, so it can always be stopped");

  // the Fixed IP backup's row, in every mode (owner, 2026-12-08): on with Fixed
  // IP on and Unique IP off once the settings are read; off otherwise
  Check(BackupRowEnabled(true, true, false), "Fixed IP on, Unique IP off: the backup row is on");
  Check(!BackupRowEnabled(true, false, false), "Fixed IP off: the backup row is off");
  Check(!BackupRowEnabled(true, true, true), "Unique IP on: the backup row is off (the sdk sets it aside)");
  Check(!BackupRowEnabled(true, false, true), "Fixed IP off and Unique IP on: the backup row is off");
  Check(!BackupRowEnabled(false, true, false), "the settings not read yet: the backup row is off");

  // A speed check row, one component (owner, 2026-12-08): the place, under it
  // one metrics line, "42 ms · 24 Mbps", and one ring at the row's right edge.
  const std::wstring kDashes = L"\u2014 ms \u00B7 \u2014 Mbps";
  Check(std::wstring{kNotMeasured} == L"\u2014" && std::wstring{kLineSeparator} == L" \u00B7 ",
        "a pending figure is an em dash; the line's parts are apart by a middle dot");
  // never tested, no test running: the dashes, faint; no ring; read by its place
  CheckRow(Shown("waiting", false, false, false, false), kDashes, SpeedTone::Faint, SpeedIndicator::None,
           L"Berlin, Germany", "never tested, no test running");
  CheckRow(Shown("", false, false, false, false), kDashes, SpeedTone::Faint, SpeedIndicator::None,
           L"Berlin, Germany", "an unknown state, never tested, no test running");
  // waiting in a running test: the dashes in the secondary text, the
  // indeterminate ring, read as waiting
  CheckRow(Shown("waiting", false, false, false, true), kDashes, SpeedTone::Secondary,
           SpeedIndicator::Indeterminate, L"Berlin, Germany, Waiting", "waiting in a running test");
  CheckRow(Shown("", false, false, false, true), kDashes, SpeedTone::Secondary, SpeedIndicator::Indeterminate,
           L"Berlin, Germany, Waiting", "an unknown state in a running test reads as waiting");
  // its latency being measured: the ring fills with the latency's progress,
  // never the speed's
  const ShownRow latency = Shown("testing_latency", false, false, false, true, 0.404, 0.9);
  CheckRow(latency, kDashes, SpeedTone::Secondary, SpeedIndicator::Latency,
           L"Berlin, Germany, Testing latency\u2026", "testing latency");
  Check(latency.percent == 40, "testing latency: the ring at the latency's 40%, not the speed's");
  // its speed being measured: the latency in, the speed's dash; the ring fills
  // with the speed's progress
  const ShownRow speed = Shown("testing_speed", true, false, false, true, 1, 0.75);
  CheckRow(speed, L"42 ms \u00B7 \u2014 Mbps", SpeedTone::Secondary, SpeedIndicator::Speed,
           L"Berlin, Germany, 42 ms, Testing speed\u2026", "testing speed");
  Check(speed.percent == 75, "testing speed: the ring at the speed's 75%, not the latency's");
  // waiting with a value still to come and nothing measured: the spinner
  CheckRow(Shown("waiting", true, false, false, true), L"42 ms \u00B7 \u2014 Mbps", SpeedTone::Secondary,
           SpeedIndicator::Indeterminate, L"Berlin, Germany, 42 ms, Waiting",
           "waiting in a running test with the speed still to come");
  // waiting with both values in from an earlier test: nothing to come, no ring
  CheckRow(Shown("waiting", true, true, false, true), L"42 ms \u00B7 24 Mbps", SpeedTone::Secondary,
           SpeedIndicator::None, L"Berlin, Germany, 42 ms, 24 Mbps",
           "waiting in a running test with both values in");
  CheckRow(Shown("waiting", true, true, false, false), L"42 ms \u00B7 24 Mbps", SpeedTone::Secondary,
           SpeedIndicator::None, L"Berlin, Germany, 42 ms, 24 Mbps", "an earlier test's values, no test running");
  // done: both values, no ring, while the test runs on and after
  CheckRow(Shown("done", true, true, false, true), L"42 ms \u00B7 24 Mbps", SpeedTone::Secondary,
           SpeedIndicator::None, L"Berlin, Germany, 42 ms, 24 Mbps", "done while the test runs on");
  CheckRow(Shown("done", true, true, false, false), L"42 ms \u00B7 24 Mbps", SpeedTone::Secondary,
           SpeedIndicator::None, L"Berlin, Germany, 42 ms, 24 Mbps", "done");
  // done and slow: the whole line in the warning text with Slow after it
  CheckRow(Shown("done", true, true, true, false), L"42 ms \u00B7 24 Mbps \u00B7 Slow", SpeedTone::Warning,
           SpeedIndicator::None, L"Berlin, Germany, 42 ms, 24 Mbps, Slow", "done and slow");
  // done with no speed (the download failed; the sdk judges it slow)
  CheckRow(Shown("done", true, false, true, false), L"42 ms \u00B7 \u2014 Mbps \u00B7 Slow", SpeedTone::Warning,
           SpeedIndicator::None, L"Berlin, Germany, 42 ms, Slow", "done with no speed");
  // Slow only once the test is done
  CheckRow(Shown("testing_speed", true, false, true, true), L"42 ms \u00B7 \u2014 Mbps", SpeedTone::Secondary,
           SpeedIndicator::Speed, L"Berlin, Germany, 42 ms, Testing speed\u2026", "slow while still being tested");
  // no answer: the words in place of the line, in the warning text; no ring
  CheckRow(Shown("no_answer", false, false, true, true), L"No answer", SpeedTone::Warning, SpeedIndicator::None,
           L"Berlin, Germany, No answer", "no answer while the test runs on");
  CheckRow(Shown("no_answer", false, false, true, false), L"No answer", SpeedTone::Warning, SpeedIndicator::None,
           L"Berlin, Germany, No answer", "no answer");
  CheckRow(Shown("no_answer", true, false, true, false), L"No answer", SpeedTone::Warning, SpeedIndicator::None,
           L"Berlin, Germany, No answer", "no answer after a latency");
  // the ring's words and value
  Check(SpeedIndicatorKey(SpeedIndicator::Indeterminate) == std::optional<std::string_view>{"advanced_speed_waiting"},
        "the spinning ring reads the waiting words");
  Check(SpeedIndicatorKey(SpeedIndicator::Latency) ==
            std::optional<std::string_view>{"advanced_speed_testing_latency"},
        "the ring filling with the latency reads the testing latency words");
  Check(SpeedIndicatorKey(SpeedIndicator::Speed) == std::optional<std::string_view>{"advanced_speed_testing_speed"},
        "the ring filling with the speed reads the testing speed words");
  Check(!SpeedIndicatorKey(SpeedIndicator::None).has_value(), "the empty ring has no words");
  Check(SpeedIndicatorPercent(SpeedIndicator::Indeterminate, 0.5, 0.5) == 0 &&
            SpeedIndicatorPercent(SpeedIndicator::None, 0.5, 0.5) == 0,
        "only a filling ring has a value");
  Check(ProgressPercent(0) == 0 && ProgressPercent(0.404) == 40 && ProgressPercent(1) == 100 &&
            ProgressPercent(1.7) == 100 && ProgressPercent(-1) == 0,
        "progress reads as a whole percentage, 0 to 100");

  // a row's latency and speed
  Check(LatencyMillis(42.4) == 42, "42.4 ms reads 42");
  Check(LatencyMillis(42.5) == 43, "42.5 ms reads 43");
  Check(LatencyMillis(0) == 0, "no latency reads 0");
  Check(SpeedMbps(1'250'000) == 10, "1,250,000 bytes per second is 10 Mbps");
  Check(SpeedMbps(12'500'000) == 100, "12,500,000 bytes per second is 100 Mbps");
  Check(SpeedMbps(60'000) == 1, "under one Mbps reads one");
  Check(SpeedMbps(0) == 0, "no speed reads 0");
  Check(SpeedMbps(-5) == 0, "a negative speed reads 0");

  std::cout << gCases << " cases, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
