// Executable spec for what the connect page's Optimize row draws of the sdk's
// snapshot (App/OptimizePresentation.h; owner, 2026-12-26). The sdk decides
// everything; these hold the row to its answers: each state's mark and words,
// a tap only where the sdk takes one, and nothing drawn for what this app does
// not know.
//
//   c++ -std=c++20 -I ../src/App optimize-tests.cpp -o /tmp/optimize-tests && /tmp/optimize-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>

#include "OptimizePresentation.h"

namespace opt = urnw::optimize;

namespace {

int failures = 0;

void Check(bool held, std::string_view what) {
  if (held) return;
  ++failures;
  std::cerr << "FAILED: " << what << "\n";
}

opt::Snapshot Make(std::string_view state, std::string_view key) {
  opt::Snapshot snapshot;
  snapshot.shown = true;
  snapshot.state = state;
  snapshot.textKey = key;
  return snapshot;
}

opt::Snapshot Ready() {
  opt::Snapshot snapshot = Make("ready", "connect_optimize");
  snapshot.canTap = true;
  return snapshot;
}

opt::Snapshot Running(double progress, bool automatic) {
  opt::Snapshot snapshot = Make("running", "connect_optimizing");
  snapshot.progress = progress;
  snapshot.automatic = automatic;
  return snapshot;
}

opt::Snapshot Done(std::string_view result, std::int64_t removed, std::string_view key) {
  opt::Snapshot snapshot = Make("done", key);
  snapshot.result = result;
  snapshot.removedCount = removed;
  return snapshot;
}

void TestStates() {
  const opt::Row ready = opt::RowFor(Ready());
  Check(ready.shows && ready.tap, "ready is the one button");
  Check(ready.mark == opt::Mark::Gauge && ready.key == "connect_optimize", "ready reads Optimize");

  for (const bool automatic : {false, true}) {
    const opt::Row running = opt::RowFor(Running(0.4, automatic));
    Check(running.shows && running.mark == opt::Mark::Ring, "a run is the ring");
    Check(running.key == "connect_optimizing", "a run reads Optimizing");
    Check(!running.tap, "a tap while a run goes does nothing");
  }

  const opt::Row removed = opt::RowFor(Done("removed", 3, "connect_optimize_removed"));
  Check(removed.shows && removed.mark == opt::Mark::Check && !removed.tap, "a run that removed has the check");
  Check(removed.key == opt::kKeyRemoved, "and reads how many");
  const opt::Row none = opt::RowFor(Done("none", 0, "connect_optimize_none"));
  Check(none.shows && none.mark == opt::Mark::Check && none.key == "connect_optimize_none",
        "a run with nothing slow has the check");
  const opt::Row failed = opt::RowFor(Done("failed", 0, "connect_optimize_failed"));
  Check(failed.shows && failed.mark == opt::Mark::Notice && failed.key == "connect_optimize_failed",
        "a run that could test nothing never has the check");
}

void TestNothingDrawn() {
  Check(!opt::RowFor(opt::Snapshot{}).shows, "no controller draws nothing");
  // "Optimize" never flashes before the first ring
  Check(!opt::RowFor(Make("waiting", "")).shows, "a window still filling draws nothing");
  opt::Snapshot hidden = Ready();
  hidden.shown = false;
  Check(!opt::RowFor(hidden).shows && !opt::RowFor(hidden).tap, "not shown draws nothing and takes no tap");
  Check(!opt::RowFor(Make("hidden", "connect_optimize")).shows, "hidden draws nothing");
  // a newer sdk's state or text: nothing, rather than a raw key
  opt::Snapshot unknown = Ready();
  unknown.state = "paused";
  Check(!opt::RowFor(unknown).shows && !opt::RowFor(unknown).tap, "an unknown state draws nothing");
  unknown = Ready();
  unknown.textKey = "connect_optimize_later";
  Check(!opt::RowFor(unknown).shows && !opt::RowFor(unknown).tap, "an unknown text draws nothing");
  // the hint is never the row's own text
  Check(opt::KnownKey(opt::kKeyHint).empty(), "the hint is not a row's text");
}

void TestTapIsTheSdks() {
  opt::Snapshot snapshot = Ready();
  snapshot.canTap = false;
  Check(opt::RowFor(snapshot).shows && !opt::RowFor(snapshot).tap, "the tap is the sdk's to take");
}

void TestAnnounces() {
  const opt::Snapshot removed = Done("removed", 3, "connect_optimize_removed");
  Check(opt::Announces(Ready(), Running(0, false), true), "a run the user started here is told");
  Check(!opt::Announces(Ready(), Running(0, false), false), "the Advanced panel's speed check is not");
  Check(!opt::Announces(Ready(), Running(0, true), false), "one that starts by itself is not");
  Check(!opt::Announces(Ready(), Running(0, true), true), "not even over a tap");
  Check(!opt::Announces(Make("waiting", ""), Running(0, true), false), "nor the first one of a window");
  Check(!opt::Announces(Running(0.2, false), Running(0.3, false), true), "its progress is not");
  Check(opt::Announces(Running(0.9, false), removed, false), "its result is");
  Check(opt::Announces(Running(0.9, true), removed, false), "an automatic run's result too");
  Check(!opt::Announces(removed, removed, false), "once");
  Check(!opt::Announces(removed, Ready(), false), "the button's return is not");
  Check(!opt::Announces(opt::Snapshot{}, Running(0.4, false), true), "a window opened into a run tells nothing");
  Check(!opt::Announces(opt::Snapshot{}, removed, false), "nor into a result");
}

void TestSpokenPercent() {
  Check(opt::SpokenPercent(0) == 0 && opt::SpokenPercent(0.09) == 0, "under ten is zero");
  Check(opt::SpokenPercent(0.1) == 10 && opt::SpokenPercent(0.3) == 30 && opt::SpokenPercent(0.7) == 70,
        "a whole ten is itself");
  Check(opt::SpokenPercent(0.49) == 40, "between two tens is the lower");
  Check(opt::SpokenPercent(1) == 100 && opt::SpokenPercent(7) == 100, "never over a hundred");
  Check(opt::SpokenPercent(-1) == 0 && opt::SpokenPercent(std::numeric_limits<double>::quiet_NaN()) == 0,
        "never under zero");
}

void TestMarks() {
  for (const opt::Mark mark : {opt::Mark::Gauge, opt::Mark::Check, opt::Mark::Notice}) {
    const std::wstring_view path = opt::MarkPath(mark);
    Check(!path.empty() && path.front() == L'M', "a mark has its path");
    // it goes into markup as it is
    Check(path.find_first_of(L"<>&'\"") == std::wstring_view::npos, "a mark's path needs no escape");
  }
  Check(opt::MarkPath(opt::Mark::Ring).empty() && opt::MarkPath(opt::Mark::None).empty(),
        "the ring has no path");
}

}  // namespace

int main() {
  TestStates();
  TestNothingDrawn();
  TestTapIsTheSdks();
  TestAnnounces();
  TestSpokenPercent();
  TestMarks();
  if (failures != 0) return 1;
  std::cout << "optimize: all passed\n";
  return 0;
}
