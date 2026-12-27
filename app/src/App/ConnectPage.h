// The connect drawer (macOS ConnectActions parity): status line and connect
// button, the selected-provider row, live stats, the performance / provide
// controls, the three stats cards over live SDK feeds, the DNS summary and the
// ad/tracker blocker — plus the ContentDialog sheets those cards open.
//
// Split out of MainWindow.xaml.cpp. SDK listener callbacks are marshalled onto
// the UI thread through a DispatcherQueue captured here plus the window's weak
// reference; nothing in this page holds a strong ref across a callback, and no
// UI is touched off the UI thread.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>  // ConnectionRowEntry's Ellipse

#include "AdvancedSheet.h"
#include "ConnectCanvas.h"
#include "ConnectPillStackPresentation.h"
#include "ExtenderPanel.h"
#include "FreeRefreshTicker.h"
#include "IpFamilyStatusRow.h"
#include "LocationSheets.h"
#include "ProviderLocationsSheet.h"
#include "SdkHost.h"
#include "ServiceSetup.h"
#include "OptimizeRow.h"
#include "SlowInternetPill.h"
#include "StatsSheets.h"
#include "SeedOrder.h"
#include "TapSequenceGate.h"
#include "TransferChart.h"
#include "TransportBar.h"
#include "UpdateChecker.h"
#include "UrComponents.h"  // kit::PaneListRowButton (the selectable activity row)

namespace winrt::URnetwork::implementation {
struct MainWindow;
}

namespace urnw {

class ExcludedExitLocationsSheet;  // SettingsSheets.h: the Advanced row opens it

class ConnectPage {
 public:
  explicit ConnectPage(winrt::URnetwork::implementation::MainWindow& window);
  ~ConnectPage();

  // charts, SDK feed subscriptions and the drawer clock
  void Initialize();
  // A tunnel runs or connects, or the machine is still captured: the connect
  // button's Disconnect question (ConnectActionIsDisconnect), asked by Buy data,
  // which disconnects first (DataPlanAlerts.h BuyDataDisconnectsFirst).
  bool TunnelHoldsTraffic() const { return ConnectActionIsDisconnect(); }
  void SetPresentationActive(bool active);
  void ApplyStrings();
  // Advanced Mode changed (D5). The sibling of ApplyStrings: one call, after
  // which every surface on this page has re-read itself in the new mode. Home's
  // two readings are
  //
  //   Normal    the activity rows are static, the third pane is the statistics
  //             pane, and the session figures are the five a user cares about.
  //   Advanced  every activity row is SELECTABLE and the third pane leads with a
  //             connection inspector for the selection; the session figures gain
  //             the raw pre-clamp status and the session mode; contract rows show
  //             full client ids.
  //
  // Cheap and idempotent: it re-renders from the caches this page already holds
  // and issues no RPC of its own.
  void ApplyAdvancedMode(bool on);

  // The statistics pane's fold state, pushed by MainWindow::ApplyBreakpoint
  // (its connectThree gate, inverted - the window computes the one gate, this
  // page renders it, the same push shape as ApplyAdvancedMode above). While
  // pane C is folded its sheet doors would fold with it, so the fold-gated
  // section in pane A (BuildFoldDoors) shows instead: the fold rule bars a
  // foldable pane from owning content with no second door.
  void ApplyPaneCFolded(bool folded);
  // How many of the three panes are on screen (1 to 3), pushed by
  // MainWindow::ApplyBreakpoint beside ApplyPaneCFolded: the slow-internet
  // pill rides the rightmost visible pane's header, so it stays top right.
  void ApplyPaneCount(int panes);

  // ---- window-level relays ----
  // The device's transport delay (SlowInternet.h), nullopt while unavailable,
  // relayed by AppController while the window presents and replayed on show:
  // the slow-internet pill follows it directly.
  void ApplyTransportDelay(std::optional<urnw::slow::Reading> const& reading);
  void ApplyStats(urnw::LiveStats const& stats);
  // A start waiting on its balance shows as connecting until the gate answers
  // it (StartConnectWait.h): Admitted keeps that state into its connect, Ended
  // goes back to the last reported status.
  void OnStartWaitChanged(urnw::StartWaitChange change);
  // A connect or disconnect tap the session slot recorded shows its state at
  // once, held until a stats push read after it settled (TapHold.h).
  void OnTapRecorded(std::uint64_t gesture, urnw::taphold::Kind kind);
  // The provider extender row under the provide group (connect/EXTENDER.md N7).
  // MainWindow hands every pushed status here and to the Earnings page, as it
  // hands the live stats to both.
  void ApplyExtenderProvideState(urnw::ExtenderProvideStatusView const& view);
  // The provider transport policy in force, as the settings listener last pushed
  // it (nullopt: unknown, and the editor opens on the SDK default). The Earnings
  // provider transport sheet opens on it rather than reading the device on the
  // UI thread.
  std::optional<urnet::TransportSettings> const& ProviderTransportSettings() const {
    return providerTransportSettings_;
  }
  void SetConnectedUi(bool connected);
  // network name off the stored jwt, for the idle "{name} is ready to connect"
  // copy; re-renders the status line
  void SetNetworkIdentity(std::string const& networkName, bool guestMode);
  void ResyncDrawer();     // seed the caches/panes from SdkHost snapshots
  void AnimateDrawerIn();  // the entrance; see the definition
  // --preview-ui + URNETWORK_PREVIEW_SAMPLE only: synthetic rows for the panes,
  // so a review build shows the layout FULL rather than four empty states. Two
  // gates, like PreviewHeroActive, and it writes only this page's own caches —
  // no Sdk() call, no network, no stored state. Called from MainWindow's
  // preview entry beside PreviewSampleStatusStrip.
  void ApplyPreviewSample();

  // The service-setup banner (beta spec §3): the one writer of ServiceSetupBar.
  // MainWindow owns the snapshot and pushes every change through here, the way
  // UpdateBalanceWarning pushes the balance InfoBar's gate — this only renders.
  // Running / ConsoleMode / Unknown all close the bar: the healthy state needs
  // no banner, a developer console must not be interfered with, and no
  // evidence means no claim.
  void ApplyServiceSetup(urnw::ServiceSetup::Snapshot const& snap);

