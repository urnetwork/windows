// The connect page's Optimize row as it draws (owner, 2026-12-26: "a subtle
// "optimize" button under "connected to N providers" ... the optimize button
// should run the speed test and remove slow providers in one tap, and have a
// spinner to show the overall progress"). Everything about it is the sdk's
// (urnet::OptimizeSnapshot of the OptimizeViewController): whether the row
// shows, its state, whether a tap starts a run, the whole run's progress, its
// result and which text it reads. The run itself is the device's, in the
// service, and starts by itself for a new window with no screen open. This
// only names which mark and which of the app's words show for what the sdk
// decided; the words are looked up where they show (OptimizeRow.cpp).
//
//   ready    the gauge and "Optimize"; the one state a tap acts in
//   running  the ring at the run's progress and "Optimizing…"
//   done     the check and the result, or the notice when nothing could be
//            tested; the sdk goes back to ready by itself
//   waiting, hidden, or anything this app does not know: nothing
//
// The row's box stays in every state (OptimizeRow), so nothing around it
// moves.
//
// WinRT-free, so tools/optimize-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace urnw::optimize {

// The sdk's states (urnet::OptimizeState*); ConnectPage.cpp checks them
// against the sdk's header.
inline constexpr std::string_view kStateHidden = "hidden";
inline constexpr std::string_view kStateWaiting = "waiting";
inline constexpr std::string_view kStateReady = "ready";
inline constexpr std::string_view kStateRunning = "running";
inline constexpr std::string_view kStateDone = "done";

// The sdk's results of a run that is done (urnet::OptimizeResult*).
inline constexpr std::string_view kResultRemoved = "removed";
inline constexpr std::string_view kResultNone = "none";
inline constexpr std::string_view kResultFailed = "failed";

// What the row reads of the sdk's snapshot. A default one is no controller:
// nothing shows.
struct Snapshot {
  bool shown = false;
  std::string state;
  bool canTap = false;
  double progress = 0;  // the whole run's, 0 to 1
  bool automatic = false;
  std::string result;
  std::int64_t removedCount = 0;
  std::string textKey;

  friend bool operator==(const Snapshot&, const Snapshot&) = default;
};

// The store keys the row reads its words by: the sdk's text key where this app
// knows it. "" for no text, or a key this app does not know yet, which shows
// nothing rather than a raw key.
inline constexpr std::string_view kKeyOptimize = "connect_optimize";
inline constexpr std::string_view kKeyOptimizing = "connect_optimizing";
inline constexpr std::string_view kKeyRemoved = "connect_optimize_removed";  // a plural of the removed count
inline constexpr std::string_view kKeyNoneSlow = "connect_optimize_none";
inline constexpr std::string_view kKeyFailed = "connect_optimize_failed";
// the tooltip and the screen reader's hint of a row a tap acts on
inline constexpr std::string_view kKeyHint = "connect_optimize_hint";

inline constexpr std::string_view KnownKey(std::string_view named) {
  for (const std::string_view known : {kKeyOptimize, kKeyOptimizing, kKeyRemoved, kKeyNoneSlow, kKeyFailed}) {
    if (named == known) return known;
  }
  return {};
}

// The mark before the words: an icon, or the progress ring while a run goes.
enum class Mark { None, Gauge, Ring, Check, Notice };

// A mark's path data in a 16 x 16 box, stroked (the design's icons); "" for
// the ring and for none.
inline constexpr std::wstring_view MarkPath(Mark mark) {
  switch (mark) {
    case Mark::Gauge:
      return L"M3.4 12.6a6.5 6.5 0 1 1 9.2 0M8 8.6l2.6-3";
    case Mark::Check:
      return L"M3 8.6l3.2 3.2L13 5";
    case Mark::Notice:
      return L"M1.5 8a6.5 6.5 0 1 1 13 0a6.5 6.5 0 1 1-13 0M8 4.8v3.8M8 11.1v.1";
    case Mark::Ring:
    case Mark::None:
      break;
  }
  return L"";
}

struct Row {
  // something is drawn; false keeps the row's box empty
  bool shows = false;
  Mark mark = Mark::None;
  std::string_view key;
  // a tap starts a run: the row reads and acts as a button only then
  bool tap = false;
};

inline Row RowFor(const Snapshot& snapshot) {
  Row row;
  if (!snapshot.shown) return row;
  if (snapshot.state == kStateReady) {
    row.mark = Mark::Gauge;
  } else if (snapshot.state == kStateRunning) {
    row.mark = Mark::Ring;
  } else if (snapshot.state == kStateDone) {
    row.mark = snapshot.result == kResultFailed ? Mark::Notice : Mark::Check;
  } else {
    return row;
  }
  row.key = KnownKey(snapshot.textKey);
  if (row.key.empty()) return Row{};
  row.shows = true;
  row.tap = snapshot.canTap;
  return row;
}

// The percent a screen reader reads of a running row, in steps of ten: the
// name of a focused control is read again as it changes, and the ring moves
// often.
inline int SpokenPercent(double progress) {
  if (!(progress > 0)) return 0;  // NaN too
  if (progress >= 1) return 100;
  // a hair up, so 0.3 (a little under in binary) is thirty
  return static_cast<int>(progress * 10.0 + 1e-9) * 10;
}

// Whether a screen reader is told the row's words as the snapshot changes from
// `last` to `next`: the start of a run the user asked for on this row
// (`tapped`), never one that starts by itself or a speed check started in the
// Advanced panel, which the row shows too; and each run's result, once.
// Nothing for the first snapshot of a controller (no state before it): a
// window shown again reads what stands, it does not announce it.
inline bool Announces(const Snapshot& last, const Snapshot& next, bool tapped) {
  if (last.state.empty() || last.state == next.state || !RowFor(next).shows) return false;
  if (next.state == kStateRunning) return tapped && !next.automatic;
  return next.state == kStateDone;
}

}  // namespace urnw::optimize
