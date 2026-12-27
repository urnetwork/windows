// The developer destination (spec P2), and the persistent session-mode notice.
//
// iOS parity: Main/Account/Settings/Developer/DeveloperView.swift +
// Shared/ViewModels/ReliabilityStore.swift. A readout: what the live connection
// measured, which exits it holds, where each destination's flows land, and the
// update check's report line. Everything it reads hangs off DeviceRemote, so
// the whole screen works over the rpc with NO tunnel — which is what
// `urnetworkd console --rpc-only` exists for.
//
// Two properties this screen must keep:
//
//   1. It overrides none of the connection's reliability settings and acts on
//      no exit. Such values belong in the sdk with their tests, not on a screen
//      where one left changed weakens somebody's connection.
//   2. The poll runs only while this destination is BOTH selected and the
//      window is presenting, and it never runs on the UI thread: every getter
//      here is a synchronous rpc to the service.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "SdkHost.h"
#include "UpdateChecker.h"

namespace winrt::URnetwork::implementation {
struct MainWindow;
}

namespace urnw {

class DeveloperPage {
 public:
  explicit DeveloperPage(winrt::URnetwork::implementation::MainWindow& window);
  ~DeveloperPage();

  // Builds the whole surface. It is code-built rather than markup; the XAML
  // side is the pane shell (three named hosts in its scroller) and one nav item.
  void ApplyStrings();

  // The nav destination was selected / deselected.
  void SetSelected(bool selected);
  // The window became visible+active, or stopped being so (AppController's
  // presentation lifecycle). Polling needs BOTH this and SetSelected.
  void SetPresentationActive(bool active);
  // Advanced Mode changed (D5). This screen has no Normal reading — it IS the
  // Advanced one — so what the mode buys here is that the five-second reliability
  // poll stops when the destination is not reachable. See the definition.
  void ApplyAdvancedMode(bool on);

  // ---- the persistent session-mode notice ----------------------------------
  // SdkHost::SetModeNoticeHandler is bound here, in the ctor. Already marshaled
  // onto the UI thread by the time this runs; see the threading note on
  // SdkHost::ModeNotice — the handler itself may not touch SdkHost.
  //
  // The bar it drives lives at window level (MainWindow.xaml, ModeNoticeBar) so
  // it is visible from every destination, not just this one: an rpc-only
  // session carries no traffic whichever screen the user is looking at.
  void OnModeNotice(SdkHost::ModeNotice const& notice);

  // --preview-ui only (Startup.h): there is no session in a preview run, so the
  // notice can never fire on its own and the bar would never be drawn. Raise a
  // synthetic one — the same pattern SettingsPage/WalletPage use for their
  // snackbars, and for the same reason.
  void ShowPreviewModeNotice();

  // --preview-ui only. Everything below the intro card needs a live device, so
  // a preview run shows the EMPTY state and the metric rows and both tables are
  // never drawn — which is exactly the "written, reviewed, merged, never
  // rendered" hole the --preview-ui note in Startup.h exists to close. Feed one
  // synthetic snapshot so the populated state can be looked at.
  void ShowPreviewSnapshot();

  // ---- callbacks -----------------------------------------------------------
  // Public because every control's handler resolves the window's weak reference
  // and then reaches back through MainWindow::developer(), which is the pattern
  // the other page units use. Not part of the surface anyone else should drive.
  void Poll();
  void ApplySnapshot(ReliabilitySnapshot const& snap);
  // Zeroes the counters, so a run starts clean, and reads everything back. It
  // changes nothing about the connection.
  void ResetMeasurements();

  // ---- the update checker (beta spec §5) -------------------------------------
  // The "Check for updates now" action's report line. Pushed by MainWindow's
  // fan-out (already on the UI thread) whenever the checker publishes, and
  // replayed at the end of Build() — the outcome of a check that ran before
  // this screen was ever opened must not be lost. This surface exists because
  // it is the ONE way to exercise the check path on a dev build, where the
  // periodic checker is disabled outright (kCode == 0).
  void ApplyUpdateCheck(UpdateChecker::Snapshot const& snap);

 private:
  using TextBlock = winrt::Microsoft::UI::Xaml::Controls::TextBlock;
  using StackPanel = winrt::Microsoft::UI::Xaml::Controls::StackPanel;
  using Border = winrt::Microsoft::UI::Xaml::Controls::Border;
  using FrameworkElement = winrt::Microsoft::UI::Xaml::FrameworkElement;

  struct MetricRow {
    FrameworkElement root{nullptr};
    TextBlock value{nullptr};
  };
  // A table row is built once per change of IDENTITY (which exits exist) and
  // its cells are written on every poll. Keying the rebuild on the values
  // instead would tear the table down every 5s on any live session, because
  // FlowCount never stops moving.
  struct ExitRow {
    std::string clientId;
    FrameworkElement root{nullptr};
    TextBlock window{nullptr};
    TextBlock tier{nullptr};
    TextBlock flows{nullptr};
    TextBlock dials{nullptr};
    TextBlock state{nullptr};
  };
  struct DestinationRow {
    TextBlock exit{nullptr};
    TextBlock flows{nullptr};
  };