  // The update banner (beta spec §5): UpdateBar, pinned under the connect
  // pane's scroller, with ServiceSetupBar's one-writer discipline — MainWindow
  // owns the snapshot copy and pushes every change through here, to
  // RenderUpdateBanner. Collapsed while closed.
  void ApplyUpdateChecker(urnw::UpdateChecker::Snapshot const& snap);
  // The one renderer of both update banners: the connect screen's UpdateBar
  // (above) and the sign-in screen's SignedOutUpdateBar (MainWindow's update
  // fan-out), so the two never say different things. Phase::None closes the
  // bar, unless no check has worked for 72 hours, which it says; everything
  // else renders one of the five standing states (offer / in-flight / manual
  // finish / failure / the update helper's report). The bar's content is its
  // row, which MainWindow builds: the action button, then Later.
  static void RenderUpdateBanner(winrt::Microsoft::UI::Xaml::Controls::InfoBar const& bar,
                                 urnw::UpdateChecker::Snapshot const& snap);
  // The report's title, message and severity.
  static winrt::Microsoft::UI::Xaml::Controls::InfoBarSeverity ApplyUpdateResult(
      urnw::UpdateChecker::Snapshot const& snap, winrt::hstring& title, std::wstring& message);

  // Status line + status dot + hero canvas + connect button, from connectStatus_
  // (the SDK), connected_ (the service tunnel) and the window's balance state.
  // The single place any of them is written. Public because the balance inputs
  // live on MainWindow: UpdateBalanceWarning calls this so the hero's error and
  // processing states and the InfoBar can never disagree.
  void ApplyConnectStatus();
  // The pill stack (BuildPillStack) from what this page shows now: asks the
  // sdk again, draws what changed and places it. Public because the plan lives
  // on MainWindow: OnBalanceChanged calls it, as the mode pill is UR Pro's.
  // UI thread.
  void ApplyPillStack();
  // the out-of-balance banner's message (ApplyConnectStatus, then once per
  // displayed minute of the free refresh countdown while it is open)
  void ApplyBalanceWarningMessage();

