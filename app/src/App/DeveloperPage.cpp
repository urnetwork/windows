// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "DeveloperPage.h"

#include <array>
#include <span>
#include <thread>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Text.h>

#include "DeveloperExitPresentation.h"
#include "Log.h"
#include "MainWindow.xaml.h"
#include "PageContext.h"
#include "StatsFormat.h"
#include "Strings.h"
#include "UrColors.h"
#include "Version.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Media;
using namespace urnw::pages;

namespace urnw {
namespace {

using winrt::Windows::Foundation::IInspectable;

// The poll interval, matching iOS ReliabilityStore.pollInterval. Each tick is
// several synchronous rpcs into the service, so it runs on a worker and only while
// the destination is both selected and presenting.
constexpr std::chrono::milliseconds kPollInterval{5000};

// ---- strings ---------------------------------------------------------------
//
// Read this before adding a row.
//
// The rule for this app is that every user-facing string comes from the shared
// localization store (@urnetwork/localizations) through Localization.h. Each row
// below carries its store key id and the English it renders if the catalog
// lacks the id, and Dev() prefers the store. Rows that say exactly what the
// android developer screen says use its key (and its translations); the rest
// are untranslatable developer keys, English in every catalog, as on linux.
// Every id must exist in the store: tests/catalog_lookup_test.go fails on an id
// the generated catalog lacks, so a new row lands with its key.
//
// D5: the implementation moved to pages::Adv in PageContext.h, because Advanced
// Mode's inline labels are the same category and needed the same mechanism, and
// two copies of a rule this load-bearing is one copy too many. These two names
// stay as the local spelling.
hstring Dev(std::string_view key, const wchar_t* english) {
  return urnw::pages::Adv(key, english);
}

// The same, as a std::wstring, for the places that compose text.
std::wstring DevW(std::string_view key, const wchar_t* english) {
  return urnw::pages::AdvW(key, english);
}

// ---- small builders --------------------------------------------------------

Brush MutedBrush() { return colors::MutedBrush(); }
Brush FaintBrush() { return colors::FaintBrush(); }

TextBlock MakeText(hstring const& text, double size, Brush const& brush = nullptr,
                   bool wrap = false) {
  TextBlock tb;
  tb.Text(text);
  tb.FontSize(size);
  if (brush) tb.Foreground(brush);
  if (wrap) tb.TextWrapping(TextWrapping::Wrap);
  tb.VerticalAlignment(VerticalAlignment::Center);
  return tb;
}

std::optional<Style> LookupStyle(hstring const& key) {
  auto resources = Application::Current().Resources();
  auto boxed = winrt::box_value(key);
  if (resources.HasKey(boxed)) {
    if (auto style = resources.Lookup(boxed).try_as<Style>()) return style;
  }
  return std::nullopt;
}

// A UrCard (App.xaml UrCardStyle) with a heading and a vertical body.
Border MakeCard(hstring const& heading, StackPanel& body) {
  Border card;
  if (auto style = LookupStyle(L"UrCardStyle")) card.Style(*style);
  StackPanel outer;
  outer.Spacing(12);
  if (!heading.empty()) {
    TextBlock title;
    title.Text(heading);
    if (auto style = LookupStyle(L"UrSectionHeadingStyle")) title.Style(*style);
    outer.Children().Append(title);
  }
  body = StackPanel();
  body.Spacing(10);
  outer.Children().Append(body);
  card.Child(outer);
  return card;
}

// label + wrapped detail on the left, `trailing` on the right.
Grid MakeSettingRow(hstring const& label, hstring const& detail,
                    FrameworkElement const& trailing) {
  Grid row;
  ColumnDefinition left, right;
  left.Width(GridLength{1, GridUnitType::Star});
  right.Width(GridLength{0, GridUnitType::Auto});
  row.ColumnDefinitions().Append(left);
  row.ColumnDefinitions().Append(right);

  StackPanel text;
  text.Spacing(2);
  text.Margin(Thickness{0, 0, 16, 0});
  TextBlock title = MakeText(label, 14, colors::TextBrush(), true);
  text.Children().Append(title);
  if (!detail.empty()) text.Children().Append(MakeText(detail, 11, FaintBrush(), true));
  Grid::SetColumn(text, 0);
  row.Children().Append(text);

  Grid::SetColumn(trailing, 1);
  row.Children().Append(trailing);
  return row;
}

// The one kit button role that fits a dense diagnostic surface:
// UrCardRowButtonStyle (compact, card-coloured, real hover/focus states) with
// accent text for every action — which is what iOS's borderless accent
// `actionRow` looks like.
//
// There is deliberately no primary variant. This builder had one, wearing
// AccentButtonStyle, whose fill is the pale lime #EFF7BB — and lime is
// reserved for earnings / premium / brand, with blue as the action colour
// everywhere else (the semantic discipline App.xaml's
// UrPaneActionPrimaryStyle note spells out: "the connect action wearing
// #EFF7BB spent the earnings colour on a VPN control"). A diagnostic screen
// has no earnings on it, so the one lime slab came off and every action here
// wears the secondary role. The 48px / 24pt UrPrimary/UrSecondary pills are
// the sign-in CTA role and would swamp a table row.
Button MakeActionButton(hstring const& text) {
  Button b;
  b.Content(winrt::box_value(text));
  if (auto style = LookupStyle(L"UrCardRowButtonStyle")) {
    b.Style(*style);
    b.Foreground(colors::MakeBrush(colors::kAccent));
  }
  b.HorizontalAlignment(HorizontalAlignment::Left);
  return b;
}

// A table row: one cell per width, star widths spelled as negative numbers.
//
// Star and pixel only, deliberately — NOT Auto. Each row is an independent
// Grid, so an Auto column sizes to its own row's content and every column
// after it would sit at a different x per row.
Grid MakeTableRow(std::span<const double> widths) {
  Grid row;
  for (double w : widths) {
    ColumnDefinition c;
    c.Width(w < 0 ? GridLength{-w, GridUnitType::Star} : GridLength{w, GridUnitType::Pixel});
    row.ColumnDefinitions().Append(c);
  }
  return row;
}
Grid MakeTableRow(std::initializer_list<double> widths) {
  return MakeTableRow(std::span<const double>{widths.begin(), widths.size()});
}

// The exits table's columns, named once because the header and every row must
// agree exactly or the columns stop lining up. Two hand-copied literal lists
// would have drifted on the first edit.
// Column order: 0 Exit · 1 Window · 2 Tier · 3 Flows · 4 Failed dials · 5 State.
// "Failed dials" is the longest header on the table and takes a wider share.
inline constexpr std::array<double, 6> kExitColumns{-2, -2, -1, -1, -2, -2};

void PutCell(Grid const& row, int column, FrameworkElement const& element) {
  Grid::SetColumn(element, column);
  row.Children().Append(element);
}

// ---- formatting ------------------------------------------------------------
std::wstring FormatDurationMillis(int64_t ms) {
  if (ms < 1000) return std::format(L"{}ms", ms);
  if (ms < 60000) {
    const double seconds = static_cast<double>(ms) / 1000.0;
    return ms % 1000 == 0 ? std::format(L"{}s", ms / 1000) : std::format(L"{:.1f}s", seconds);
  }
  return std::format(L"{}m", ms / 60000);
}

std::wstring FormatBlastRadius(double value) { return std::format(L"{:.1f}", value); }

// ULIDs share their leading time bytes, so a prefix renders every exit row
// identically. iOS shows the last 8 characters; do the same.
std::wstring ShortId(std::string const& id) {
  const std::wstring wide = urnw::Widen(id);
  return wide.size() <= 8 ? wide : wide.substr(wide.size() - 8);
}

}  // namespace

// ---------------------------------------------------------------------------

DeveloperPage::DeveloperPage(winrt::URnetwork::implementation::MainWindow& window)
    : w_(window) {
  // The persistent session-mode notice. THREADING: this handler is invoked from
  // the bootstrap thread WITH SdkHost's mutex_ held (and also from
  // RefreshModeNotice, which takes it), so it may do exactly one thing —
  // enqueue and return. TryEnqueue never runs the lambda inline, so nothing
  // here can re-enter SdkHost under its own lock.
  //
  // THE OBSERVER SLOT, NOT THE HANDLER. MainWindow's constructor binds the
  // handler to the window-level snackbar, and this page is constructed BEFORE
  // that line runs — so with one slot the two silently overwrote each other, and
  // which of them survived depended on whether this page's bridge thread got its
  // replay in first. Observed live: a run whose log carries "developer: mode
  // notice cleared" (this page) and whose snackbar never fired. Two consumers,
  // two slots; see SdkHost::SetModeNoticeObserver.
  auto queue = w_.DispatcherQueue();
  Sdk().SetModeNoticeObserver([weak = w_.get_weak(), queue](SdkHost::ModeNotice const& notice) {
    queue.TryEnqueue([weak, notice] {
      if (auto self = weak.get()) self->developer().OnModeNotice(notice);
    });
  });
  bridge_ = std::thread([this] { BridgeLoop(); });

  // What a view does when it is constructed. Gated on session existence, so a
  // logged-out launch correctly gets an empty notice rather than a fabricated
  // claim that the service is clamped.
  //
  // ON THE BRIDGE, not here. RefreshModeNotice takes SdkHost::mutex_, and the
  // bootstrap thread holds that across the WHOLE of BootstrapSession — several
  // synchronous service rpcs. This ctor runs inside MainWindow's constructor on
  // the UI thread, so calling it directly makes the first tray click produce a
  // window that does not appear until the service handshake finishes or times
  // out. The notice comes back through the handler above either way.
  Submit([] { Sdk().RefreshModeNotice(); });
}

DeveloperPage::~DeveloperPage() {
  {
    std::scoped_lock lock(bridgeMutex_);
    bridgeStop_ = true;
    bridgeJobs_.clear();  // nothing queued needs to run; we are going away
  }
  bridgeCv_.notify_all();
  // Joining is the point: after this returns, no job can be inside SdkHost or
  // holding a reference to this page. See the note on Submit in the header.
  if (bridge_.joinable()) bridge_.join();
  if (pollTimer_) pollTimer_.Stop();
}

void DeveloperPage::Submit(std::function<void()> job) {
  {
    std::scoped_lock lock(bridgeMutex_);
    if (bridgeStop_) return;
    bridgeJobs_.push_back(std::move(job));
  }
  bridgeCv_.notify_one();
}

void DeveloperPage::BridgeLoop() {
  for (;;) {
    std::function<void()> job;
    {
      std::unique_lock<std::mutex> lock(bridgeMutex_);
      bridgeCv_.wait(lock, [this] { return bridgeStop_ || !bridgeJobs_.empty(); });
      if (bridgeStop_) return;
      job = std::move(bridgeJobs_.front());
      bridgeJobs_.pop_front();
    }
    // Nothing may escape: an uncaught exception on a std::thread is
    // std::terminate, and winrt::hresult_error does NOT derive from
    // std::exception, so the catch-all is not decoration.
    try {
      job();
    } catch (const std::exception& e) {
      LogWarn("developer: bridge job failed: {}", e.what());
    } catch (...) {
      LogWarn("developer: bridge job failed");
    }
  }
}

void DeveloperPage::ApplyStrings() {
  w_.DeveloperNavItem().Content(winrt::box_value(Dev("dev_developer", L"Developer")));
  // The pane header and its landmark name, for a screen reader. dev_developer
  // already names this destination, so the pane reuses it.
  w_.DeveloperPaneATitle().Text(Dev("dev_developer", L"Developer"));
  Automation::AutomationProperties::SetName(w_.DeveloperPaneA(),
                                            Dev("dev_developer", L"Developer"));
  // The rest of the surface is code-built and carries its own strings; it is
  // built lazily on first selection so a user who never opens this destination
  // pays nothing for its rows.
}

// ---- the notice ------------------------------------------------------------

void DeveloperPage::OnModeNotice(SdkHost::ModeNotice const& notice) {
  // --preview-ui only. The ctor's RefreshModeNotice() is delivered through
  // TryEnqueue, so it lands AFTER the synchronous preview notice and (correctly,
  // for a real run) clears it — which left the preview bar on screen for about
  // 20ms and nothing to look at. Once a preview notice is raised, it owns the
  // bar for the rest of the process.
  if (previewNotice_) return;
  auto bar = w_.ModeNoticeBar();
  if (!notice.active) {
    bar.IsOpen(false);
    // WinUI collapses an InfoBar's TEMPLATE ROOT when closed, not the control
    // itself, so a closed bar still measures its own Margin/Padding and its
    // Grid row never contributes zero. Collapse the control explicitly so a
    // silent notice truly contributes 0epx to root-grid row 2 (the vertical
    // pane rules terminate on the status strip's hairline only if this row
    // measures 0 when there is nothing to say).
    bar.Visibility(Visibility::Collapsed);
    LogInfo("developer: mode notice cleared");
    return;
  }
  bar.Visibility(Visibility::Visible);
  // Render `message` verbatim: it is a complete sentence and already
  // self-describing, so a title on top would say the words twice.
  bar.Title(hstring{});
  bar.Message(hstring{urnw::Widen(notice.message)});
  bar.Severity(notice.kind == SdkHost::ModeNotice::Kind::SessionFailed
                   ? InfoBarSeverity::Error
                   : InfoBarSeverity::Warning);
  // No dismiss control, ever: this is a standing property of the session, not
  // an event, and it stays until it is replaced.
  bar.IsClosable(false);
  bar.IsOpen(true);
  LogInfo("developer: mode notice shown (kind={}, requestedTunnel={}): {}",
          notice.kind == SdkHost::ModeNotice::Kind::SessionFailed ? "session_failed"
                                                                  : "rpc_only",
          notice.requestedTunnel, notice.message);
}

void DeveloperPage::ShowPreviewModeNotice() {
  SdkHost::ModeNotice notice;
  notice.active = true;
  notice.kind = SdkHost::ModeNotice::Kind::RpcOnly;
  notice.requestedTunnel = true;
  notice.message =
      "Developer mode: the service is running with --rpc-only, so this app "
      "asked for a tunnel and did not get one. Nothing is connected and no "
      "traffic is carried.";
  LogInfo("preview-ui: raising a synthetic rpc-only mode notice (there is no session)");
  OnModeNotice(notice);
  previewNotice_ = true;
}

void DeveloperPage::ShowPreviewSnapshot() {
  EnsureBuilt();
  ReliabilitySnapshot snap;
  snap.haveDevice = true;
  snap.remoteConnected = true;

  // connected: only their presence is read, and nothing is written back
  snap.settings.emplace();

  urnet::ReliabilityMetrics m;
  m.FlowsOpened = 1284;
  m.DialFailuresIntercepted = 37;
  m.FlowsReraced = 31;
  m.ProbesSent = 96;
  m.ProbesAnswered = 88;
  m.BusyProbesSent = 12;
  m.BusyProbesAcquitted = 9;
  m.VerdictsHeldUplinkStale = 4;
  m.VerdictsHeldTransportDown = 1;
  m.RemovalsDeferred = 2;
  m.SchedulerPausesDetected = 1;
  m.FlowsRebound = 18;
  m.RebindsAccepted = 15;
  m.RebindsRedialed = 3;
  m.ExitLossEvents = 6;  // unlocks the loss group
  m.MeanFlowsLostPerExitLoss = 3.5;
  m.MaxFlowsLostInOneEvent = 11;
  m.RecoveryMeanMillis = 820;
  m.RecoveryMaxMillis = 4300;
  m.RecoveryMissed = 2;
  m.FlowsLostToExit = 21;
  snap.metrics = m;

  // One healthy exit, one demoted-and-warned, one benched: the three states the
  // row has to tell apart.
  urnet::Exit a;
  a.ClientId = "01J8Z2QK7M9V4CXA1ND3";
  a.WindowType = "auto";
  a.Tier = 1;
  a.EffectiveTier = 1;
  a.FlowCount = 24;
  a.Proven = true;
  a.ProviderDiagnosticsAvailable = true;  // -> "policy generation 2"
  a.ProviderSecurityPolicyGeneration = 2;
  urnet::Exit b;
  b.ClientId = "01J8Z2QK7M9V4CXB7WQ2";
  b.WindowType = "";  // -> "auto"
  b.Tier = 1;
  b.EffectiveTier = 3;
  b.FlowCount = 6;
  b.DialFailureCount = 4;
  b.Warning = true;
  b.WarningCause = "probe_silence";
  b.ProviderDiagnosticsAvailable = true;  // generation 0 -> "policy generation unknown"
  urnet::Exit c;
  c.ClientId = "01J8Z2QK7M9V4CXCZ0P8";
  c.WindowType = "p2p";
  c.Tier = 2;
  c.EffectiveTier = 2;
  c.FlowCount = 0;
  c.Quarantined = true;
  c.P2pOnly = true;
  c.Done = true;
  snap.exits = {a, b, c};

  urnet::DestinationExit d1;
  d1.DestinationIp = "142.250.72.238";
  d1.ClientId = "01J8Z2QK7M9V4CXA1ND3";
  d1.FlowCount = 9;
  urnet::DestinationExit d2;
  d2.DestinationIp = "151.101.1.140";
  d2.ClientId = "01J8Z2QK7M9V4CXB7WQ2";
  d2.FlowCount = 3;
  urnet::DestinationExit d3;  // no client id: the em-dash cell
  d3.DestinationIp = "2606:4700::6810:85e5";
  d3.FlowCount = 1;
  snap.destinationExits = {d1, d2, d3};

  LogInfo("preview-ui: applying a SYNTHETIC reliability snapshot - none of these "
          "numbers came from a device");
  previewData_ = true;
  ApplySnapshotNow(snap);
}

// ---- lifecycle -------------------------------------------------------------

void DeveloperPage::SetSelected(bool selected) {
  if (selected_ == selected) return;
  selected_ = selected;
  if (selected_) EnsureBuilt();
  ReconcilePolling();
}

void DeveloperPage::SetPresentationActive(bool active) {
  if (presentationActive_ == active) return;
  presentationActive_ = active;
  ReconcilePolling();
}

// D5. This whole screen IS the Advanced reading — it has no Normal one, which is
// why it folds behind the toggle rather than dimming half its rows. What it owes
// the mode is that it stops WORKING when the mode is off: the poll is several
// synchronous rpcs into the service every five seconds, and a destination the
// user cannot navigate to must not still be paying for them. The nav item's
// visibility and the "you are standing on it when it disappears" case are
// MainWindow::ApplyAdvancedMode's.
void DeveloperPage::ApplyAdvancedMode(bool on) {
  if (advancedMode_ == on) return;
  advancedMode_ = on;
  ReconcilePolling();
}

void DeveloperPage::ReconcilePolling() {
  const bool want = advancedMode_ && selected_ && presentationActive_ && built_;
  if (!pollTimer_) {
    if (!want) return;
    pollTimer_ = w_.DispatcherQueue().CreateTimer();
    pollTimer_.Interval(kPollInterval);
    pollTimer_.Tick([weak = w_.get_weak()](auto const&, auto const&) {
      if (auto self = weak.get()) self->developer().Poll();
    });
  }
  if (want) {
    if (!pollTimer_.IsRunning()) {
      LogInfo("developer: polling started ({}ms)", kPollInterval.count());
      pollTimer_.Start();
    }
    Poll();  // immediate first read, then the interval
  } else if (pollTimer_.IsRunning()) {
    LogInfo("developer: polling stopped (selected={}, presenting={})", selected_,
            presentationActive_);
    pollTimer_.Stop();
  }
}

void DeveloperPage::Poll() {
  if (!built_) return;
  // Polls coalesce: one queued or running at a time. A read slower than the
  // interval would otherwise stack behind SdkHost's lock, and the newest of the
  // pile is the only one anyone wants.
  bool expected = false;
  if (!pollPending_.compare_exchange_strong(expected, true)) return;

  auto queue = w_.DispatcherQueue();
  Submit([this, weak = w_.get_weak(), queue] {
    // Cleared on EVERY path. Leaving it true wedges both the 5s poll and the
    // Refresh button for the life of the process, and the screen would then
    // look merely stale rather than broken. (`this` is safe: the dtor joins the
    // bridge, and it drops queued jobs before it does.)
    struct ClearOnExit {
      std::atomic<bool>& flag;
      ~ClearOnExit() { flag.store(false); }
    } clear{pollPending_};

    ReliabilitySnapshot snap = Sdk().ReadReliability();
    queue.TryEnqueue([weak, snap = std::move(snap)] {
      if (auto self = weak.get()) self->developer().ApplySnapshot(snap);
    });
  });
}

void DeveloperPage::ResetMeasurements() {
  auto queue = w_.DispatcherQueue();
  Submit([weak = w_.get_weak(), queue] {
    Sdk().ResetReliabilityMetrics();
    ReliabilitySnapshot snap = Sdk().ReadReliability();
    queue.TryEnqueue([weak, snap = std::move(snap)] {
      if (auto self = weak.get()) self->developer().ApplySnapshot(snap);
    });
  });
}

// ---- build -----------------------------------------------------------------

void DeveloperPage::EnsureBuilt() {
  if (built_) return;
  Build();
  built_ = true;
}

void DeveloperPage::Build() {
  // The three hosts in the markup's pane: the intro, the measurements and the
  // two wide tables. The width and the placement come from the same pane shape
  // the other six destinations use, so this unit only decides WHICH host each
  // card belongs to.
  auto top = w_.DeveloperTopStack();
  auto tables = w_.DeveloperTablesStack();
  auto measured = w_.DeveloperMainStack();

  // ---- intro + the always-available actions --------------------------------
  {
    StackPanel body{nullptr};
    Border card = MakeCard(Dev("dev_developer", L"Developer"), body);
    body.Children().Append(MakeText(
        Dev("dev_intro", L"Tools for diagnosing connection freezes."),
        13, MutedBrush(), true));

    // The build identifies itself up front: transcripts pasted from this screen
    // should carry the stamp (Common/Version.h). "0.0.0-dev" is any non-CI
    // build.
    body.Children().Append(MakeText(
        hstring{std::wstring{Dev("dev_app_version", L"App version")} + L" " +
                Widen(version::kString)},
        11, FaintBrush(), true));

    connectHint_ = MakeText(Dev("developer_disconnected", L"Connect to use these tools."), 14,
                            colors::TextBrush(), true);
    body.Children().Append(connectHint_);

    StackPanel actions;
    actions.Orientation(Orientation::Horizontal);
    actions.Spacing(8);
    {
      Button refresh = MakeActionButton(Dev("dev_refresh", L"Refresh"));
      refresh.Click([weak = w_.get_weak()](auto const&, auto const&) {
        if (auto self = weak.get()) self->developer().Poll();
      });
      actions.Children().Append(refresh);

      // The update checker's manual trigger (beta spec §5) — and the only way
      // to exercise that path on a dev build, where the periodic check is
      // disabled (kCode == 0). Never gated: it is an unauthenticated HTTP GET
      // that needs no session, no device and no service. The outcome lands on
      // updateCheckText_ below via MainWindow's fan-out, not here.
      Button checkUpdates =
          MakeActionButton(Dev("dev_check_updates", L"Check for updates"));
      // found by a UI Automation driver of the update banner, with the line
      // below
      Automation::AutomationProperties::SetAutomationId(checkUpdates,
                                                        L"acceptance.update.check-now");
      checkUpdates.Click(
          [](auto const&, auto const&) { urnw::pages::Updates().CheckNow(); });
      actions.Children().Append(checkUpdates);
    }
    body.Children().Append(actions);

    updateCheckText_ = MakeText(hstring{}, 12, MutedBrush(), true);
    updateCheckText_.Visibility(Visibility::Collapsed);
    Automation::AutomationProperties::SetAutomationId(updateCheckText_,
                                                      L"acceptance.update.check-line");
    body.Children().Append(updateCheckText_);

    top.Children().Append(card);
  }

  // A card that needs a SESSION: measurements, exits, destinations. The host is
  // explicit because the three do not go to the same place any more - the two
  // tables want the width and the measurements do not.
  auto deviceCard = [&](Panel const& host, hstring const& heading, StackPanel& body) {
    Border card = MakeCard(heading, body);
    card.Visibility(Visibility::Collapsed);
    deviceCards_.push_back(card);
    host.Children().Append(card);
    return card;
  };

  // ---- measurements --------------------------------------------------------
  {
    StackPanel body{nullptr};
    deviceCard(measured, Dev("dev_measurements", L"Measurements"), body);
    body.Children().Append(MakeText(
        Dev("dev_measurements_detail",
            L"What a provider failure costs. Reset, run a test, read back."),
        11, FaintBrush(), true));

    auto metric = [&](std::string_view key, const wchar_t* label, const wchar_t* detail) {
      TextBlock value = MakeText(L"0", 14, colors::TextBrush());
      value.HorizontalAlignment(HorizontalAlignment::Right);
      value.FontFamily(FontFamily{L"Consolas"});
      Grid row = MakeSettingRow(Dev(key, label), hstring{detail}, value);
      body.Children().Append(row);
      metricRows_.push_back(MetricRow{row, value});
    };
    // The order here IS the index order ApplyMetrics uses; do not reorder one
    // without the other.
    metric("dev_flows_opened", L"Flows opened",
           L"Total since reset, so runs of different lengths compare");
    metric("dev_dial_failures", L"Provider connect failures",
           L"Times a provider reported it could not open the upstream connection");
    metric("dev_flows_reraced", L"Moved to another exit",
           L"How many of those failures were quietly moved instead of hanging");
    metric("dev_probes", L"Probes", L"Qualification probes this session");
    metric("dev_busy_probes", L"Busy probes",
           L"Liveness pings fired at stalled exits; acquitted ones answered and were kept");
    metric("dev_verdicts_held", L"Verdicts held",
           L"Convictions withheld because this machine's own uplink, not the provider, was "
           L"silent (uplink / transport)");
    metric("dev_removals_deferred", L"Removals deferred",
           L"Removals the storm breaker held back after a correlated burst");
    metric("dev_suspends_caught", L"Suspends caught",
           L"Host suspends the detector caught, each one a batch of verdicts held instead "
           L"of executed on a just-resumed machine");
    metric("dev_flows_rebound", L"QUIC flows rebound",
           L"Flows moved to a warm exit inside a removal; accepted means the server took "
           L"the path change without a re-dial");

    noFailures_ = MakeText(Dev("dev_no_provider_failures", L"No provider failures yet."), 13,
                           MutedBrush(), true);
    body.Children().Append(noFailures_);

    metric("dev_blast_radius", L"Blast radius",
           L"Connections lost per provider failure. Lower is better");
    metric("dev_worst_loss", L"Worst single failure",
           L"The one the user actually feels");
    metric("dev_recovery", L"Recovery time",
           L"From an exit dying to that site answering again");
    metric("dev_recovery_missed", L"Never came back",
           L"Sites abandoned rather than recovered");

    Button reset = MakeActionButton(Dev("dev_reset_measurements", L"Reset measurements"));
    reset.Click([weak = w_.get_weak()](auto const&, auto const&) {
      if (auto self = weak.get()) self->developer().ResetMeasurements();
    });
    body.Children().Append(reset);
  }

  // ---- exits ---------------------------------------------------------------
  // The desktop advantage over the phones: a real table with a header rather
  // than a stack of two-line rows.
  {
    StackPanel body{nullptr};
    deviceCard(tables, Dev("dev_exits", L"Exits"), body);
    Grid header = MakeTableRow(kExitColumns);
    auto head = [&](int column, std::string_view key, const wchar_t* label) {
      auto tb = MakeText(Dev(key, label), 11, FaintBrush());
      PutCell(header, column, tb);
    };
    head(0, "dev_col_exit", L"Exit");
    head(1, "dev_col_window", L"Window");
    head(2, "dev_col_tier", L"Tier");
    head(3, "dev_col_flows", L"Flows");
    head(4, "dev_col_failed_dials", L"Failed dials");
    head(5, "dev_col_state", L"State");
    body.Children().Append(header);
    exitsBody_ = StackPanel();
    exitsBody_.Spacing(6);
    body.Children().Append(exitsBody_);
  }

  // ---- destination exits ---------------------------------------------------
  // Not on iOS, which never renders getDestinationExits. It is the readout that
  // shows a single site split across exits, so a window with room for it should
  // show it.
  {
    StackPanel body{nullptr};
    deviceCard(tables, Dev("dev_destinations", L"Destinations"), body);
    body.Children().Append(MakeText(
        Dev("dev_destinations_detail",
            L"Which exit each destination's flows are landing on. A site spread over "
            L"several rows is a site that lost its single egress IP."),
        11, FaintBrush(), true));
    Grid header = MakeTableRow({-3, -2, -1});
    auto head = [&](int column, std::string_view key, const wchar_t* label) {
      PutCell(header, column, MakeText(Dev(key, label), 11, FaintBrush()));
    };
    head(0, "dev_col_destination", L"Destination");
    head(1, "dev_col_exit", L"Exit");
    head(2, "dev_col_flows", L"Flows");
    body.Children().Append(header);
    destinationsBody_ = StackPanel();
    destinationsBody_.Spacing(6);
    body.Children().Append(destinationsBody_);
  }

  LogInfo("developer: built {} metric rows", metricRows_.size());

  // Replay the update checker's standing state into the line just built: this
  // screen is constructed lazily, and the outcome of the launch check (or a
  // manual check fired before the destination was ever opened) must not be
  // lost to having arrived early. Same bind-then-replay shape as the window's.
  ApplyUpdateCheck(urnw::pages::Updates().Current());
}

// ---- the update checker (beta spec §5) --------------------------------------

void DeveloperPage::ApplyUpdateCheck(UpdateChecker::Snapshot const& snap) {
  using Outcome = UpdateChecker::CheckOutcome;
  if (!updateCheckText_) return;  // the intro card is not built yet
  // Version strings and codes are DATA (release grammar / decimal), so the
  // composition around the Dev() labels hides no literal from the store.
  std::wstring text;
  switch (snap.lastCheck) {
    case Outcome::NeverRan:
      break;  // nothing to report; the line stays collapsed
    case Outcome::InFlight:
      text = DevW("dev_update_checking", L"Checking for updates…");
      break;
    case Outcome::NoUpdate:
      text = DevW("dev_update_none", L"No update: this build is current") +
             L" (" + Widen(urnw::version::kString) + L"; " +
             DevW("dev_update_newest_seen", L"newest release seen:") + L" " +
             (snap.newestCode ? L"v" + snap.newestVersion
                              : DevW("adv_none", L"none")) +
             L")";
      break;
    case Outcome::UpdateFound:
      text = DevW("dev_update_found_label", L"Update found:") + L" v" +
             snap.newestVersion;
      break;
    case Outcome::DevBuild:
      text = DevW("dev_update_newest_release_is",
                  L"Newest release is") +
             L" v" + snap.newestVersion + L" — " +
             DevW("dev_update_dev_build_note",
                  L"this is a dev build (code 0), which never self-updates");
      break;
    default:  // Failed
      text = DevW("dev_update_check_failed",
                  L"The update check failed — see the app log.");
      break;
  }
  // A newer release the feed holds back until it has been out for a day:
  // "this build is current" alone would not be the whole answer. It names the
  // earliest time and promises none: a later build that reaches its day at the
  // same midnight is offered instead. Not after a failed check, when the time
  // would be an earlier check's (NamesWaiting). The version and the time are
  // data; the sentence has no store id yet, and is one format string so that
  // its key takes its place as written.
  if (UpdateChecker::NamesWaiting(snap)) {
    if (!text.empty()) text += L"\n";
    text += std::format(L"v{0} is published and is offered no earlier than {1}",
                        snap.waitingVersion, UpdateChecker::LocalDateTime(snap.waitingFromUnix));
  }
  // The connect screen's warning, here too: no check has worked for 72 hours.
  // The date is data; the sentence has no store id yet.
  if (snap.checkStale) {
    if (!text.empty()) text += L"\n";
    text += L"Couldn't check for updates since " +
            UpdateChecker::LocalDate(snap.lastSuccessUnix);
  }
  updateCheckText_.Text(hstring{text});
  updateCheckText_.Visibility(text.empty() ? Visibility::Collapsed
                                           : Visibility::Visible);
}

// ---- apply -----------------------------------------------------------------

void DeveloperPage::ApplySnapshot(ReliabilitySnapshot const& snap) {
  if (!built_) return;
  // --preview-ui only. Selecting the destination starts the poll, and the poll
  // in a preview run reads an EMPTY snapshot off a nonexistent device; it is
  // delivered asynchronously, so it lands after the synthetic one and hides
  // everything again. (Observed: the screen went back to "Connect to use these
  // tools" ~20ms after the preview data was applied.) Once preview data is in,
  // it owns the surface.
  if (previewData_) return;
  ApplySnapshotNow(snap);
}

void DeveloperPage::ApplySnapshotNow(ReliabilitySnapshot const& snap) {
  ApplyConnection(snap);
  ApplyMetrics(snap.metrics);
  ApplyExits(snap);
}

void DeveloperPage::ApplyConnection(ReliabilitySnapshot const& snap) {
  // Three different reasons there is nothing to read, and a diagnostic screen is
  // the one place that must not collapse them into one sentence. This is what
  // ReliabilitySnapshot::haveDevice and remoteConnected are for. The settings are
  // null while there is no connection to measure.
  const bool connected = snap.settings.has_value();
  connectHint_.Text(
      !snap.haveDevice
          ? Dev("dev_no_device", L"No session. Sign in and connect to use these tools.")
          : (!snap.remoteConnected
                 ? Dev("dev_service_detached",
                       L"The URnetwork service is not attached, so the live connection "
                       L"cannot be read.")
                 : (connected ? hstring{}
                              : Dev("developer_disconnected", L"Connect to use these tools."))));
  connectHint_.Visibility(connected ? Visibility::Collapsed : Visibility::Visible);
  for (auto const& card : deviceCards_)
    card.Visibility(snap.haveDevice ? Visibility::Visible : Visibility::Collapsed);
}

void DeveloperPage::ApplyMetrics(std::optional<urnet::ReliabilityMetrics> const& metrics) {
  if (metricRows_.size() < 13) return;
  const urnet::ReliabilityMetrics m = metrics.value_or(urnet::ReliabilityMetrics{});
  auto set = [&](size_t index, std::wstring const& text) {
    metricRows_[index].value.Text(hstring{text});
    metricRows_[index].root.Visibility(Visibility::Visible);
  };
  auto hide = [&](size_t index) {
    metricRows_[index].root.Visibility(Visibility::Collapsed);
  };

  set(0, std::format(L"{}", m.FlowsOpened));
  set(1, std::format(L"{}", m.DialFailuresIntercepted));
  set(2, std::format(L"{}", m.FlowsReraced));
  set(3, std::format(L"{} sent / {} answered", m.ProbesSent, m.ProbesAnswered));
  set(4, std::format(L"{} sent / {} acquitted", m.BusyProbesSent, m.BusyProbesAcquitted));
  set(5, std::format(L"{} / {}", m.VerdictsHeldUplinkStale, m.VerdictsHeldTransportDown));

  // Three counters that are rare and device-specific: a zero is noise, not a
  // measurement, so the row only appears once it has fired.
  if (0 < m.RemovalsDeferred) set(6, std::format(L"{}", m.RemovalsDeferred)); else hide(6);
  if (0 < m.SchedulerPausesDetected)
    set(7, std::format(L"{}", m.SchedulerPausesDetected));
  else
    hide(7);
  if (0 < m.FlowsRebound)
    set(8, std::format(L"{} ({} accepted / {} re-dialed)", m.FlowsRebound, m.RebindsAccepted,
                       m.RebindsRedialed));
  else
    hide(8);

  // The loss numbers mean nothing until something has failed, and a column of
  // zeros reads as "nothing is wrong" rather than "nothing has been measured".
  const bool anyLoss = 0 < m.ExitLossEvents;
  noFailures_.Visibility(anyLoss ? Visibility::Collapsed : Visibility::Visible);
  if (!anyLoss) {
    for (size_t i = 9; i < 13; ++i) hide(i);
    return;
  }
  set(9, std::format(L"{} per failure", FormatBlastRadius(m.MeanFlowsLostPerExitLoss)));
  set(10, std::format(L"{} connections", m.MaxFlowsLostInOneEvent));
  set(11, std::format(L"avg {}, worst {}", FormatDurationMillis(m.RecoveryMeanMillis),
                      FormatDurationMillis(m.RecoveryMaxMillis)));
  set(12, std::format(L"{} of {}", m.RecoveryMissed, m.FlowsLostToExit));
}

void DeveloperPage::ApplyExits(ReliabilitySnapshot const& snap) {
  // Rebuild the ROWS only when the set of exits changes; update the CELLS every
  // time. The first version keyed the rebuild on a signature that included
  // FlowCount, which moves constantly on a live session — so every 5s poll tore
  // down and rebuilt the table. Identity is the client-id sequence; everything
  // else is a text write into a cell that is already there.
  std::wstring identity;
  for (auto const& e : snap.exits) {
    if (!e.ClientId || e.ClientId->empty()) continue;  // no identity, no row
    identity += urnw::Widen(*e.ClientId) + L";";
  }
  if (!exitsIdentity_ || *exitsIdentity_ != identity) {
    exitsIdentity_ = identity;
    exitRows_.clear();
    exitsBody_.Children().Clear();
    if (identity.empty()) {
      exitsBody_.Children().Append(
          MakeText(Dev("dev_no_exits", L"No exits. Connect first."), 13, MutedBrush(), true));
    }
    for (auto const& e : snap.exits) {
      // No client id means no stable identity and nothing to name the row with.
      // Drop it rather than mint a label.
      if (!e.ClientId || e.ClientId->empty()) continue;
      const std::string clientId = *e.ClientId;
      Grid row = MakeTableRow(kExitColumns);
      ExitRow cells;
      cells.clientId = clientId;
      cells.root = row;

      auto mono = MakeText(hstring{ShortId(clientId)}, 13, colors::TextBrush());
      mono.FontFamily(FontFamily{L"Consolas"});
      PutCell(row, 0, mono);
      cells.window = MakeText(hstring{}, 12, MutedBrush());
      PutCell(row, 1, cells.window);
      cells.tier = MakeText(hstring{}, 12, MutedBrush());
      PutCell(row, 2, cells.tier);
      cells.flows = MakeText(hstring{}, 12, MutedBrush());
      PutCell(row, 3, cells.flows);
      cells.dials = MakeText(hstring{}, 12, MutedBrush());
      PutCell(row, 4, cells.dials);
      cells.state = MakeText(hstring{}, 12, MutedBrush(), true);
      PutCell(row, 5, cells.state);
      exitsBody_.Children().Append(row);
      exitRows_.push_back(std::move(cells));
    }
  }

  // Cell values, every poll. exitRows_ is in the same order as the exits that
  // have an id, which is what identity is built from, so index tracks.
  size_t i = 0;
  for (auto const& e : snap.exits) {
    if (!e.ClientId || e.ClientId->empty()) continue;
    if (i >= exitRows_.size()) break;
    auto const& cells = exitRows_[i++];
    cells.window.Text(hstring{e.WindowType.empty() ? std::wstring{L"auto"}
                                                   : urnw::Widen(e.WindowType)});
    // tier N->M when live demotion has moved it
    cells.tier.Text(hstring{e.Tier < e.EffectiveTier
                                ? std::format(L"{}\u2192{}", e.Tier, e.EffectiveTier)
                                : std::format(L"{}", e.Tier)});
    cells.flows.Text(hstring{std::format(L"{}", e.FlowCount)});
    cells.dials.Text(hstring{std::format(L"{}", e.DialFailureCount)});
    cells.dials.Foreground(0 < e.DialFailureCount ? colors::DangerBrush() : MutedBrush());

    // The state line, joined the way iOS joins it. WarningCause is passed
    // through VERBATIM so a new go-side cause renders without an app update.
    std::vector<std::wstring> state;
    if (e.Quarantined) {
      state.push_back(DevW("dev_state_benched", L"benched"));
    } else if (e.Warning) {
      state.push_back(e.WarningCause.empty() ? DevW("dev_state_warned", L"warned")
                                             : urnw::Widen(e.WarningCause));
    }
    if (e.Done) state.push_back(DevW("dev_state_done", L"done"));
    if (e.P2pOnly) state.push_back(DevW("dev_state_p2p", L"p2p"));
    // absence of `proven` means "not yet proven", never "bad"
    if (e.Proven) state.push_back(DevW("dev_state_proven", L"proven"));
    // the provider's security rules generation, once its first diagnostics
    // arrive. An exit with a lower number than the others runs older rules
    if (auto policy = developerexit::PolicyGenerationOf(e)) {
      state.push_back(policy->generation
                          ? urnw::Format("dev_exit_policy_generation", *policy->generation)
                          : urnw::Localized("dev_exit_policy_generation_unknown"));
    }
    std::wstring joined;
    for (auto const& part : state) {
      if (!joined.empty()) joined += L" \u00B7 ";  // middle dot
      joined += part;
    }
    cells.state.Text(hstring{joined});
    cells.state.Foreground(e.Quarantined || e.Warning ? colors::DangerBrush() : MutedBrush());
  }

  // ---- destinations ----
  // Same split: the destination ip sequence is the identity, the exit and the
  // flow count are cells. A live session churns it faster than the exits table
  // and a full rebuild every poll would make it unreadable.
  std::wstring dstIdentity;
  for (auto const& d : snap.destinationExits) dstIdentity += urnw::Widen(d.DestinationIp) + L";";
  if (!destinationsIdentity_ || *destinationsIdentity_ != dstIdentity) {
    destinationsIdentity_ = dstIdentity;
    destinationRows_.clear();
    destinationsBody_.Children().Clear();
    if (snap.destinationExits.empty()) {
      destinationsBody_.Children().Append(MakeText(
          Dev("dev_no_destinations", L"No destinations yet."), 13, MutedBrush(), true));
    }
    for (auto const& d : snap.destinationExits) {
      Grid row = MakeTableRow({-3, -2, -1});
      auto ip = MakeText(hstring{urnw::Widen(d.DestinationIp)}, 13, colors::TextBrush());
      ip.FontFamily(FontFamily{L"Consolas"});
      PutCell(row, 0, ip);
      DestinationRow cells;
      cells.exit = MakeText(hstring{}, 12, MutedBrush());
      cells.exit.FontFamily(FontFamily{L"Consolas"});
      PutCell(row, 1, cells.exit);
      cells.flows = MakeText(hstring{}, 12, MutedBrush());
      PutCell(row, 2, cells.flows);
      destinationsBody_.Children().Append(row);
      destinationRows_.push_back(std::move(cells));
    }
  }
  for (size_t j = 0; j < snap.destinationExits.size() && j < destinationRows_.size(); ++j) {
    auto const& d = snap.destinationExits[j];
    destinationRows_[j].exit.Text(hstring{
        d.ClientId && !d.ClientId->empty() ? ShortId(*d.ClientId) : std::wstring{L"\u2014"}});
    destinationRows_[j].flows.Text(hstring{std::format(L"{}", d.FlowCount)});
  }
}

}  // namespace urnw