  void Build();
  void EnsureBuilt();
  void ApplySnapshotNow(ReliabilitySnapshot const& snap);
  void ApplyMetrics(std::optional<urnet::ReliabilityMetrics> const& metrics);
  // The hint and the cards' gate. "No device", "device but the service is
  // detached" and "not connected" are three different states and a diagnostic
  // screen has to tell them apart.
  void ApplyConnection(ReliabilitySnapshot const& snap);
  void ApplyExits(ReliabilitySnapshot const& snap);

  void ReconcilePolling();

  // ---- the bridge --------------------------------------------------------
  // ONE serial worker thread carries every rpc this screen makes. It is the
  // port of iOS ReliabilityStore.bridgeQueue, and it is load-bearing twice over
  // — the first version used a detached std::thread per call and got both wrong:
  //
  //   STALE PAINT. A poll that read before the counters were reset could be
  //   delivered to the UI after the reset's own snapshot and repaint the old
  //   values. One queue means results reach the UI in the order they were
  //   produced.
  //
  //   LIFETIME. A detached worker tested an `alive` flag and then called into
  //   the process-wide SdkHost — a TOCTOU that, at tray-Quit, can land inside a
  //   half-destroyed AppController. The dtor now joins this thread, so no job
  //   can be inside SdkHost once ~DeveloperPage has returned.
  //
  // The join's cost, stated honestly: it is NOT bounded by one rpc. A job can
  // be blocked on SdkHost::mutex_, which BootstrapSession holds across several
  // synchronous service rpcs, so against a hung or unreachable service a
  // tray-Quit can freeze for multiple seconds. That is still the right trade
  // against a use-after-free in a half-torn-down process, and in practice the
  // bridge is idle at quit — polling stops whenever the window is not
  // presenting — but it is a real worst case, not a theoretical one.
  void Submit(std::function<void()> job);
  void BridgeLoop();

  std::thread bridge_;
  std::mutex bridgeMutex_;
  std::condition_variable bridgeCv_;
  std::deque<std::function<void()>> bridgeJobs_;
  bool bridgeStop_ = false;
  // A poll is queued or running. Polls coalesce (a slow read must not stack
  // more behind it); the reset never does.
  std::atomic<bool> pollPending_{false};

  winrt::URnetwork::implementation::MainWindow& w_;

  bool built_ = false;
  bool selected_ = false;
  bool presentationActive_ = false;
  // D5: this destination exists only while Advanced Mode is on, so the mode is
  // a fourth term of the polling gate. Seeded true-by-omission would be wrong —
  // MainWindow::ApplyAdvancedMode runs in its constructor and pushes the real
  // value before anything can poll.
  bool advancedMode_ = false;
  // --preview-ui raised a synthetic notice; real (empty) pushes must not clear
  // it. Never set in a normal run.
  bool previewNotice_ = false;
  // --preview-ui put synthetic data on screen; a real (empty) poll result must
  // not wipe it. Never set in a normal run.
  bool previewData_ = false;

  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer pollTimer_{nullptr};

  // ---- the built tree ----
  // No root_ any more: this page used to build its own 1000-wide left-aligned
  // column and hand it to DeveloperView as Content. The width and the placement
  // now come from the pane shell in MainWindow.xaml - the three named hosts sit
  // in its scroller.
  TextBlock connectHint_{nullptr};
  // The update check's report line (see ApplyUpdateCheck). Its button needs no
  // member: it is never gated — the check is an unauthenticated HTTP GET that
  // works with no session and no device.
  TextBlock updateCheckText_{nullptr};
  // Measurements, exits, destinations. They need a SESSION and nothing more, and
  // they are what a developer opens this screen for during a freeze: not gated
  // on the settings read, which is null while there is no connection to measure.
  std::vector<Border> deviceCards_;
  std::vector<MetricRow> metricRows_;
  TextBlock noFailures_{nullptr};
  StackPanel exitsBody_{nullptr};
  StackPanel destinationsBody_{nullptr};
  // The client-id / destination-ip sequences the current rows were built from.
  // OPTIONAL, not a bare string: an empty table has an empty identity, so with
  // a plain std::wstring the very first apply of an empty exit list compares
  // equal to the initial value, the rebuild is skipped, and the "No exits.
  // Connect first." row is never created. That state is reachable — connected,
  // settings in force, no exits yet.
  std::optional<std::wstring> exitsIdentity_;
  std::optional<std::wstring> destinationsIdentity_;
  std::vector<ExitRow> exitRows_;
  std::vector<DestinationRow> destinationRows_;
};

}  // namespace urnw