  // ---- XAML event handlers (forwarded from MainWindow) ----
  void OnConnectToggle(winrt::Windows::Foundation::IInspectable const&,
                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the failed state's Disconnect beside Retry: disconnects, and never
  // reconnects after it
  void OnConnectFailedDisconnect(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnConnectionModeChanged(
      winrt::Microsoft::UI::Xaml::Controls::SelectorBar const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectorBarSelectionChangedEventArgs const&);
  void OnProvideModeChanged(
      winrt::Microsoft::UI::Xaml::Controls::SelectorBar const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectorBarSelectionChangedEventArgs const&);
  // the extender switch: writes the setting through the device and paints the
  // row's guess until the next pushed status (N7)
  void OnExtenderToggled(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the lag.dev speed tests switch under it (lag.dev/PLAN.md C4): writes the
  // measurements setting through the device and holds its new position until
  // the next pushed status
  void OnSpeedTestsToggled(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the router port mapping switch under that (connect EXTENDER.md S8): writes
  // the setting through the device and holds its new position until the next
  // pushed status
  void OnPortMappingToggled(winrt::Windows::Foundation::IInspectable const&,
                            winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnFixedIpToggled(winrt::Windows::Foundation::IInspectable const&,
                        winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnStrongAnonToggled(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnBlockerToggled(winrt::Windows::Foundation::IInspectable const&,
                        winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnClientStatsCardClick(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnLocalStatsCardClick(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnDnsCardClick(winrt::Windows::Foundation::IInspectable const&,
                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the two choices of the no-post-quantum-exits notice (owner, 2026-11-24)
  void OnPostQuantumNoticePickLocation(winrt::Windows::Foundation::IInspectable const&,
                                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnPostQuantumNoticeTurnOff(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnLocationRowClick(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnPeersLineClick(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the Advanced row -> its editor (AdvancedSheet.h); the Get Pro under the
  // row's exit filter status -> the upgrade flow
  void OnAdvancedRowClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnAdvancedGetPro(winrt::Windows::Foundation::IInspectable const&,
                        winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // "Connected to N providers" -> the globe sheet.
  void OnProviderCountClick(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the inspector's "clear the selection" action (Advanced Mode)
  void OnInspectorClear(winrt::Windows::Foundation::IInspectable const&,
                        winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

 private:
  // The SDK's own connection status (ConnectViewController.getConnectionStatus,
  // surfaced as LiveStats.connectionStatus). Mirrors android's
  // ui/shared/models/ConnectStatus. This is a DIFFERENT signal from the service
  // tunnel state that drives connected_: the tunnel says whether packets can
  // flow, this says what the connect controller is doing about it, and only this
  // one has a "connecting" value to show.
  // Failed mirrors the SDK's CONNECT_FAILED (the window honesty layer's
  // terminal outcome); an old SDK never emits it and the parse falls through
  // to Disconnected exactly as before.
  enum class ConnectStatus { Disconnected, Connecting, DestinationSet, Connected, Failed };

  static ConnectStatus ParseConnectStatus(std::string const& value);
  // What the connect button does right now, from the ONE shared rule in
  // Common/ConnectAction.h: the action is Disconnect whenever there is anything
  // for a disconnect to DO — the SDK is driving something, OR this machine is
  // captured (routes installed, or a firewall policy in force). The tray asks
  // the same question of the same predicate.
  bool ConnectActionIsDisconnect() const;
  // The service facts the shared rule needs, from the window's one cache. The
  // string_view points into that cache, which outlives every call here.
  urnw::gesture::ServiceFacts CurrentServiceFacts() const;
  // The health state this page would RENDER right now: health_ reconciled
  // against the SDK's own connect status. Factored out of ApplyConnectStatus so
  // the button label and the status line cannot be computed from two different
  // readings of the same instant.
  urnw::health::State RenderHealth() const;
  // The main control for this instant: the SDK's rule
  // (urnet::connectMainControlFor; owner, 2026-12-08: "Fix now, through the
  // SDK"), asked with what this page renders and this platform's facts — the
  // failed state (RenderHealth), the gesture predicate (a session or a
  // captured machine to stop) and the balance states. The button, the hero and
  // a press read this one value.
  urnet::ConnectMainControl MainControl() const;
  // The SDK's connection status as this page renders it, for the SDK's rules
  // that read one (the pill stack's notices and post-quantum pill):
  // Disconnected while the page renders the disconnected state (RenderHealth
  // Disconnected or NoService, the armed "Blocked - kill switch on" line
  // included), else the controller's status it holds (connectStatus_).
  std::string RenderedConnectionStatus() const;
  // The connect action's two forms (App.xaml UrPaneActionPrimaryStyle /
  // ...SecondaryStyle): filled blue while there is something to do, outlined
  // once the tunnel is up. Called only from ApplyConnectStatus, which is the
  // single place the connect state is rendered.
  void ApplyConnectButtonStyle(std::wstring_view key);

  void BuildCharts();
  void BuildHero();        // the ConnectCanvas plus the hero's desktop affordances
  // The fold-gated sheet doors at the foot of pane A (the fold rule; see
  // ApplyPaneCFolded above). Idempotent - ApplyStrings calls it on every pass
  // and then re-strings the rows like every other label.
  void BuildFoldDoors();
  // --preview-ui + URNETWORK_PREVIEW_HERO only: a locally generated grid and a
  // state walk, so the hero's populated states can be looked at without a
  // session. Makes no network request of any kind — nothing here touches Sdk().
  bool PreviewHeroActive() const;
  void PreviewHeroTick();
  void WireDrawerFeeds();  // SdkHost push handlers -> UI thread -> caches/cards
  void SeedConnectControls();  // performance profile + blocker toggle state
  void PushPerformanceSettings();
  // Non-const: reads the ConnectionModeBar / ModeWebItem / ModeStreamingItem x:Name
  // accessors, which C++/WinRT generates as non-const members of the .xaml.g.h base.
  urnw::ConnectionMode SelectedMode();
  // provide control mode picker <-> the SDK's mode string (same non-const note)
  std::string SelectedProvideMode();
  void ApplyDnsCard(std::optional<urnet::DnsResolverSettings> const& settings);
  // The dns card's selection row ("DNS: AdGuard DNS · Ad blocking"), the status
  // line of a provider that isn't answering with its two actions, or the notice
  // of a provider an update removed, and the pill over the card, all from the
  // sdk's summaries of dnsSettings_ and dnsStatus_ (connect ADBLOCK3RD F1, F2,
  // C8). Recomputed on dns-setting changes (ApplyDnsCard), status pushes,
  // connected-country changes (ApplyStats) and language changes (ApplyStrings).
  void ApplyDnsSummary();
  // The card's "Use URnetwork DNS": default saved over the settings shown.
  void OnDnsUseDefault();
  // the row's automation name: the label plus the provider it names
  void ApplyLocationRowName();
  // The selected location's favorite star (sdk exit_location_preferences.go):
  // filled when it is a favorite, hidden for best available. A stayed-on exit
  // is kept this way too.
  void ApplyFavoriteStar();
  void ToggleFavorite();
  void ApplySplitRuleCount();
  void ApplyBlockerUi(bool on);
  // The extender row, its description and its switch, from extenderProvideView_:
  // the one writer of all three (N7), and through ApplySpeedTestsRow and
  // ApplyPortMappingRow of the two rows under them.
  void ApplyExtenderProvideRow();
  // The lag.dev speed tests row and its switch, from extenderProvideView_: shown
  // only beside the Extender switch, and only where its own write has a taker
  // (SpeedTestsRowModelFor). Hidden, never disabled (N1).
  void ApplySpeedTestsRow();
  // The router port mapping row, its switch and the status line under its
  // description, from extenderProvideView_: shown only under the speed tests
  // switch, and only where its own write has a taker (PortMappingRowModelFor).
  // Hidden, never disabled (N1).
  void ApplyPortMappingRow();
  // The sharing limits under the provide group (sdk provide_share.go; owner,
  // 2026-11-28): the group, its two pickers and the line under them, from
  // provideShareStatus_, the one writer of all of them. Hidden, never disabled,
  // as the extender rows are (N1), while there is no session's status: the
  // limits are read and written through the session's device. `restring`
  // rebuilds the pickers' choices in a new language.
  void ApplyProvideShareRows(bool restring);
  // A picker's choice: written through SdkHost with the other limit as the
  // device holds it, and kept as the page's guess until the next pushed status.
  void OnProvideShareSpeedChanged();
  void OnProvideShareMonthlyChanged();
  // R3: the activity pane's list vs its empty state. The empty state is a
  // centred line INSIDE the full-height pane, not a card, so this only swaps
  // which of the two is drawn in that same area.
  void ApplySessionCardsVisibility(bool connected);

  // ---- R3: the pane lists ---------------------------------------------------
  // The three dense, uniform-row lists the pane shell put where the cards were.
  // Each renders its host StackPanel from this page's cached feed, and every
  // row in a list is the same height as every other row in it.
  //
  //   activity pane     ApplyConnectionsList  the routing decisions (block
  //                                           actions): verdict, host, bytes.
  //                                           INCREMENTAL: rows are keyed by
  //                                           BlockActionItem::id and updated
  //                                           in place - a feed push inserts
  //                                           the new rows at the top, rewrites
  //                                           the rest, trims past the 200-row
  //                                           cap, and never Clear()s, so the
  //                                           scroller's offset survives every
  //                                           push. resetScroll is for the
  //                                           filter controls: a changed filter
  //                                           is a new result set and reads
  //                                           from the top. Group-by-host folds
  //                                           the same filtered feed into one
  //                                           row per display host, keyed by
  //                                           the host - a second payload over
  //                                           the SAME pass, not a second list.
  //   statistics pane   ApplySessionRows      the session figures, key/value
  //                     ApplyContractsList    one row per contract peer
  //                     ApplySplitRulesList   one row per split rule
  void ApplyConnectionsList(bool resetScroll = false);
  void ApplySessionRows();
  // Advanced Mode's two rows after them, label and value
  void AddAdvancedSessionFigures(std::vector<std::pair<winrt::hstring, winrt::hstring>>& figures);

  // ---- the connections filter row + relative time ---------------------------
  // The verdict filter: the same three-way verdict the rows print (blocked /
  // tunnelled / sent AROUND the tunnel) plus All. Applied view-side over the
  // cached blockActions_ - no Sdk() read - so the filter and the push path can
  // never disagree about the feed, and a filter change re-evaluates membership
  // through the same incremental pass a push uses.
  enum class ConnectionVerdictFilter { All, Blocked, Tunnelled, Bypassed };
  static bool VerdictPassesFilter(ConnectionVerdictFilter filter,
                                  urnw::BlockActionItem const& action);
  // The host/IP substring: case-insensitive over every identity field the row
  // or the inspector can print (hosts, ips, and the override-matched variants).
  static bool ConnectionQueryPasses(std::string const& query,
                                    urnw::BlockActionItem const& action);
  // One host's aggregate of the FILTERED feed (group-by-host). The fold key is
  // the display host (BlockActionTitle's precedence: first matched host, else
  // host, else ip), the verdict is the precedence the row dots already print -
  // blocked if ANY decision in the group blocked, else bypassed if any went
  // around the tunnel, else tunnelled - the counters are the sums, and the time
  // is the LATEST decision's, which is also the group's sort order.
  struct ConnectionGroup {
    std::string host;
    int64_t connections = 0;
    int64_t byteCount = 0;
    int64_t packetCount = 0;
    int64_t latestMillis = 0;
    bool anyBlocked = false;
    bool anyLocal = false;
    // the newest decision in the group: the row menu's quick actions read its
    // override id for QuickActionFor's `decided` fallback, the way a flat row
    // reads its own action.
    urnw::BlockActionItem const* latest = nullptr;
  };
  // The filtered feed folded by host. The ONE fold: ApplyConnectionsList
  // renders it and a group row's menu re-reads it, so the two can never
  // disagree about what a group holds.
  std::vector<ConnectionGroup> FoldConnectionGroups() const;
  // The reconcile's unit: ONE routing decision, or one host group. Exactly one
  // of the two pointers is set, and that pointer IS the row's kind.
  struct ConnectionViewItem {
    urnw::BlockActionItem const* action = nullptr;
    ConnectionGroup const* group = nullptr;
  };
  // One row of the activity list as it stands on screen: the elements both
  // modes share (root, dot, title, meta) plus, in Advanced Mode, the selectable
  // row kept whole for SetPaneListRowSelected. The cached counters let the 1s
  // clock re-render the relative-time prefix without a feed push. `group`
  // marks the entry model's second kind: a host aggregate (id = the host)
  // rather than one routing decision (id = BlockActionItem::id).
  struct ConnectionRowEntry {
    std::string id;
    bool group = false;       // a host aggregate row, keyed by host
    bool selectable = false;  // root is a Button (Advanced Mode), else a Border
    winrt::Microsoft::UI::Xaml::UIElement root{nullptr};
    winrt::Microsoft::UI::Xaml::Shapes::Ellipse dot{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock title{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock meta{nullptr};
    urnw::kit::PaneListRowButton button{};  // valid only when selectable
    int64_t timeMillis = 0;
    int64_t byteCount = 0;
    int64_t packetCount = 0;
    int64_t groupConnections = 0;  // the fold count; group rows only
  };
  ConnectionRowEntry BuildConnectionRow(ConnectionViewItem const& item);
  void UpdateConnectionRow(ConnectionRowEntry& entry, ConnectionViewItem const& item);
  // the search row (kit::MakePaneSearchRow, NetworkPage::Build parity), once
  void BuildConnectionsFilter();
  // verdict bar change -> verdictFilter_ -> incremental re-evaluation
  void OnConnectionsVerdictChanged();
  // group-by-host switch change -> connectionsGrouped_ -> the same pass
  void OnConnectionsGroupToggled();
  // The clear-filters button (visible only while any of the three controls is
  // off its default): one click puts the verdict bar, the search text and the
  // group fold back to their defaults and re-runs the ONE incremental pass -
  // a filter change is a new result set, and three at once are no different.
  void OnConnectionsClearFilters();
  // The verdict ratio bar under the connections group header (markup's
  // ConnectionsVerdictRatio): the session's allowed / blocked proportions from
  // BlockStats plus the bypassed-local third counted over the cached
  // blockActions_ window. Recomputed only on the feed pushes that already
  // rebuild the header count - three star-weight writes, never a rebuild, so
  // the strip costs nothing per frame.
  void ApplyVerdictRatioBar();
  // A group row's click, and the whole of its interaction: fill the search box
  // with the group's host and leave group mode, so the group expands IN PLACE
  // through the filter that already exists. Not a selection (a group has no
  // one connection to inspect) and not a nested list.
  void DrillIntoConnectionGroup(std::string const& host);
  // Re-render every row's relative-time prefix on the 1s divider: a repaint of
  // one TextBlock per row, never a rebuild.
  void RefreshConnectionRowTimes();
  // The small-height scroll escape for pane B (the markup comment on
  // ActivityBodyScroll has the rule): pin the body under the filter rows at
  // its scroller's viewport height, floored at kActivityBodyMinHeight, so the
  // outer scroller engages only when the window is too short for the fixed
  // blocks AND the list together. The same viewport drives the Remote chart's
  // flex (kRemoteChartMinHeight..kRemoteChartMaxHeight).
  void ApplyActivityBodyHeight();
  // pane C's chart flex (the markup comment on PaneCBody has the rule): pin
  // the body grid's MinHeight to its scroller's viewport, so the two star
  // chart rows have leftover to share exactly while the content is shorter
  // than the pane.
  void ApplyPaneCBodyHeight();

  // ---- D5: the connection inspector -----------------------------------------
  //
  // Advanced Mode turns the activity pane's rows into a SELECTION and the third
  // pane into the detail for it. Everything the inspector prints comes from a
  // feed this page or SdkHost already holds — nothing here fabricates a field
  // the SDK cannot supply, and the fields it CANNOT supply (protocol, port,
  // per-direction counters, ASN, per-connection duration) are absent rather than
  // guessed. See the report; they need bridging or upstream SDK work.
  //
  // Selection is held by the block action's ID, not by its index. The feed is
  // live and rows move on every push; an index selection follows the POSITION
  // and quietly starts inspecting a different connection, which is the worst
  // failure available to a tool whose whole job is to tell you what a given
  // connection is doing.
  void SelectConnection(std::string const& id);
  void ApplyInspector();
  // The selection in the CURRENT feed, or nullptr (nothing selected, or the
  // action aged out of the SDK's window). ApplyInspector and the three quick
  // action handlers all need exactly this lookup.
  const urnw::BlockActionItem* SelectedConnectionAction() const;
  // ---- the per-connection quick actions (Portmaster's observe-decide-rule) ---
  // One button pair (block/allow, bypass/tunnel) plus copy-details, rendered by
  // ApplyInspector from the sdk's quick actions for the connection
  // (SplitRulesViewController.QuickActionsFor, SdkHost::QuickActionsFor): the
  // sdk reads the live rules, decides whether a rule is in force (the button
  // is ON and the click removes it) or which rule a click creates (the inverse
  // of the verdict), and names it (SplitQuickLabel*). The app only draws.
  using InspectorQuickAction = urnw::SplitQuickActionState;
  void OnInspectorBlockToggle();
  void OnInspectorRouteToggle();
  void OnInspectorCopyDetails();
  // Execute a quick action's click against the LIVE rule state: the toggle's
  // off half removes the rule in force by id, the on half creates the rule
  // whose polarity is the inverse of the verdict, and both confirm through the
  // snackbar (Undo armed on a creation). Factored out of the inspector's
  // button handlers so the row context menu runs the SAME logic - the two
  // surfaces can never disagree about what a click does. `action` supplies the
  // verdict the create-half inverts (null tolerated; the create half no-ops).
  void RunBlockQuickAction(InspectorQuickAction const& state,
                           urnw::BlockActionItem const* action);
  void RunRouteQuickAction(InspectorQuickAction const& state,
                           urnw::BlockActionItem const* action);
  // Both of a quick action's clicks: the sdk's action runs, and the snackbar
  // says what it did, with Undo armed on a creation.
  void RunQuickAction(InspectorQuickAction const& state, urnw::BlockActionItem const* action,
                      bool blockKind);
  // The copy-details third of the same trio: the inspector's fields, in the
  // inspector's words, onto the clipboard.
  void CopyConnectionDetails(urnw::BlockActionItem const& action);
  // The row's right-tap menu (Advanced Mode, where rows are Buttons): the two
  // rule toggles and copy-details above, on the row under the pointer instead
  // of the selection. `key` is the row's reconcile key - the decision id, or
  // the host when `group` is set, in which case the menu rules on that host.
  void ShowConnectionRowMenu(winrt::Microsoft::UI::Xaml::FrameworkElement const& anchor,
                             std::string const& key, bool group);
  // the snackbar's Undo: removes the just-created rule
  void OnInspectorUndo();
  // Confirmation after a rule write. A creation's handle (SdkHost::
  // RunQuickAction) arms the Undo action; none shows the acknowledgement alone
  // (a removal, or a copy).
  void ShowInspectorRuleSnackbar(winrt::hstring const& message,
                                 std::shared_ptr<std::string> undoRule);
  // Paint a quick-action button for its state: outlined (the style's rest) when
  // a click would CREATE a rule, action-blue fill when one is in force - the
  // toggle on-state the switches already paint, on the button whose label
  // names the other side (the label changes word; the fill is a second
  // channel, never the only one).
  void ApplyQuickActionButton(winrt::Microsoft::UI::Xaml::Controls::Button const& button,
                              InspectorQuickAction const& state,
                              winrt::hstring const& label);
  // Paint the selected/unselected state across the rows already on screen,
  // without rebuilding them: a rebuild on every click loses focus mid-keyboard-
  // navigation, which makes the list unusable from the keyboard.
  void ApplyConnectionSelectionVisuals();
  // The exit a destination ip routed through, and that exit's health, joined out
  // of the reliability snapshot (DestinationExit.DestinationIp -> ClientId ->
  // Exit). Returns nullopt when the ip is not in the snapshot, which is the
  // normal case for a host whose addresses the block action never recorded.
  struct ExitRouting {
    std::string clientId;
    int32_t flowCount = 0;
    bool haveExit = false;  // the clientId was also found in the exits list
    int32_t tier = 0;
    int32_t effectiveTier = 0;
    int32_t exitFlowCount = 0;
    int32_t dialFailureCount = 0;
    bool quarantined = false;
    bool warning = false;
    std::string warningCause;
    bool proven = false;
    int64_t probeAgeSeconds = 0;
  };
  std::optional<ExitRouting> RoutingForAddresses(
      std::vector<std::string> const& addresses) const;
  // Refresh the exits / destination-exits cache the inspector joins against.
  //
  // ReadReliability() is several SYNCHRONOUS rpcs into the service, so it runs on
  // a background thread and marshals back — never on the UI thread. Driven from
  // the drawer clock at a low cadence and ONLY while Advanced Mode is on and the
  // window is presenting, because a background poll for a pane nobody is looking
  // at is the cost of the feature with none of the value.
  winrt::fire_and_forget RefreshExitRouting();
  // One contract's row as it stands on screen, in display order, keyed by its
  // peer's client id: a push updates the dot and the figures in place, and a
  // selection made in an Advanced row's id stays.
  struct ContractRowEntry {
    std::string clientId;
    urnw::kit::PaneListRow row;
  };
  ContractRowEntry BuildContractRow(std::string const& clientId);
  void UpdateContractRow(ContractRowEntry const& entry, urnw::ContractPeerRow const& peer);
  void ApplyContractsList();
  void ApplySplitRulesList();
  //   connect pane   ApplyPeersList  the other devices on this network. It is
  //                                  the only feed that belongs to the connect
  //                                  column, and without it that column is a
  //                                  fixed block of controls that ends two
  //                                  thirds of the way down a tall window.
  void ApplyPeersList();
  bool PeerListOff() const;
  winrt::Microsoft::UI::Xaml::FrameworkElement PeersOffRow(winrt::hstring const& sentence);

  bool PreviewSampleActive() const;
  // A minute of synthetic throughput ending NOW. Regenerated on a cadence from
  // OnChartTick, not pushed once: the charts hold a 60s window, so a single push
  // at startup has scrolled off the left edge by the time anyone looks at the
  // build, and the review screenshot is of three flat lines.
  void PreviewSampleCharts();
  void OnChartTick();
  winrt::fire_and_forget ShowClientContractsSheet();
  winrt::fire_and_forget ShowSplitRulesSheet();
  winrt::fire_and_forget ShowDnsSheet();
  // The transport settings editor (TRANSPORTSTATS), opened from the transport
  // distribution bar under the Remote chart with the CLIENT policy. The
  // provider policy has no surface on windows yet (there is no provider stats
  // pane), but the sheet and the SdkHost path are parameterized for it.
  winrt::fire_and_forget ShowTransportSettingsSheet(urnw::TransportSettingsKind kind);
  winrt::fire_and_forget ShowLocationChooserSheet();
  // The connected providers and where they are: globe + list, opened from the
  // "Connected to N providers" row (android ProviderLocationsScreen parity).
  winrt::fire_and_forget ShowProviderLocationsSheet();
  // drawer "N network peers" sub-label (req1); space-preserved (blank + Opacity
  // 0 when there are none) so the location row never jumps. A stats push hands
  // over its own readings (LiveStats::remoteConnected, connectedPeerCount);
  // without them the line asks SdkHost, whose reads take mutex_.
  struct PeerLineReading {
    bool remoteConnected = false;
    int64_t connectedPeerCount = 0;
    // LiveStats::providerOnlyPeers: with no session the count is the service's
    // provider-only device's, which discovers peers with no DeviceRemote
    bool providerOnlyPeers = false;
  };
  // Whether the line has a count to show: the device's rpc is attached, or the
  // provider-only device said how many devices are connected.
  static bool PeerDiscoveryLive(PeerLineReading const& reading) {
    return reading.remoteConnected || reading.providerOnlyPeers;
  }
  void ApplyPeerCount(std::optional<urnet::NetworkPeerList> const& peers,
                      std::optional<PeerLineReading> reading = std::nullopt);
  // The peers line's last reading: a stats snapshot's, with the remote half
  // updated by the remote-changed push. Unknown reads as detached, which the
  // line shows as discovery disabled until the first snapshot.
  PeerLineReading peerLine_;
  // The locations feed's last push, for the chooser sheet as it opens and for
  // a peers push (SdkHost's getter takes mutex_).
  // the locations feed's last push: the rows that show and the notice over them
  std::optional<urnet::LocationsSnapshot> locationsSnapshot_;
  // The drawer seed's reads against their listeners' pushes (SeedOrder.h).
  urnw::SeedOrder dnsOrder_;
  urnw::SeedOrder dnsStatusOrder_;
  urnw::SeedOrder clientTransportOrder_;
  urnw::SeedOrder providerTransportOrder_;
  urnw::SeedOrder blockerOrder_;
  // the extender panel's always use extenders switch: the device's answer
  // against the extender status, which carries the setting
  urnw::SeedOrder alwaysUseExtendersOrder_;

  winrt::URnetwork::implementation::MainWindow& w_;

  // the SERVICE tunnel is up (OnTunnelStateChanged, fed by both the SDK's
  // connect-location listener and the service pipe). Held for the
  // reconnect-tunnel affordance; NOT what the connect button reads -- see
  // ConnectActionIsDisconnect.
  bool connected_ = false;
  // the selection the favorite star stands for (ApplyStats), and whether it
  // showed it as a favorite
  std::optional<urnet::ConnectLocation> starLocation_;
  bool favoriteShown_ = false;
  // the SDK connect controller's own status (ApplyStats); see ConnectStatus
  ConnectStatus connectStatus_ = ConnectStatus::Disconnected;
  // A start waits on its balance (OnStartWaitChanged): connectStatus_ and
  // health_ show connecting, and the pushes meanwhile land in the two reported
  // values, which the wait's end goes back to.
  bool startWaiting_ = false;
  ConnectStatus reportedConnectStatus_ = ConnectStatus::Disconnected;
  urnw::health::State reportedHealth_ = urnw::health::State::NoService;
  // The tap held over the reported status (OnTapRecorded), until a push read
  // after its gesture settled.
  std::optional<urnw::taphold::Hold> tapHold_;
  // connectStatus_ and health_ from the start wait, the held tap and the
  // reported values (taphold::Shown).
  void ShowTapState();
  // the easter egg's five-tap count on the status dot (Initialize wires it)
  TapSequenceGate connectedIconTaps_;
  // ---- #27: the aggregate connection health ----
  // What the status line/dot/strip/hero actually render now. Derived in
  // SdkHost::ReadStats from the SDK's display state and this platform's facts
  // (ConnectionHealth.h) and carried on the same LiveStats as connectStatus_,
  // so the two can only disagree across the OPTIMISTIC local write a connect
  // press makes — which ApplyConnectStatus reconciles explicitly. NoService
  // claims least.
  urnw::health::State health_ = urnw::health::State::NoService;
  // DESIGNSTYLE "Placeholders, not pop-in": the sections whose data arrives
  // after first paint (the dns readings, the transport legend) hold a skeleton
  // of their settled box until it lands. `dnsSettled_` is "a reading has been
  // taken" — absent settings after that are the unavailable row, before it
  // they are still loading. The chart clock closes both after
  // kPlaceholderCeilingMillis (a service that never answers settles on its
  // empty states, not a shimmer).
  bool dnsSettled_ = false;
  int64_t placeholdersSinceMillis_ = 0;
  void BeginPlaceholders();
  void SettlePlaceholders();
  // network name off the stored jwt, for the idle "{name} is ready to connect"
  // copy. Read once per auth change, not per stats push (ParsedJwt re-parses).
  std::string networkName_;
  bool guestMode_ = false;
  // the last peer snapshot, for the connect pane's list (ApplyPeerCount already
  // receives it; before R3 only its COUNT was ever drawn)
  std::optional<urnet::NetworkPeerList> peers_;
  // what PeersHost shows: the peers, or the sentence in their place. Unset
  // before the first draw.
  struct DrawnPeers {
    std::optional<urnet::NetworkPeerList> peers;
    winrt::hstring sentence;
  };
  std::optional<DrawnPeers> drawnPeers_;

  // the hero canvas (UI thread only; stepped from chartTimer_)
  std::unique_ptr<urnw::ConnectCanvas> canvas_;

  // drawer state (UI thread only)
  std::unique_ptr<urnw::TransferChart> remoteChart_;
  std::unique_ptr<urnw::TransferChart> blockedChart_;
  std::unique_ptr<urnw::TransferChart> localChart_;
  // the transport distribution bar directly under the Remote chart (TRANSPORTSTATS)
  std::unique_ptr<urnw::TransportBar> transportBar_;
  // the IP-family status row directly under the transport bar (IPV6.md D2):
  // the Dualstack / IPv4 / IPv6 columns with their connected and connecting
  // counts, fed from the same grid push as the hero
  std::unique_ptr<urnw::IpFamilyStatusRow> ipFamilyStatusRow_;
  // The extender panel (EXTENDER.md K4), the row under the status row. Fed from
  // SdkHost's extender status feed through the same dispatcher hop as the other
  // drawer feeds; no click, no sheet.
  std::unique_ptr<urnw::ExtenderPanel> extenderPanel_;
  // the client / provider transport policies in force, from SdkHost's change
  // listeners (nullopt = unknown -> the editor opens on the SDK default). Cached
  // here so the sheet opens on the last push, like dnsSettings_.
  std::optional<urnet::TransportSettings> clientTransportSettings_;
  std::optional<urnet::TransportSettings> providerTransportSettings_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer chartTimer_{nullptr};
  urnw::FreeRefreshTicker balanceRefreshTicker_;  // the banner's countdown
  uint32_t chartTickCount_ = 0;
  std::vector<urnw::ContractPeerRow> contractRows_;
  // ContractsHost's rows (none while it holds the sentence), and the mode they
  // were built for
  std::vector<ContractRowEntry> contractRowEntries_;
  bool contractRowEntriesAdvanced_ = false;
  // SessionRowsHost's rows, in order
  std::vector<urnw::kit::PaneKeyValueRow> sessionRows_;
  std::vector<urnw::BlockActionItem> blockActions_;
  // The globe sheet's two feeds, cached here rather than read on open: both are
  // signal-only pushes from SdkHost, so the sheet has to be able to come up on
  // whatever the last push left, not on a fresh getter read.
  std::vector<urnw::ProviderLocationRow> providerLocations_;
  std::vector<urnw::ProviderIdentityRow> providerIdentities_;
  std::vector<urnw::SplitRule> splitRules_;
  int64_t allowedCount_ = 0;
  int64_t blockedCount_ = 0;
  // R3: the statistics pane draws the session as key/value ROWS, which means it
  // needs the last figures rather than only the two prose lines the card used to
  // print. Written by ApplyStats, read by ApplySessionRows.
  int64_t downBitsPerSecond_ = 0;
  int64_t upBitsPerSecond_ = 0;
  int64_t providerCount_ = 0;
  bool statsConnected_ = false;
  std::optional<urnet::DnsResolverSettings> dnsSettings_;
  // the dns resolver's last status push (SdkHost::SetDnsStatusHandler), for
  // the card's status line and the editor as it opens
  std::optional<urnet::DnsResolverStatus> dnsStatus_;
  std::string countryCode_;  // selected location country (dns recommendations)
  std::string countryName_;
  // The SDK's stall diagnosis for a still-forming window (track 2), cached
  // off LiveStats for the reason line ApplyConnectStatus renders. Empty means
  // nothing to say (idle, or a service that predates the field).
  std::string windowStallReason_;
  // The SDK's no-post-quantum-exits notice off the same snapshot
  // (LiveStats::postQuantumUnavailable), and its location's name, already
  // sanitized for display. ApplyConnectStatus renders it.
  bool postQuantumUnavailable_ = false;
  std::string postQuantumUnavailableLocation_;
  // The last applied push's pre-clamp connection status, for the inspector's
  // raw-status row (D5).
  std::string rawConnectionStatus_;
  // ---- D5: Advanced Mode ----
  // Pushed from MainWindow::ApplyAdvancedMode, which is itself driven by
  // SdkHost's standing value — this page never reads the preference itself, so
  // there is one authority and one apply path.
  bool advancedMode_ = false;
  // The selected connection, by BlockActionItem::id. Empty means "nothing
  // selected", which in Advanced Mode is a real state with its own inspector
  // reading, not an error.
  std::string selectedConnectionId_;
  // The rows currently on screen, parallel to the visible slice of
  // blockActions_, so a selection change repaints instead of rebuilding.
  // Re-collected from connectionRowEntries_ after each incremental reconcile.
  std::vector<urnw::kit::PaneListRowButton> connectionRows_;
  std::vector<std::string> connectionRowIds_;
  // The activity rows as they stand on screen, in display order and parallel
  // to ConnectionsHost.Children() - the structure the incremental
  // ApplyConnectionsList reconciles against the filtered feed.
  std::vector<ConnectionRowEntry> connectionRowEntries_;
  // The mode the on-screen rows were built for. A flip changes the row TYPE
  // (static Border <-> selectable Button), which an incremental pass cannot
  // morph - it is the one ApplyConnectionsList path that still clears
  // (ApplyAdvancedMode, a user gesture and never a push).
  bool connectionRowsSelectable_ = false;
  ConnectionVerdictFilter verdictFilter_ = ConnectionVerdictFilter::All;
  // group-by-host (the filter strip's second control): the filtered feed folds
  // into one row per display host. Reconciled through the SAME incremental
  // pass - the entry carries a kind, there is no second list.
  bool connectionsGrouped_ = false;
  // the host/IP substring, lowercased and trimmed; empty = no text filter
  std::string connectionsQuery_;
  winrt::Microsoft::UI::Xaml::Controls::TextBox connectionsSearch_{nullptr};
  bool connectionsFilterBuilt_ = false;
  // The reliability snapshot's routing tables, refreshed off-thread. Exits are
  // keyed by client id; destination exits map a destination ip to the exit
  // carrying its flows. This is the ONLY per-connection "which exit" the SDK has.
  std::vector<urnet::Exit> exits_;
  std::vector<urnet::DestinationExit> destinationExits_;
  bool exitRefreshInFlight_ = false;
  uint32_t exitRefreshTick_ = 0;
  // The quick actions' current state, derived on every ApplyInspector. The
  // click handlers consume the stored state rather than re-deriving it, so
  // the click acts on exactly the button the user saw rendered.
  InspectorQuickAction blockQuickAction_, routeQuickAction_;
  // The rule confirmation + its Undo (kit::Snackbar on InspectorSnackbar).
  // inspectorUndoRule_ is the just-created rule the Undo action removes;
  // none while the bar shows a plain acknowledgement. The undo
  // button is built once and swapped onto the InfoBar's ActionButton per
  // Show (null hides the action slot; a collapsed button would leave its
  // padding behind).
  std::unique_ptr<urnw::kit::Snackbar> inspectorSnackbar_;
  winrt::Microsoft::UI::Xaml::Controls::Button inspectorUndoButton_{nullptr};
  std::shared_ptr<std::string> inspectorUndoRule_;

  bool updatingControls_ = false;  // guards programmatic toggle/segment updates
  // ---- the provider extender row (N7) ----
  // The last pushed status, or the switch's guess painted over it until the
  // next push. The default is "no session": hidden, and never written.
  urnw::ExtenderProvideStatusView extenderProvideView_;
  // whether the device is providing (LiveStats), which the switch's guess reads
  bool provideEnabled_ = false;
  // ---- the sharing limits (sdk provide_share.go) ----
  // The device's last pushed status, or a picker's guess over it until the next
  // push; nullopt with no session, which hides the group.
  std::optional<urnet::ProvideShareStatus> provideShareStatus_;
  // the values each picker lists, in its order (provideshare::SpeedChoices,
  // MonthlyChoices); empty while the group is hidden, so a shown group rebuilds
  std::vector<int64_t> provideShareSpeedChoices_;
  std::vector<int64_t> provideShareMonthlyChoices_;
  bool drawerAnimated_ = false;    // entrance plays once per window
  // ---- the fold-gated sheet doors (the fold rule; BuildFoldDoors) -----------
  // One row of the pane A section, kept for re-stringing: the rows are built
  // once, but ApplyStrings runs on every language change and the automation
  // name IS the title, so both move together.
  struct FoldDoor {
    std::string_view key;
    winrt::Microsoft::UI::Xaml::Controls::Button root{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock title{nullptr};
  };
  bool foldDoorsBuilt_ = false;
  // The last fold state ApplyPaneCFolded pushed, read at build time so a gate
  // that landed before the section existed is replayed (bind-then-replay, the
  // same shape as every other pushed value on this page).
  bool paneCFolded_ = false;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel foldDoorHost_{nullptr};
  urnw::kit::PaneGroupHeader foldDoorHeader_{};
  std::vector<FoldDoor> foldDoors_;
  // The provider-locations door, tracked separately because it follows pane
  // C's ProviderCountLine rule: hidden while there is no session to draw
  // (ApplyStats writes it next to LiveStatsGroup).
  winrt::Microsoft::UI::Xaml::Controls::Button foldDoorGlobeRow_{nullptr};
  // ---- the slow-internet pill (SlowInternetPill.h) ----
  // Built once, in the header of the rightmost pane on screen: pane A's alone,
  // pane B's beside it, or pane C's. Each host holds the pill, and the pill
  // stack while it takes the pill's slot, so moving it is a Clear and an
  // Append (the stack follows, PlacePillStack), and the pill fits itself
  // beside that header's title.
  void BuildSlowPill();
  void PlaceSlowPill();
  winrt::Microsoft::UI::Xaml::Controls::Panel SlowPillHost(int panes);
  std::unique_ptr<urnw::SlowInternetPill> slowPill_;
  // the pane count ApplyPaneCount last pushed, and the one the pill is in
  int paneCount_ = 1;
  int slowPillPanes_ = 0;
  // ---- the pill stack (owner, 2026-12-21; ConnectPillStackPresentation.h) ----
  // Every status pill of the connect page in one stack at the top right of the
  // rightmost pane on screen, under the slow pill, on its right edge: square
  // corners, 6 apart. Which pills show, in which order, with which words,
  // icons and accessible names are the sdk's (urnet::connectPillStackFor) over
  // what this page shows, asked again on each change of it: the plan
  // (MainWindow::isPro), the drawer's connection mode and post-quantum switch
  // (the profile as the page knows it), RenderedConnectionStatus, the stored
  // kill switch and the service's system stop. This page keeps no connect view
  // controller while disconnected, so it has no pill stack controller either.
  //   - the mode pill (UR Pro, in Auto or Speed): a button on the card fill in
  //     the hairline outline; a click switches Auto and Speed through the
  //     drawer's mode bar (OnModePillClick) and shows a toast for 3 s;
  //   - the system stop notice (owner decision 2026-12-18: an administrator
  //     stopped the service; the kill switch's words do not show with it) and
  //     the kill switch notice (owner, 2026-12-07: "Kill switch is on" while
  //     the switch is on and the page renders the disconnected state), in the
  //     slow pill's frame: black, square corners, the 35% amber outline, amber
  //     words. The kill switch blocks this machine only after an unexpected
  //     drop (TunnelController), so it says only that the switch is on. They
  //     hide with the slow pill while the can't-reach banner is open;
  //   - the post-quantum readout, while connected with post-quantum on.
  // The stack takes the slow pill's slot in the 40 px header while the pill is
  // down and the stack is one readout the header holds; otherwise it sits
  // under the header, under the pill (pillstack::InHeaderSlot).
  //
  // Builds the stack and its toast, and binds the stored kill switch and the
  // service's system stop.
  void BuildPillStack();
  // Every row again from pillRows_ (a new list, a new language).
  void DrawPillStack();
  // One row's element: a notice, a readout or the mode button.
  winrt::Microsoft::UI::Xaml::FrameworkElement MakePill(pillstack::Row const& row);
  // Moves the stack to the pill's slot or under the pill, and the toast to the
  // foot of the same pane.
  void PlacePillStack();
  // The mode pill's click: the sdk's next window type, selected in the drawer's
  // mode bar and applied by the drawer's own handler (OnConnectionModeChanged),
  // the profile's one writer here; then the toast.
  void OnModePillClick();
  // Shows the toast's words for urnet::ConnectPillToastMillis (pillstack::Toast).
  void ShowPillToast(std::string const& toastKey);
  // The toast's words, or the toast hidden, from pillToastWords_.
  void ApplyPillToast();
  winrt::Microsoft::UI::Xaml::Controls::StackPanel pillStack_{nullptr};
  // what the stack draws now
  std::vector<pillstack::Row> pillRows_;
  winrt::Microsoft::UI::Xaml::Controls::Border pillToast_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock pillToastText_{nullptr};
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer pillToastTimer_{nullptr};
  pillstack::Toast pillToastWords_;
  // the toast the timer runs for
  std::uint64_t pillToastId_ = 0;
  // the stored kill switch as SdkHost last published it (StoredKillSwitch,
  // SetStoredKillSwitchHandler): never the device's, which can take an rpc
  bool killSwitchOn_ = false;
  // the service's system stop as SdkHost last adopted it (ServiceSystemStopped,
  // SetServiceSystemStoppedHandler)
  bool systemStopped_ = false;
  std::shared_ptr<urnw::ClientContractsSheet> contractsSheet_;
  std::shared_ptr<urnw::SplitRulesSheet> splitRulesSheet_;
  std::shared_ptr<urnw::DnsEditorSheet> dnsSheet_;
  std::shared_ptr<urnw::TransportSettingsSheet> transportSheet_;
  std::shared_ptr<urnw::LocationChooserSheet> locationSheet_;
  std::shared_ptr<urnw::ProviderLocationsSheet> providerLocationsSheet_;

  // ---- the Advanced row (owner, 2026-12-07; AdvancedSheet.h) ----
  // The row under the provider controls: the Advanced settings that are not
  // the default, as chips, from the sdk's Advanced settings view controller
  // kept open with the connect screen (SdkHost::SetAdvancedSettingsHandler),
  // opening the editor, which draws the same controller's snapshot; and the
  // exit filter status's line under it, with Get Pro when the status asks for
  // it (SdkHost::ExitFilterStatus). Nothing here decides a setting.
  void BuildAdvancedRow();
  // The row's chips and its status line from the state below. UI thread.
  void ApplyAdvancedRow();
  winrt::fire_and_forget ShowAdvancedSheet();
  winrt::fire_and_forget ShowExcludedFromAdvanced();
  // the controller's newest snapshot: empty (not Loaded) with none open
  urnet::AdvancedSettingsSnapshot advanced_;
  // post-quantum encryption as stored (SeedConnectControls, then each
  // snapshot), for the pill stack
  bool postQuantumEncryption_ = false;
  std::string exitFilterStatus_;
  std::shared_ptr<urnw::AdvancedSheet> advancedSheet_;
  std::shared_ptr<urnw::ExcludedExitLocationsSheet> advancedExcludedSheet_;

  // ---- the Optimize row (owner, 2026-12-26; OptimizeRow.h) ----
  // The last lines of the first pane's status block at every width, so a run's
  // ring never changes panes: the provider count, only while the statistics
  // pane that carries it is folded (ApplyPaneCFolded), so it never shows twice,
  // and Optimize, from the sdk's optimize view controller kept open with the
  // connect screen (SdkHost::SetOptimizeHandler). The page decides nothing.
  void BuildOptimizeRow();
  void ApplyOptimize(urnet::OptimizeSnapshot const& snapshot);
  // the count line's words; "" keeps its box empty
  void ApplyStatusCount(winrt::hstring const& count);
  std::unique_ptr<urnw::OptimizeRow> optimizeRow_;
  winrt::Microsoft::UI::Xaml::Controls::Button statusCountLine_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock statusCountText_{nullptr};
};

}  // namespace urnw
