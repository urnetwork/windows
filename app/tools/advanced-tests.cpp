// Executable spec for the Advanced row's and editor's words
// (App/AdvancedPresentation.h; owner, 2026-12-07): a chip per summary item,
// the exit filter status's line, and a speed check row's latency and speed.
//
//   c++ -std=c++20 -I ../src/App advanced-tests.cpp -o /tmp/advanced-tests && /tmp/advanced-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>
#include <string_view>

#include "AdvancedPresentation.h"

using urnw::advanced::Chip;
using urnw::advanced::ChipFor;
using urnw::advanced::ChipForm;
using urnw::advanced::LatencyMillis;
using urnw::advanced::SpeedMbps;
using urnw::advanced::LatencyProgressOf;
using urnw::advanced::LatencySlotFor;
using urnw::advanced::MetricSlot;
using urnw::advanced::ProgressPercent;
using urnw::advanced::SlotNameKey;
using urnw::advanced::SpeedLineFor;
using urnw::advanced::SpeedProgressOf;
using urnw::advanced::SpeedSlotFor;
using urnw::advanced::SpeedStatusFor;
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

  // a speed check row's status while its test runs, none once it is done
  Check(SpeedStatusFor("waiting") == std::optional<std::string_view>{"advanced_speed_waiting"},
        "waiting: advanced_speed_waiting");
  Check(SpeedStatusFor("testing_latency") == std::optional<std::string_view>{"advanced_speed_testing_latency"},
        "testing_latency: advanced_speed_testing_latency");
  Check(SpeedStatusFor("testing_speed") == std::optional<std::string_view>{"advanced_speed_testing_speed"},
        "testing_speed: advanced_speed_testing_speed");
  Check(SpeedStatusFor("no_answer") == std::optional<std::string_view>{"advanced_speed_no_answer"},
        "no_answer: advanced_speed_no_answer");
  Check(!SpeedStatusFor("done").has_value(), "done: no status, the figures");
  Check(SpeedStatusFor("") == std::optional<std::string_view>{"advanced_speed_waiting"},
        "an unknown state reads as waiting");

  // the row's line: "No answer", or "Slow" once a slow one is done; a row
  // being tested says so in its slots
  Check(!SpeedLineFor("testing_speed", true).has_value(), "a provider being tested: its slots say so, no line");
  Check(!SpeedLineFor("waiting", false).has_value(), "a provider waiting: its slots say so, no line");
  Check(SpeedLineFor("no_answer", false) == std::optional<std::string_view>{"advanced_speed_no_answer"},
        "a provider that gave no answer: No answer");
  Check(SpeedLineFor("done", true) == std::optional<std::string_view>{"advanced_speed_slow"},
        "a slow provider, done: Slow");
  Check(!SpeedLineFor("done", false).has_value(), "a provider that is not slow, done: no line");

  // the slots, as an app store's downloads: queued, measuring, done, or a dash
  Check(LatencySlotFor("waiting", false, true) == MetricSlot::Queued, "waiting in a running test: latency queued");
  Check(SpeedSlotFor("waiting", false, true) == MetricSlot::Queued, "waiting in a running test: speed queued");
  Check(LatencySlotFor("testing_latency", false, true) == MetricSlot::Measuring, "testing latency: latency measuring");
  Check(SpeedSlotFor("testing_latency", false, true) == MetricSlot::Queued, "testing latency: speed queued");
  Check(LatencySlotFor("testing_speed", true, true) == MetricSlot::Value, "testing speed: latency measured");
  Check(SpeedSlotFor("testing_speed", false, true) == MetricSlot::Measuring, "testing speed: speed measuring");
  Check(LatencySlotFor("done", true, false) == MetricSlot::Value && SpeedSlotFor("done", true, false) == MetricSlot::Value,
        "done: both measured");
  Check(LatencySlotFor("waiting", false, false) == MetricSlot::None && SpeedSlotFor("waiting", false, false) == MetricSlot::None,
        "never measured, no test running: dashes");
  Check(LatencySlotFor("no_answer", false, true) == MetricSlot::None && SpeedSlotFor("no_answer", false, true) == MetricSlot::None,
        "no answer: dashes, the line says it");
  Check(LatencySlotFor("", false, true) == MetricSlot::Queued, "an unknown state in a running test reads as waiting");
  Check(SlotNameKey(MetricSlot::Queued, true) == std::optional<std::string_view>{"advanced_speed_waiting"},
        "a queued ring reads the waiting words");
  Check(SlotNameKey(MetricSlot::Measuring, true) == std::optional<std::string_view>{"advanced_speed_testing_latency"},
        "the latency ring reads the testing latency words");
  Check(SlotNameKey(MetricSlot::Measuring, false) == std::optional<std::string_view>{"advanced_speed_testing_speed"},
        "the speed ring reads the testing speed words");
  Check(!SlotNameKey(MetricSlot::Value, true).has_value() && !SlotNameKey(MetricSlot::None, false).has_value(),
        "a slot with no ring has no ring name");
  Check(ProgressPercent(0) == 0 && ProgressPercent(0.404) == 40 && ProgressPercent(1) == 100 &&
            ProgressPercent(1.7) == 100 && ProgressPercent(-1) == 0,
        "progress reads as a whole percentage, 0 to 100");
  struct WithProgress {
    double LatencyProgress = 0.25;
    float SpeedProgress = 0.5f;
  };
  struct WithoutProgress {
    double LatencyMillis = 12;
  };
  Check(LatencyProgressOf(WithProgress{}) == 0.25 && SpeedProgressOf(WithProgress{}) == 0.5,
        "the sdk's progress, where it gives it");
  Check(LatencyProgressOf(WithoutProgress{}) == 0 && SpeedProgressOf(WithoutProgress{}) == 0,
        "no progress from an sdk that does not give it");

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
