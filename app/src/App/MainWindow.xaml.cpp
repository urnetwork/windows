// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "MainWindow.xaml.h"
#if __has_include("MainWindow.g.cpp")
#include "MainWindow.g.cpp"
#endif

#include "BittensorWalletDialogs.h"

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include <cstdlib>
#include <map>

#include "AppController.h"
#include "ClientEvents.h"
#include "CryptoPayPresentation.h"  // ParseRfc3339: the welcome offer's deadline
#include "DataInfo.h"
#include "DataPlanAlerts.h"
#include "DeviceClockFormat.h"
#include "DeviceClockMessage.h"
#include "DialogDismiss.h"
#include <urnetwork_sdk.h>
#include "GuestConversion.h"
#include "SettingsSheets.h"  // rows::MakeSheet: the guest's sign-in request
#include "LaunchAtStartup.h"  // whether the auto-connect offer has anything left to turn on
#include "Log.h"
#include "OnboardingRouting.h"
#include "NewAccountSignIn.h"  // Show recovery phrase (owner decision 10)
#include "PageContext.h"
#include "Paths.h"
#include "ProFeaturesNoticeText.h"
#include "ReferralShare.h"
#include "SessionLimitNotice.h"  // a refused sign-in's retry, in the device list
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/Names.h"
#include "Sidecar/Areas/Compute/Compute.h"
#include "Sidecar/Areas/Storage/Storage.h"
#include "Sidecar/Host/QuitQuestion.h"
#include "Sidecar/Shell/Words.h"
#include "StatsFormat.h"
#include "Top200Binding.h"
#include "UrColors.h"
#include "WindowShell.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace urnw::pages;

namespace winrt::URnetwork::implementation {
namespace {

// (PanePlacement / Place lived here. They re-gridded Developer's side stack at
// each breakpoint - beside the main column when wide, under it when narrow -
// because the card layout needed a module in two different cells at two widths.
// The pane shell has no such move: pane B is declared where it lives and the
// breakpoint only decides how many panes are visible, which is SetWidth +
// Visibility like every other destination. Deleted with the layout that
// needed them.)

// A column's width, as a fixed number of DIPs. Zero collapses it, which is how
// a side column stops existing at flyout widths.
void SetWidth(Controls::ColumnDefinition const& column, double dips) {
  if (column) column.Width(GridLengthHelper::FromPixels(dips));
}

// A column's width as a share of what is left, for the two destinations whose
// split is a PROPORTION rather than a rail: a table and the panels beside it
// should both grow when the window does, and a fixed side column would leave
// all of the extra to one of them.
void SetStar(Controls::ColumnDefinition const& column, double weight) {
  if (column) column.Width(GridLengthHelper::FromValueAndType(weight, GridUnitType::Star));
}

// Home's third-pane gate, in NAV CONTENT dips: pane A (330, ConnectPaneAColumn
// in markup) + the 1px UrPaneVRuleStyle + the activity star pane's floor (330 -
// a rail's width of its own; below it the connections "table" is the 76dip
// column the 1008dip inversion produced) + the 1px rule + pane C (380,
// ConnectPaneCColumn). Pane C opens only when all five fit at once. Read on
// the nav content width, never the window width - the head of ApplyBreakpoint
// carries why the window width cannot be trusted across the nav's 1008epx dock.
constexpr double kConnectThreePaneContentDip = 330 + 1 + 330 + 1 + 380;

// The status strip's floor, in WINDOW dips (the strip is a root-grid row below
// the nav, so its room is the window's, not the nav content's): below it the
// traffic field and its separator hide. Measured, not picked. With captions
// off (they drop at `wide`, far above any width this gate can bind at) the
// four fields want ~520: state (8px dot + 6px gap + the state word, ~85),
// network (~120 for a real network name), provider (~110), traffic
// ("↓ 1.24 Mbps   ↑ 340.91 Kbps" at 12sp, ~155), three 29px separators (1px
// rule in 14px side margins) and the strip's 16px side pads - D4's own "fit
// from ~520dip" (the caption note in ApplyBreakpoint), confirmed from the
// other end when the rightmost field was verified cut in half, live, at a
// 400dip window. Dropping the traffic pair leaves ~395 for the three remaining
// fields, which the 400dip minimum window (WindowShell kMinWidthDips) just
// fits - and the reading keeps its page-side doors meanwhile: the activity
// pane's header throughput figure (from the 640dip two-pane gate up) and the
// statistics pane's Remote/Local session rows. The field returns the moment
// the window gives all four room again.
constexpr double kStatusStripTrafficFloorDip = 520;

// (Reparent / SameElement lived here. They moved Home's panes between three
// StackPanel hosts at each breakpoint, because the card layout needed a module
// to stack under the hero at one width and sit beside it at another. R3's pane
// shell has no such move: the three panes are declared where they live and the
// breakpoint only decides how many are visible. Deleted with the layout that
// needed them.)

// The fold doors' one mechanism, and the reason the fold-doors design note
// (docs/superpowers/2026-09-29-fold-doors-design.md) can move rows at all: a
// named element keeps every member-field reference and handler when it changes
// parents, so the fold REPARENTS the pane's existing rows - the duplication-free
// move, since no builder in scope is build-twice-safe.
//
// The helpers are the pre-R3 Reparent's pattern, not Parent()'s: Parent() has
// lied in this window before (its comment trail - null before Loaded, a stale
// answer mid-layout), and Append on an element XAML still counts as parented
// is the "already the child of another element" crash. So current location is
// SEARCHED, by identity, and identity is the IUnknown view: two accessors of
// one element can hand out different interface pointers, and only the IUnknown
// comparison sees through that. A fold element's whole world is two panels -
// its recorded home and its fold host - so those are the panels searched.
bool FoldSame(winrt::Windows::Foundation::IInspectable const& a,
              winrt::Windows::Foundation::IInspectable const& b) {
  if (!a || !b) return false;
  return a.as<winrt::Windows::Foundation::IUnknown>() ==
         b.as<winrt::Windows::Foundation::IUnknown>();
}

uint32_t FoldIndexOf(Panel const& panel, UIElement const& child) {
  if (!panel || !child) return static_cast<uint32_t>(-1);
  auto children = panel.Children();
  for (uint32_t i = 0; i < children.Size(); ++i) {
    if (FoldSame(children.GetAt(i), child)) return i;
  }
  return static_cast<uint32_t>(-1);
}

// Out of a Panel's Children, or out of a ContentControl's Content - the two
// shapes this app parks rows in (the extender host is pane D's scroller
// Content directly). No-ops when the element is not there.
void FoldOutOf(DependencyObject const& parent, UIElement const& child) {
  if (auto panel = parent.try_as<Panel>()) {
    if (uint32_t i = FoldIndexOf(panel, child); i != static_cast<uint32_t>(-1)) {
      panel.Children().RemoveAt(i);
    }
  } else if (auto content = parent.try_as<ContentControl>()) {
    if (FoldSame(content.Content(), child)) content.Content(nullptr);
  }
}

// Into the fold host. The already-there early-out is what makes re-runs free:
// ApplyBreakpoint re-applies every gate on any crossing, and an unconditional
// remove+append would reorder rows already folded.
void FoldIn(FrameworkElement const& child, Panel const& host,
            DependencyObject const& homeParent) {
  if (!child || !host) return;
  if (FoldIndexOf(host, child) != static_cast<uint32_t>(-1)) return;
  FoldOutOf(homeParent, child);
  FoldOutOf(host, child);  // host==homeParent on a re-run with drift: never a duplicate
  host.Children().Append(child);
}

// Back where the row was recorded (RecordFoldHomes). Restores within one panel
// run in ASCENDING recorded-index order: a row's recorded index counts exactly
// the children that precede it at rest, and all of those are already home when
// its turn comes, so InsertAt(index) is exact.
void FoldBack(FrameworkElement const& child, Panel const& host,
              DependencyObject const& homeParent, uint32_t homeIndex) {
  if (!child) return;
  FoldOutOf(host, child);
  if (auto panel = homeParent.try_as<Panel>()) {
    if (FoldIndexOf(panel, child) != static_cast<uint32_t>(-1)) return;
    const uint32_t size = panel.Children().Size();
    panel.Children().InsertAt(homeIndex < size ? homeIndex : size, child);
  } else if (auto content = homeParent.try_as<ContentControl>()) {
    if (FoldSame(content.Content(), child)) return;
    content.Content(child);
  }
}

}  // namespace

MainWindow::MainWindow() {
  InitializeComponent();
  // The window chrome: content extends under the system caption buttons, and
  // AppTitleBar is the DRAG region. Naming a drag region is what separates an
  // actual title bar from a wordmark drawn where one would be. The rest of the
  // native shell (backdrop, caption-button colours, size, placement) needs the
  // HWND and is applied by urnw::shell::ApplyNativeShell from AppController.
  ExtendsContentIntoTitleBar(true);
  SetTitleBar(AppTitleBar());

  // The theme (Theme.h): the root carries it to everything in the window, and
  // the few surfaces that bake a color follow it from here.
  if (auto root = Content().try_as<FrameworkElement>()) urnw::theme::Track(root);
  ApplyThemeSurfaces();
  themeSurfaces_ = urnw::theme::Subscribe([weak = get_weak()] {
    if (auto self = weak.get()) self->ApplyThemeSurfaces();
  });

  // Each destination owns its own translation unit; the window keeps navigation,
  // the auth + balance relays, and the shared sheet guard. Constructed before
  // ApplyStrings because every page paints its own labels from there.
  login_ = std::make_unique<urnw::LoginPage>(*this);
  connect_ = std::make_unique<urnw::ConnectPage>(*this);
  network_ = std::make_unique<urnw::NetworkPage>(*this);
  account_ = std::make_unique<urnw::AccountPage>(*this);
  wallet_ = std::make_unique<urnw::WalletPage>(*this);
  settings_ = std::make_unique<urnw::SettingsPage>(*this);
  referrals_ = std::make_unique<urnw::ReferralsPage>(*this);
  sessions_ = std::make_unique<urnw::SessionsPage>(*this);
  apiKeys_ = std::make_unique<urnw::ApiKeysPage>(*this);
  licenses_ = std::make_unique<urnw::LicensesPage>(*this);
  // Last: its ctor binds SdkHost's mode-notice handler and asks for a refresh,
  // so everything it may paint over must already exist.
  developer_ = std::make_unique<urnw::DeveloperPage>(*this);

  // The responsive switch. TWO SizeChanged hooks, one handler, because
  // ApplyBreakpoint measures the nav CONTENT width (see its head):
  //   * the window's own content root fires on every window resize - and on
  //     the first layout pass, which is what seeds the initial state;
  //   * HomeContentRoot, the element actually measured, fires when the nav
  //     re-docks WITHOUT the window changing (PaneDisplayMode=Auto swaps its
  //     docked pane between the 48 compact rail and the 220 expanded pane
  //     across its own thresholds) and when the login/home root swap takes
  //     the content host between collapsed and full width. A window hook
  //     alone would leave the layout one state stale across both.
  // The handler is cheap on the events that do not cross a gate.
  if (auto root = Content().try_as<FrameworkElement>()) {
    root.SizeChanged([weak = get_weak()](auto const&, auto const&) {
      if (auto self = weak.get()) self->ApplyBreakpoint();
    });
  }
  HomeContentRoot().SizeChanged([weak = get_weak()](auto const&, auto const&) {
    if (auto self = weak.get()) self->ApplyBreakpoint();
  });

  // R4: the Network destination's copy of the locations/peers feeds. A SECOND
  // subscriber, not a replacement - ConnectPage still owns the handlers that
  // drive the chooser sheet, and SdkHost::SetLocationsObserver explains why
  // there are two slots rather than one. Bound here rather than inside the page
  // so it follows the same rule as every other feed in this window: the SDK
  // fires on its own thread, the payload is captured by value, and nothing
  // touches XAML until it is back on the dispatcher with the weak ref resolved.
  {
    auto queue = DispatcherQueue();
    auto weak = get_weak();
    Sdk().SetLocationsObserver([queue, weak](std::optional<urnet::LocationsSnapshot> snapshot) {
      queue.TryEnqueue([weak, snapshot = std::move(snapshot)] {
        if (auto self = weak.get()) self->network().OnLocations(snapshot);
      });
    });
    Sdk().SetPeersObserver([queue, weak](std::optional<urnet::NetworkPeerList> peers) {
      queue.TryEnqueue([weak, peers = std::move(peers)] {
        if (auto self = weak.get()) self->network().OnPeers(peers);
      });
    });
    // The provider extender status (EXTENDER.md N7): one feed for the rows that
    // draw it, each taking every pushed view on the UI queue, the way
    // OnStatsChanged hands the live stats to every page that reads them. The
    // Earnings page also reads the role's `enabled` from it for its statistics
    // groups (O8).
    Sdk().SetExtenderProvideStatusHandler([queue, weak](urnw::ExtenderProvideStatusView view) {
      queue.TryEnqueue([weak, view = std::move(view)] {
        if (auto self = weak.get()) {
          self->connect().ApplyExtenderProvideState(view);
          self->wallet().ApplyExtenderProvideState(view);
        }
      });
    });
  }

  ApplyStrings();
  // Before connect_->Initialize(): ConnectPage::ApplyConnectStatus pushes the
  // connection half of the strip, and it must have somewhere to push it to.
  BuildStatusStrip();
  connect_->Initialize();  // charts, SDK feeds, card affordances, drawer clock

  // plan + usage card (Account; Home's copy of it is gone - spec §5)
  accountUsageBar_ = std::make_unique<urnw::UsageBar>(AccountUsageBarHost(),
                                                      AccountUsageLegend());
  accountComputeBar_ = urnw::sidecar::compute::ComputeBar::Make(
      urnw::App().sidecarHost().compute(), {},
      [weak = get_weak()] {
        auto self = weak.get();
        if (!self) return;
        self->OpenComputeBalance([weak] {
          if (auto self = weak.get()) self->accountComputeBar_->Focus();
        });
      },
      [row = AccountComputeBarRow()](bool shown) {
        row.Visibility(shown ? Visibility::Visible : Visibility::Collapsed);
      });
  AccountComputeBarRow().Child(accountComputeBar_->root());
  // The crypto rows of the plan pane (crypto-pay §6.2): "Does not renew"
  // under a crypto year, the term notice with Renew, and "Payment in
  // progress" for a saved invoice. First in the plan's extra host, so they
  // fold with the pane's other commands (ApplyAccountFold).
  cryptoAccount_ = std::make_unique<urnw::CryptoAccountRows>();
  AccountPlanExtraHost().Children().InsertAt(0, cryptoAccount_->Build());
  cryptoAccount_->onRenew = [weak = get_weak()] {
    if (auto self = weak.get()) self->ShowUpgradeSheet(URNET_PAYWALL_ENTRY_POINT_GET_PRO, "");
  };
  cryptoAccount_->onOpenInvoice = [weak = get_weak()] {
    if (auto self = weak.get()) self->ShowCryptoInvoice();
  };

  // Banner action buttons (balance warning, service setup, app update): the
  // stock ButtonBackground* theme brushes are translucent greys
  // (ControlFillColor*), which over a severity fill read as washed-out
  // grey-on-amber mud. Give them a solid reading instead - the page-
  // background fill with off-white text and the pane hairline, per state -
  // through each button's OWN theme resources. The default Button template
  // resolves ButtonBackground* against the element's Resources first, which
  // is the same mechanism ConnectHero uses in MainWindow.xaml; the shared
  // primary/secondary styles are untouched.
  const auto solidBannerAction = [](Button const& b) {
    auto res = b.Resources();
    // the tokens' live brushes, so the banner's actions follow the theme
    const auto put = [&res](winrt::hstring const& key,
                            urnw::colors::ThemeColor const& color) {
      res.Insert(winrt::box_value(key), urnw::colors::MakeBrush(color));
    };
    using namespace urnw::colors;
    put(L"ButtonBackground", kBackground);
    put(L"ButtonBackgroundPointerOver", kCardHover);
    put(L"ButtonBackgroundPressed", kBackground);
    put(L"ButtonBackgroundDisabled", WithAlpha(kBackground, 0x66));
    put(L"ButtonForeground", kText);
    put(L"ButtonForegroundPointerOver", kText);
    put(L"ButtonForegroundPressed", kText);
    put(L"ButtonForegroundDisabled", WithAlpha(kText, 0x66));
    put(L"ButtonBorderBrush", kBorder);
    put(L"ButtonBorderBrushPointerOver", kBorder);
    put(L"ButtonBorderBrushPressed", kBorder);
    put(L"ButtonBorderBrushDisabled", kBorder);
  };

  // the insufficient-balance warning's action opens the out-of-data upsell
  // (DataPlanAlerts.h, D2): Pro first, the welcome offer while the network can
  // redeem it, the trial otherwise (a guest first creates a full account, like
  // the plan card's affordance)
  {
    Button getPro;
    solidBannerAction(getPro);
    getPro.Content(LocBox("get_pro"));  // the same label as every other app
    // found by the insufficient-balance acceptance driver beside the banner's id
    Automation::AutomationProperties::SetAutomationId(getPro,
                                                      L"acceptance.insufficient-balance.upgrade");
    getPro.Click([weak = get_weak()](auto const&, auto const&) {
      if (auto self = weak.get()) self->OpenOutOfDataUpsell(/*blockedConnect=*/false, /*upsellTap=*/true);
    });
    BalanceWarning().ActionButton(getPro);
    balanceUpgrade_ = getPro;

    // A Pro plan at its data limit is offered data (D3): Buy data on ur.io (this
    // app is sold outside any store, D1) and Redeem a data code. Shown in place
    // of Get Pro and Why? (UpdateBalanceWarning).
    balanceBuyData_ = Button();
    solidBannerAction(balanceBuyData_);
    balanceBuyData_.Content(LocBox("out_of_data_buy_data"));
    balanceBuyData_.Visibility(Visibility::Collapsed);
    Automation::AutomationProperties::SetAutomationId(balanceBuyData_,
                                                      L"acceptance.insufficient-balance.buy-data");
    balanceBuyData_.Click([weak = get_weak()](auto const&, auto const&) {
      auto self = weak.get();
      if (!self) return;
      if (Sdk().eventsReady()) {
        Sdk().events().UpsellOutOfDataTapped(urnw::planalerts::kPlanPro, urnw::planalerts::kOfferData);
      }
      self->BuyData();
    });
    // the note Buy data shows while it disconnects first: closed, it takes no
    // room in the connect column
    BuyDataNotice().Closed(
        [](Microsoft::UI::Xaml::Controls::InfoBar const& sender,
           Microsoft::UI::Xaml::Controls::InfoBarClosedEventArgs const&) {
          sender.Visibility(Visibility::Collapsed);
        });
    balanceRedeem_ = HyperlinkButton();
    balanceRedeem_.Content(LocBox("redeem_balance_code"));
    balanceRedeem_.Visibility(Visibility::Collapsed);
    Automation::AutomationProperties::SetAutomationId(balanceRedeem_,
                                                      L"acceptance.insufficient-balance.redeem");
    balanceRedeem_.Click([weak = get_weak()](auto const&, auto const&) {
      auto self = weak.get();
      if (!self) return;
      if (Sdk().eventsReady()) {
        Sdk().events().UpsellOutOfDataTapped(urnw::planalerts::kPlanPro, urnw::planalerts::kOfferData);
      }
      self->ShowRedeemSheet();
    });

    // the banner leads with when the free data refreshes (ConnectPage); Why?
    // explains the balance in the "About your data" sheet
    HyperlinkButton why;
    why.Content(LocBox("data_info_why"));
    Automation::AutomationProperties::SetAutomationId(why,
                                                      L"acceptance.insufficient-balance.why");
    why.Click([weak = get_weak()](auto const&, auto const&) {
      if (auto self = weak.get()) self->ShowDataInfoSheet();
    });
    balanceWhy_ = why;
    // a refused start waits on the balance and is run by itself once data is
    // back (BalanceGate.h, BalanceRecovery); Cancel ends the wait, since a
    // connect that never started has no Disconnect
    balanceRecoveryCancel_ = HyperlinkButton();
    balanceRecoveryCancel_.Content(LocBox("cancel"));
    balanceRecoveryCancel_.Visibility(Visibility::Collapsed);
    Automation::AutomationProperties::SetAutomationId(
        balanceRecoveryCancel_, L"acceptance.insufficient-balance.cancel-reconnect");
    balanceRecoveryCancel_.Click([](auto const&, auto const&) { urnw::App().ClearBalanceRecovery(); });
    // the banner tells the user to disconnect before paying (BalanceGate.h), so it
    // carries the press itself: the connect button's Disconnect, with none of that
    // button's Retry. It ends the session and nothing else: the provide mode stands
    balanceDisconnect_ = Button();
    solidBannerAction(balanceDisconnect_);
    balanceDisconnect_.Content(LocBox("disconnect"));
    balanceDisconnect_.Visibility(Visibility::Collapsed);
    Automation::AutomationProperties::SetAutomationId(balanceDisconnect_,
                                                      L"acceptance.insufficient-balance.disconnect");
    balanceDisconnect_.Click([](auto const&, auto const&) { Sdk().Disconnect(); });
    StackPanel links;
    links.Orientation(winrt::Microsoft::UI::Xaml::Controls::Orientation::Horizontal);
    links.Spacing(8);
    links.Children().Append(balanceBuyData_);
    links.Children().Append(balanceRedeem_);
    links.Children().Append(why);
    links.Children().Append(balanceRecoveryCancel_);
    links.Children().Append(balanceDisconnect_);
    BalanceWarning().Content(links);
  }

  // The client limit notice (ClientLimitNotice.h): the platform holds this
  // device off for its network's concurrent client limit. Get Pro opens the
  // upgrade flow the balance banner opens (a guest converts first), shown only
  // when UR Pro lifts the limit; Retry asks the session device to dial again
  // now (AppController::RetryClientLimit, which the sdk paces). The words and
  // which buttons show are ApplyClientLimitNotice's. Disconnect stays on the
  // connect button: nothing here disconnects.
  {
    clientLimitUpgrade_ = Button();
    solidBannerAction(clientLimitUpgrade_);
    clientLimitUpgrade_.Content(LocBox("get_pro"));
    Automation::AutomationProperties::SetAutomationId(clientLimitUpgrade_,
                                                      L"acceptance.client-limit.upgrade");
    clientLimitUpgrade_.Click([weak = get_weak()](auto const&, auto const&) {
      if (auto self = weak.get())
        self->OpenNoticeUpgrade(URNET_PAYWALL_ENTRY_POINT_FEATURE_GATE, URNET_PAYWALL_FEATURE_CLIENT_LIMIT);
    });
    ClientLimitNotice().ActionButton(clientLimitUpgrade_);
    // A plan already at its most devices: the device list, where a removal
    // frees a slot and the sdk ends this device's hold (ManageDevicesSheet).
    clientLimitManage_ = Button();
    solidBannerAction(clientLimitManage_);
    clientLimitManage_.Content(LocBox("manage_devices"));
    Automation::AutomationProperties::SetAutomationId(clientLimitManage_,
                                                      L"acceptance.client-limit.manage-devices");
    clientLimitManage_.Click([weak = get_weak()](auto const&, auto const&) {
      // the account's list, not a refused sign-in's
      if (auto self = weak.get()) self->ShowManageDevicesSheet(false);
    });
    clientLimitRetry_ = Button();
    solidBannerAction(clientLimitRetry_);
    clientLimitRetry_.Content(LocBox("retry"));
    Automation::AutomationProperties::SetAutomationId(clientLimitRetry_,
                                                      L"acceptance.client-limit.retry");
    clientLimitRetry_.Click([](auto const&, auto const&) { urnw::App().RetryClientLimit(); });
    StackPanel actions;
    actions.Orientation(winrt::Microsoft::UI::Xaml::Controls::Orientation::Horizontal);
    actions.Spacing(8);
    actions.Children().Append(clientLimitManage_);
    actions.Children().Append(clientLimitRetry_);
    ClientLimitNotice().Content(actions);
  }

  // The Pro features notice (ProFeaturesNotice.h; owner, 2026-11-11): the
  // network's hosted proxies hold SOCKS or WireGuard, which are part of Pro,
  // and the network has no Pro. Get Pro is the client limit notice's
  // (OpenNoticeUpgrade); Manage devices opens the device list, where the
  // proxies are; Close withdraws the notice while its prompt stays the same
  // (AppController::DismissProFeaturesNotice, the sdk's dismissal). The words
  // are ApplyProFeaturesNotice's. Nothing here disconnects or holds a connect
  // back.
  {
    Button upgrade;
    solidBannerAction(upgrade);
    upgrade.Content(LocBox("get_pro"));
    Automation::AutomationProperties::SetAutomationId(upgrade, L"acceptance.pro-features.upgrade");
    upgrade.Click([weak = get_weak()](auto const&, auto const&) {
      if (auto self = weak.get())
        self->OpenNoticeUpgrade(URNET_PAYWALL_ENTRY_POINT_FEATURE_GATE, URNET_PAYWALL_FEATURE_PROXY_PROTOCOL);
    });
    ProFeaturesNotice().ActionButton(upgrade);
    Button manage;
    solidBannerAction(manage);
    manage.Content(LocBox("manage_devices"));
    Automation::AutomationProperties::SetAutomationId(manage,
                                                      L"acceptance.pro-features.manage-devices");
    manage.Click([weak = get_weak()](auto const&, auto const&) {
      // the account's list, with its proxies
      if (auto self = weak.get()) self->ShowManageDevicesSheet(false);
    });
    // a link beside the buttons, as the update banner's Later: the InfoBar's
    // own close button is labelled by WinUI, not from the store
    HyperlinkButton dismiss;
    dismiss.Content(LocBox("close"));
    Automation::AutomationProperties::SetAutomationId(dismiss, L"acceptance.pro-features.close");
    dismiss.Click([](auto const&, auto const&) { urnw::App().DismissProFeaturesNotice(); });
    StackPanel actions;
    actions.Orientation(winrt::Microsoft::UI::Xaml::Controls::Orientation::Horizontal);
    actions.Spacing(8);
    actions.Children().Append(manage);
    actions.Children().Append(dismiss);
    // the line for special proxy needs, shown with a notice about hosted proxies as a whole
    proFeaturesProxyNeeds_ = urnw::profeatures::MakeProxyNeedsLink(L"acceptance.pro-features.proxy-needs");
    StackPanel below;
    below.Spacing(4);
    below.Children().Append(proFeaturesProxyNeeds_);
    below.Children().Append(actions);
    ProFeaturesNotice().Content(below);
  }

  // The low-data warning (the sdk's LowDataWarningForBalance): little data is
  // left before the balance runs out. Get Pro is the client limit notice's
  // (OpenNoticeUpgrade), shown on a plan that is not Pro; the close button puts
  // the warning away until the sdk's next one (AppController::DismissLowDataWarning).
  // The words are ApplyLowDataWarning's. Nothing here disconnects.
  {
    lowDataWarningUpgrade_ = Button();
    solidBannerAction(lowDataWarningUpgrade_);
    lowDataWarningUpgrade_.Content(LocBox("get_pro"));
    lowDataWarningUpgrade_.Click([weak = get_weak()](auto const&, auto const&) {
      if (auto self = weak.get()) self->OpenNoticeUpgrade(URNET_PAYWALL_ENTRY_POINT_OUT_OF_DATA, "");
    });
    LowDataWarningNotice().ActionButton(lowDataWarningUpgrade_);
    LowDataWarningNotice().Closed(
        [weak = get_weak()](Microsoft::UI::Xaml::Controls::InfoBar const& sender,
                            Microsoft::UI::Xaml::Controls::InfoBarClosedEventArgs const& args) {
          sender.Visibility(Visibility::Collapsed);
          if (args.Reason() != Microsoft::UI::Xaml::Controls::InfoBarCloseReason::CloseButton) return;
          // the next warning shows, whatever it says
          if (auto self = weak.get()) self->lowDataWarningMessage_.clear();
          urnw::App().DismissLowDataWarning();
        });
  }

  // The data and plan alerts' notices (DataPlanAlerts.h, D4): low data on a
  // free plan, with Get Pro (the out-of-data upsell's offer, D2), and a year
  // of Pro that ends without renewing, with Renew; each with the close button,
  // which puts it away for the rest of the UTC day, across restarts (P10).
  // The words are ApplyDataPlanNotices'. Nothing here disconnects.
  {
    dataLowUpgrade_ = Button();
    solidBannerAction(dataLowUpgrade_);
    dataLowUpgrade_.Content(LocBox("get_pro"));
    Automation::AutomationProperties::SetAutomationId(dataLowUpgrade_, L"acceptance.data-low.upgrade");
    dataLowUpgrade_.Click([weak = get_weak()](auto const&, auto const&) {
      if (auto self = weak.get()) self->OpenOutOfDataUpsell(/*blockedConnect=*/false, /*upsellTap=*/false);
    });
    DataLowNotice().ActionButton(dataLowUpgrade_);
    DataLowNotice().Closed(
        [weak = get_weak()](Microsoft::UI::Xaml::Controls::InfoBar const& sender,
                            Microsoft::UI::Xaml::Controls::InfoBarClosedEventArgs const& args) {
          sender.Visibility(Visibility::Collapsed);
          if (args.Reason() != Microsoft::UI::Xaml::Controls::InfoBarCloseReason::CloseButton) return;
          urnw::App().CloseDataLowNotice();
          if (auto self = weak.get()) self->ApplyDataPlanNotices();
        });
    Button renew;
    solidBannerAction(renew);
    renew.Content(LocBox("crypto_term_renew"));
    Automation::AutomationProperties::SetAutomationId(renew, L"acceptance.pro-ending.renew");
    renew.Click([weak = get_weak()](auto const&, auto const&) {
      auto self = weak.get();
      if (!self) return;
      // a Pro paid once (and gamma) is bought again, as the crypto year's
      // Renew; a store subscription switched off is renewed where it is
      // managed (P9)
      if (urnw::planalerts::RenewBuysAgain(self->balance_.proWindows)) {
        self->ShowUpgradeSheet(URNET_PAYWALL_ENTRY_POINT_GET_PRO, "");
      } else {
        self->OpenAccountPlan();
      }
    });
    ProEndingNotice().ActionButton(renew);
    ProEndingNotice().Closed(
        [weak = get_weak()](Microsoft::UI::Xaml::Controls::InfoBar const& sender,
                            Microsoft::UI::Xaml::Controls::InfoBarClosedEventArgs const& args) {
          sender.Visibility(Visibility::Collapsed);
          if (args.Reason() != Microsoft::UI::Xaml::Controls::InfoBarCloseReason::CloseButton) return;
          urnw::App().CloseProEndingNotice();
          if (auto self = weak.get()) self->ApplyDataPlanNotices();
        });
  }

  // A new account whose recovery phrase was never confirmed as saved (owner
  // decision 10): Show recovery phrase, which warns and makes a new phrase
  // (ShowRecoveryPhrase). The words are ApplyPhraseUnconfirmedNotice's.
  {
    phraseShowButton_ = Button();
    solidBannerAction(phraseShowButton_);
    phraseShowButton_.Click([weak = get_weak()](auto const&, auto const&) {
      if (auto self = weak.get()) self->ShowRecoveryPhrase();
    });
    PhraseUnconfirmedNotice().ActionButton(phraseShowButton_);
  }

  // The account sign-in notice (AuthLogoutNotice.h): the account's own sign-in
  // was refused while this device stays signed in and connected. Its close
  // button is its dismissal: closed, it takes no room above the destinations,
  // and the sdk forgets it until the next refusal. A close the writer
  // makes (a sign-in, a sign-out) dismisses nothing more.
  AccountSignInNotice().Closed(
      [](Microsoft::UI::Xaml::Controls::InfoBar const& sender,
         Microsoft::UI::Xaml::Controls::InfoBarClosedEventArgs const& args) {
        sender.Visibility(Visibility::Collapsed);
        if (args.Reason() != Microsoft::UI::Xaml::Controls::InfoBarCloseReason::CloseButton) return;
        urnw::App().sidecarHost().DismissAccountNotice();
      });

  SignUpPasswordRetiredNotice().Closed([](auto const& sender, auto const&) {
    sender.Visibility(Visibility::Collapsed);
  });

  AccountSignInButton().Click([weak = get_weak()](auto const&, auto const&) {
    if (auto self = weak.get()) self->OpenAccountSignIn({});
  });

  // The service-setup banner's one click (beta spec §3): a single elevated
  // `urnetworkd install`, whatever the banner currently says — package B made
  // the verb idempotent and starting, so "Set up", "Start" and "Update" are
  // three wordings for the same action. The label is written per state by
  // ConnectPage::ApplyServiceSetup, the same way the balance bar's title is.
  {
    Button setup;
    solidBannerAction(setup);
    setup.Click([weak = get_weak()](auto const&, auto const&) {
      if (auto self = weak.get()) self->BeginServiceSetupAction();
    });
    ServiceSetupBar().ActionButton(setup);
  }
  // The update banner's one click (beta spec §5). The checker itself lives on
  // AppController — it must run with this window closed — so the wiring here is
  // bind-then-replay, the standing-value contract SdkHost::CurrentAdvancedMode
  // spells out: this window is built on the FIRST TRAY CLICK, which can be
  // minutes after the launch check already found an update, and a handler bound
  // now with no replay would leave the banner blank until the 6-hour tick.
  {
    Button update;
    solidBannerAction(update);
    update.Click([weak = get_weak()](auto const&, auto const&) {
      if (auto self = weak.get()) self->OnUpdateBannerAction();
    });
    // found by a UI Automation driver of the update banner, with Later's
    Automation::AutomationProperties::SetAutomationId(update, L"acceptance.update.action");
    // Later, beside the banner's action while it offers a release
    // (ConnectPage::ApplyUpdateChecker shows and hides it): that release is not
    // shown again until the next launch, or a check the user asks for. The
    // label has no store id yet.
    HyperlinkButton later;
    later.Content(winrt::box_value(L"Later"));
    Automation::AutomationProperties::SetAutomationId(later, L"acceptance.update.later");
    later.Visibility(Visibility::Collapsed);
    later.Click([](auto const&, auto const&) { urnw::pages::Updates().Later(); });
    // The two share one row, the bar's content, under its message. An InfoBar
    // lays its action button out on a row of its own and its content on the
    // next: with Later there, the window at the size it opens with (480 by
    // 760) cut the link off at the bottom of the connect screen.
    StackPanel actions;
    actions.Orientation(winrt::Microsoft::UI::Xaml::Controls::Orientation::Horizontal);
    actions.Spacing(8);
    actions.Margin(Thickness{0, 0, 0, 16});
    actions.Children().Append(update);
    actions.Children().Append(later);
    UpdateBar().Content(actions);
    // The report's banner can be closed (ConnectPage::ApplyUpdateChecker
    // makes it closable when its button offers the installer): closing it is
    // its dismissal.
    UpdateBar().Closed(
        [weak = get_weak()](auto const&,
                            Microsoft::UI::Xaml::Controls::InfoBarClosedEventArgs const& args) {
          if (args.Reason() != Microsoft::UI::Xaml::Controls::InfoBarCloseReason::CloseButton) return;
          auto self = weak.get();
          if (self && self->updateSnapshot_.phase == urnw::UpdateChecker::Phase::Result) {
            urnw::pages::Updates().DismissResult();
          }
        });
    // The same row and the same close on the sign-in screen's banner
    // (MainWindow.xaml SignedOutUpdateBar), with ids of their own: the banner
    // above is inside HomeNav, collapsed while signed out, so a signed-out
    // copy is offered the update there. ApplyUpdateChecker renders both.
    {
      auto signedOutBar = SignedOutUpdateBar();
      Button signedOutUpdate;
      solidBannerAction(signedOutUpdate);
      signedOutUpdate.Click([weak = get_weak()](auto const&, auto const&) {
        if (auto self = weak.get()) self->OnUpdateBannerAction();
      });
      Automation::AutomationProperties::SetAutomationId(signedOutUpdate,
                                                        L"acceptance.update.signed-out-action");
      HyperlinkButton signedOutLater;
      signedOutLater.Content(winrt::box_value(L"Later"));
      Automation::AutomationProperties::SetAutomationId(signedOutLater,
                                                        L"acceptance.update.signed-out-later");
      signedOutLater.Visibility(Visibility::Collapsed);
      signedOutLater.Click([](auto const&, auto const&) { urnw::pages::Updates().Later(); });
      StackPanel signedOutActions;
      signedOutActions.Orientation(winrt::Microsoft::UI::Xaml::Controls::Orientation::Horizontal);
      signedOutActions.Spacing(8);
      signedOutActions.Margin(Thickness{0, 0, 0, 16});
      signedOutActions.Children().Append(signedOutUpdate);
      signedOutActions.Children().Append(signedOutLater);
      signedOutBar.Content(signedOutActions);
      // Closed, it takes no room in the sign-in column; closing a report is
      // its dismissal, as on the banner above.
      signedOutBar.Closed(
          [weak = get_weak()](Microsoft::UI::Xaml::Controls::InfoBar const& sender,
                              Microsoft::UI::Xaml::Controls::InfoBarClosedEventArgs const& args) {
            sender.Visibility(Visibility::Collapsed);
            if (args.Reason() != Microsoft::UI::Xaml::Controls::InfoBarCloseReason::CloseButton) return;
            auto self = weak.get();
            if (self && self->updateSnapshot_.phase == urnw::UpdateChecker::Phase::Result) {
              urnw::pages::Updates().DismissResult();
            }
          });
    }

    auto queue = DispatcherQueue();
    urnw::pages::Updates().SetHandler(
        [weak = get_weak(), queue](urnw::UpdateChecker::Snapshot const& snap) {
          // The checker publishes from its worker thread; marshal with the
          // payload by value, weak ref resolved on the UI thread — the same
          // shape as every SDK feed in this constructor.
          queue.TryEnqueue([weak, snap] {
            if (auto self = weak.get()) {
              self->updateSnapshot_ = snap;
              self->ApplyUpdateChecker();
            }
          });
        });
    updateSnapshot_ = urnw::pages::Updates().Current();
    ApplyUpdateChecker();
  }

  // The banner heals itself: coming back to the window (from the UAC prompt,
  // from an elevated terminal where the service was just installed by hand,
  // from anywhere) re-reads the SCM instead of trusting a stale classification.
  // The same re-activation reading heals the sign-in panel: an SSO / wallet
  // browser flow that never answered (the user closed the browser) left its
  // buttons disabled forever, so the login page re-enables them here - the
  // armed attempt is left alone, a late completion still lands.
  Activated([weak = get_weak()](auto const&,
                                Microsoft::UI::Xaml::WindowActivatedEventArgs const& args) {
    if (args.WindowActivationState() ==
        Microsoft::UI::Xaml::WindowActivationState::Deactivated) {
      // the one-tap key's words hide as soon as the window loses focus
      if (auto self = weak.get()) self->wallet_->OnWindowDeactivated();
      return;
    }
    urnw::dismiss::AppReturned();
    if (auto self = weak.get()) {
      self->RefreshServiceSetup();
      self->login_->OnWindowReactivated();
      if (self->sidecarShell_) self->sidecarShell_->OnActivated();
      self->wallet_->OnWindowActivated();
    }
  });
  RefreshServiceSetup();  // the first reading; the ctor must not block on SCM

  login_->Initialize();   // name / bonus-code debounce + resend cooldown
  wallet_->Initialize();  // wallet-address validation debounce

  // seed the plan cards from the balance store's current snapshot
  balance_ = Balance().Current();
  balancePoll_ = Balance().CurrentPoll();
  ApplyBalance();
  // ...and the crypto rows from the session's invoice
  OnCryptoInvoiceChanged(urnw::pages::CryptoInvoice().Current());

  ApplyAuthState(Sdk().IsLoggedIn() ? urnw::AuthState::LoggedIn
                                    : urnw::AuthState::LoggedOut,
                 "");
  connect_->ResyncDrawer();

  // THE MODE NOTICE CHANNEL HAD NO CONSUMER. SdkHost::SetModeNoticeHandler was
  // never called anywhere in the app, so onModeNotice_ was permanently null and
  // every notice ever published — the rpc-only banner AND every "there is no
  // session, and here is why" — went into the void. It was found from the other
  // end: after RegisterNetworkClient stopped reporting a tunnel-bootstrap
  // failure as an AUTHENTICATION failure, the replacement signal turned out not
  // to exist, and a seedphrase sign-in with no service running landed silently
  // on a home screen that could never connect.
  //
  // The window-level snackbar is what this app has. It is transient where a
  // standing banner would be better, and that is worth doing properly — but a
  // transient signal beats the nothing that was there.
  //
  // Marshalled: SdkHost invokes this with mutex_ HELD on the RefreshModeNotice
  // path, so touching XAML or calling back into SdkHost inline would deadlock.
  {
    auto queue = DispatcherQueue();
    Sdk().SetModeNoticeHandler([weak = get_weak(), queue](
                                   urnw::SdkHost::ModeNotice const& notice) {
      const bool active = notice.active;
      const bool failed = notice.kind == urnw::SdkHost::ModeNotice::Kind::SessionFailed;
      auto message = winrt::to_hstring(notice.message);
      queue.TryEnqueue([weak, active, failed, message] {
        auto self = weak.get();
        if (!self || !active || message.empty()) return;
        self->login().ShowModeNotice(message, failed);
      });
    });
    // Anything that failed BEFORE this handler existed is standing state in
    // SdkHost (sessionFailure_); this is what replays it.
    Sdk().RefreshModeNotice();
  }

  // ---- Advanced Mode (D5) ----
  // The SAME two-line pair, for the same reason. The preference is read off
  // disk in SdkHost::Initialize(), which runs at startup; this window is not
  // built until the first tray click, 25 seconds later in the case that is
  // written up on sessionFailure_. Binding a handler and waiting for a change
  // notification would mean an Advanced user's window opens Normal and stays
  // Normal, because nothing changed and no event is coming. Bind, then REPLAY
  // the standing value.
  {
    auto queue = DispatcherQueue();
    Sdk().SetAdvancedModeHandler([weak = get_weak(), queue](bool on) {
      queue.TryEnqueue([weak, on] {
        if (auto self = weak.get()) self->ApplyAdvancedMode(on);
      });
    });
    // Synchronous, not the enqueue above: this runs inside the constructor and
    // everything built after it would otherwise render its Normal reading first
    // and be corrected a frame later, which is a visible flash on the one
    // screen the mode is most obvious on.
    ApplyAdvancedMode(Sdk().CurrentAdvancedMode());
  }

  // ---- the service keeps stopping (SdkHost::CurrentServiceKeepsStopping) ----
  // The same bind-then-replay pair: a service that kept stopping before this
  // window was built is standing state in SdkHost, and no change may come to
  // say so. Marshalled: the handler runs on the pipe reader, or under
  // SdkHost's lock on a dial.
  {
    auto queue = DispatcherQueue();
    Sdk().SetServiceKeepsStoppingHandler([weak = get_weak(), queue](bool keepsStopping) {
      queue.TryEnqueue([weak, keepsStopping] {
        if (auto self = weak.get()) self->ApplyServiceKeepsStopping(keepsStopping);
      });
    });
    ApplyServiceKeepsStopping(Sdk().CurrentServiceKeepsStopping());
  }

  // ---- X's hand-back of a claim on the network's name ----
  Sdk().SetNameReturnHandler([weak = get_weak(), queue = DispatcherQueue()](std::string url) {
    queue.TryEnqueue([weak, url = std::move(url)] {
      const auto self = weak.get();
      if (self && self->sidecarShell_) self->sidecarShell_->NameReturned(url);
    });
  });
}

void MainWindow::ApplyServiceKeepsStopping(bool keepsStopping) {
  if (keepsStopping == serviceKeepsStopping_) return;
  serviceKeepsStopping_ = keepsStopping;
  if (connect_) connect_->ApplyConnectStatus();
}

MainWindow::~MainWindow() {
  // its screens' controllers close first
  computePage_.reset();
  teamRepairPage_.reset();
  sidecarShell_.reset();
  leftData_.reset();
  deletedNetwork_.reset();
  // the page dtors stop their own timers; order them explicitly rather than
  // relying on member declaration order
  connect_.reset();
  wallet_.reset();
  // its session controller closes, after the listener is dropped
  sessions_.reset();
  // a create sheet still up closes, and its key goes
  apiKeys_.reset();
  login_.reset();
  account_.reset();
  settings_.reset();
  developer_.reset();
}

void MainWindow::SetPresentationActive(bool active) {
  // the one-tap key's words hide while the window doesn't present
  if (!active) wallet_->OnWindowDeactivated();
  connect_->SetPresentationActive(active);
  // the Earnings statistics charts' clock (EXTENDER.md O8)
  wallet_->SetPresentationActive(active);
  developer_->SetPresentationActive(active);
  // R4: Network holds two SDK feeds that SdkHost closes with the presentation.
  // Without this line the close had no matching open and the provider list was
  // empty from the first deactivation onwards - the page's other half,
  // SetSelected, only fires on a navigation CHANGE.
  network_->SetPresentationActive(active);
  // the login carousel's timer: it runs only while the window is on screen
  login_->SetPresentationActive(active);
  // the Sessions page's controller polls only while the window presents, and
  // refreshes when it comes back
  sessions_->SetPresentationActive(active);
  // the crypto invoice's changes are pushed only while the window presents:
  // back on screen, it reads the current one (the balance replays the same way)
  if (active) OnCryptoInvoiceChanged(urnw::pages::CryptoInvoice().Current());
  // A product-updates address confirms from the link in its email, outside
  // the app: back on screen with Settings showing, the row is read again.
  if (active && currentTag_ == L"settings" && !previewUi_) settings_->RefreshProductUpdates();
  // the next return to the foreground is a new start for the prompt, which
  // waits only while the welcome back is this start's sheet
  if (!active) welcomeBackShown_ = false;
}

void MainWindow::SetSidecarSight(urnw::sidecar::Sight const& sight) {
  sidecarSight_ = sight;
  if (sidecarShell_) sidecarShell_->SetSight(sight);
  if (computePage_) computePage_->SetSight(sight);
  if (teamRepairPage_) teamRepairPage_->SetSight(sight);
  if (deletedNetwork_) deletedNetwork_->SetSight(sight);
  ApplyLeftData();
}

void MainWindow::ApplySignedOutNotice() {
  auto& host = urnw::App().sidecarHost();
  const char* notice = urnw::authlogout::SignOutNoticeKey(host.signOutNoticeId());
  if (!*notice) return;
  // the one that names a Team, whose name is a person's words
  login_->ShowSignedOutNotice(urnw::sidecar::Say(notice, urnw::sidecar::InSentence(host.signOutNoticeName())));
  host.SignOutNoticeSeen();
}

void MainWindow::ApplyErasing() {
  const bool erasing = urnw::App().sidecarHost().erasing();
  if (erasing == (erasing_ != nullptr)) return;
  // nothing under it takes a press or a key: the sign-out follows by itself
  HomeNav().IsEnabled(!erasing);
  // the window's own grid, as for the deleted network's page
  const auto over = Content().as<Controls::Grid>().Children();
  if (!erasing) {
    if (uint32_t at = 0; over.IndexOf(erasing_, at)) over.RemoveAt(at);
    erasing_ = nullptr;
    erasingWords_.reset();
    return;
  }
  settings_->CloseDeleteSheet();
  Controls::Grid page;
  page.Style(urnw::sidecar::kit::StyleOf(L"KitPageStyle"));
  Controls::Grid::SetRow(page, Controls::Grid::GetRow(LoginRoot()));
  Controls::StackPanel panel;
  panel.VerticalAlignment(VerticalAlignment::Center);
  panel.HorizontalAlignment(HorizontalAlignment::Center);
  panel.Spacing(16);
  Controls::ProgressRing ring;
  ring.IsActive(true);
  panel.Children().Append(ring);
  erasingWords_ = urnw::sidecar::kit::Column::MakeHead();
  panel.Children().Append(erasingWords_->root());
  page.Children().Append(panel);
  over.Append(page);
  erasing_ = page;
  // said aloud as it comes
  std::vector<urnw::sidecar::kit::Item> words;
  urnw::sidecar::AddSaid(words, "erasing", Loc("deleted_network_erasing"), urnw::sidecar::kit::Tone::Neutral);
  erasingWords_->Show(std::move(words));
}

void MainWindow::ApplyDeletedNetwork(bool signedOut) {
  signedOut_ = signedOut;
  if (signedOut && !deletedNetwork_) {
    deletedNetwork_ = std::make_unique<urnw::sidecar::account::DeletedNetworkPane>(
        urnw::App().sidecarHost(), [weak = get_weak()] {
          if (auto self = weak.get()) self->ApplyLoginRoot();
        });
    const FrameworkElement page = deletedNetwork_->root();
    Controls::Grid::SetRow(page, Controls::Grid::GetRow(LoginRoot()));
    // the window's own grid, which holds LoginRoot: Parent() can be null while the window
    // is made (ConnectPage's SameElement), and this runs in its constructor
    Content().as<Controls::Grid>().Children().Append(page);
    deletedNetwork_->SetSight(sidecarSight_);
  }
  if (deletedNetwork_) deletedNetwork_->SetSignedOut(signedOut);
}

void MainWindow::ApplyLoginRoot() {
  const bool covered = HomeNav().Visibility() == Visibility::Visible || (deletedNetwork_ && deletedNetwork_->shows());
  LoginRoot().Visibility(covered ? Visibility::Collapsed : Visibility::Visible);
  // the sign-in services belong to the sign-in screen: nothing of them is open,
  // and the server is not asked about them, while it is covered
  login_->ShowSignInMethods(!covered);
  ApplyLeftData();
}

void MainWindow::ApplyLeftData() {
  if (signedOut_ && !leftData_) {
    auto weak = get_weak();
    leftData_ = std::make_unique<urnw::sidecar::account::LeftDataPane>(
        urnw::App().sidecarHost(), LoginRoot(),
        urnw::sidecar::account::LeftDataPane::Callbacks{
            .offers =
                [weak](bool offers) {
                  if (auto self = weak.get()) {
                    self->LeftDataLink().Visibility(offers ? Visibility::Visible : Visibility::Collapsed);
                  }
                },
            .sheetOpen =
                [weak] {
                  auto self = weak.get();
                  return !self || self->sheetOpen_;
                },
            .setSheetOpen =
                [weak](bool open) {
                  if (auto self = weak.get()) self->sheetOpen_ = open;
                }});
  }
  // the page of a deleted network has an erase of its own, and stands in the sign-in's place
  const bool covered = deletedNetwork_ && deletedNetwork_->shows();
  if (leftData_) leftData_->Set(signedOut_, sidecarSight_.shown && !covered);
}

bool MainWindow::AsksAccountSignIn(std::function<void()> then) {
  if (previewUi_ || !Sdk().AccountSignInNeeded()) return false;
  OpenAccountSignIn(std::move(then));
  return true;
}

void MainWindow::OpenAccountSignIn(std::function<void()> then) {
  OpenAccountSignIn("account_sign_in_body", [then = std::move(then)](bool kept) {
    if (kept && then) then();
  });
}

bool MainWindow::OpenAccountSignIn(const char* whyKey, std::function<void(bool kept)> closed) {
  if (accountSignInOpen_ || sheetOpen_) return false;
  accountSignInOpen_ = true;
  accountSignInClosed_ = std::move(closed);
  HomeNav().Visibility(Visibility::Collapsed);
  ShowOverSignIn(false);
  ApplyLoginRoot();
  login_->BeginAccountSignIn(whyKey, [weak = get_weak()](bool kept) {
    if (auto self = weak.get()) self->CloseAccountSignIn(kept);
  });
  return true;
}

void MainWindow::ShowOverSignIn(bool shown) {
  const auto show = [shown](UIElement const& over, bool stands) {
    over.Visibility(shown && stands ? Visibility::Visible : Visibility::Collapsed);
  };
  show(OnboardingOverlay(), onboarding_ && onboarding_->Visible());
  show(ComputePageOverlay(), computePage_ != nullptr);
}

void MainWindow::CloseAccountSignIn(bool kept) {
  if (!accountSignInOpen_) return;
  accountSignInOpen_ = false;
  const auto closed = std::exchange(accountSignInClosed_, nullptr);
  login_->EndAccountSignIn();
  if (Sdk().IsLoggedIn()) HomeNav().Visibility(Visibility::Visible);
  ShowOverSignIn(true);
  ApplyLoginRoot();
  if (!kept) {
    AccountSignInButton().Focus(FocusState::Programmatic);
    if (closed) closed(false);
    return;
  }
  // what stood in the pages' places, whichever of them asked
  if (AccountSignInView().Visibility() == Visibility::Visible) ShowDestination(currentTag_);
  if (sidecarShell_) sidecarShell_->OnAccountSignIn();
  if (closed) closed(true);
}

void MainWindow::SetSidecarLocked(bool locked) {
  if (sidecarShell_) sidecarShell_->SetLocked(locked);
}

void MainWindow::LeaveOutOfCapture(bool leave) {
  // a preview's secrets are written in it, and it is there to be photographed
  if (previewUi_) return;
  if (sidecarCaptureEnds_) sidecarCaptureEnds_.Stop();
  if (leave) {
    if (sidecarCapture_) return;
    HWND hwnd{};
    if (auto native = get_strong().try_as<::IWindowNative>()) native->get_WindowHandle(&hwnd);
    sidecarCapture_ = std::make_unique<urnw::btkeyplatform::CaptureExclusion>(hwnd);
    return;
  }
  if (!sidecarCapture_) return;
  if (!sidecarCaptureEnds_) {
    // the picture without the secret is drawn first, and a sheet that had it fades
    sidecarCaptureEnds_ = DispatcherQueue().CreateTimer();
    sidecarCaptureEnds_.Interval(std::chrono::milliseconds(300));
    sidecarCaptureEnds_.IsRepeating(false);
    sidecarCaptureEnds_.Tick([weak = get_weak()](auto const&, auto const&) {
      if (auto self = weak.get()) self->sidecarCapture_.reset();
    });
  }
  sidecarCaptureEnds_.Start();
}

// ---- strings -------------------------------------------------------------
// Every label in the window, from the shared localization store (Localization.h).
// The XAML carries no user-facing text: the ids below are the store's key ids, so
// a missing key renders as the id itself instead of an empty control. Runs once,
// on the UI thread, before the window is shown; the dynamic labels (status,
// counts, verdicts) are seeded here and then owned by the state relays.

void MainWindow::ApplyStrings() {
  AccountSignInViewHeading().Text(Loc("account_sign_in_title"));
  AccountSignInViewText().Text(Loc("account_sign_in_body"));
  AccountSignInButton().Content(winrt::box_value(Loc("sign_in")));
  Title(Loc("app_name"));
  BrandText().Text(Loc("app_name"));

  // navigation (R1: 5 destinations + footer). The store has no key yet for
  // "home", "help" or "diagnostics", so the closest shipped strings stand in
  // (Connect / Support / Developer) - reported as needed store additions.
  ConnectNavItem().Content(LocBox("connect"));      // Home
  NetworkNavItem().Content(LocBox("network"));      // Network
  WalletNavItem().Content(LocBox("earnings"));      // Earnings (wallet + leaderboard)
  AccountNavItem().Content(LocBox("account"));      // Account
  SupportNavItem().Content(LocBox("support"));      // Help (footer)
  SettingsNavItem().Content(LocBox("settings"));    // Settings (footer)
  // DeveloperNavItem (Diagnostics, footer) is painted by the page: the store has
  // no key for the developer surface yet, so it goes through the same fallback
  // the rest of that screen uses (DeveloperPage.cpp, Dev()).

  login_->ApplyStrings();
  connect_->ApplyStrings();
  network_->ApplyStrings();
  account_->ApplyStrings();
  wallet_->ApplyStrings();
  settings_->ApplyStrings();
  // the rows ApplyStrings builds start hidden: re-apply the plan's store, the
  // payment failed notice and the free trial's line, and the hosted proxies
  // row's note
  settings_->ApplySubscriptionStore(balance_.subscriptionStoreFamily);
  settings_->ApplySubscriptionState(balance_.subscriptionState);
  settings_->ApplyHostedProxies(hostedProxies_);
  referrals_->ApplyStrings();
  sessions_->ApplyStrings();
  apiKeys_->ApplyStrings();
  licenses_->ApplyStrings();
  developer_->ApplyStrings();
}

// ---- the one responsive switch (D4) ----------------------------------------
//
// Every destination declares the SAME two states in markup - Narrow (what the
// markup plainly says) and Wide (the horizontal composition) - and this is the
// only thing in the app that switches between them. One handler, one number,
// seven groups: a per-page SizeChanged would be seven places for the app to
// stop agreeing with itself about what "wide" means.
//
// It is code, and VisualStateManager was tried first and does not work in this
// shell. Both halves were measured, not read in a doc:
//
//   * AdaptiveTrigger never fires. It listens for size changes on
//     Window.Current, which is null in a WinUI 3 desktop app. A trigger with
//     MinWindowWidth="1" and one Margin setter changed nothing at 1400px.
//   * With a plain boolean StateTrigger flipped from here, the trigger DID go
//     active (the log line below proved it) and the Setters still did not
//     apply: VisualStateGroups attached to a plain layout Grid are never
//     processed, because nothing bootstraps them. GoToState is no help - it
//     takes a Control and reads the groups off that control's TEMPLATE root -
//     and WinUI 3 has no GoToElementState. Wrapping each destination in a
//     templated ContentControl would work and would also move every x:Name in
//     this file into a template namescope, i.e. delete every accessor the
//     seven page units are written against.
//
// So the markup keeps the SHAPE (named columns, named panes, the narrow
// reading as the plain reading) and this one function carries the differences.
// One function rather than seven page-level SizeChanged handlers is the point:
// there is exactly one place where the app decides what "wide" means.

void MainWindow::ApplyBreakpoint() {
  auto root = Content().try_as<FrameworkElement>();
  if (!root) return;
  // ActualWidth is in DIPs, which is what the breakpoint is stated in: on this
  // machine's 125% display a "1400px" window is 1120dip, and a breakpoint
  // compared against physical pixels would fire in the wrong place on every
  // machine with a different scale.
  const double width = root.ActualWidth();
  // ...and the width that decides how many PANES fit is the nav CONTENT's, not
  // the window's. HomeNav is PaneDisplayMode=Auto (MainWindow.xaml): it docks
  // its OpenPaneLength (220) at the 1008epx expanded threshold and the 48
  // compact rail at 641, so a window GROWING across 1008 shrinks its content
  // by 172dip. A pane gate read on the window opened pane C with the same
  // pixel the nav took - at 1008 the activity star pane dropped from ~245dip
  // to ~76dip precisely as the window grew (the documented inversion).
  // HomeContentRoot fills the nav's content host (HomeContentShell, whose one
  // column it shares with the account sign-in notice above it), so its width
  // is the window minus whatever the nav currently docks, in every nav mode,
  // and a gate read on it can never open a pane with the nav's pixel.
  const double content = HomeContentRoot().ActualWidth();
  // Zero is the login root (HomeNav collapsed): there is no pane layout to
  // decide. Home's first show re-fires through HomeContentRoot's own
  // SizeChanged hook (see the ctor).
  if (content <= 0) return;
  // Three destinations keep reading the WINDOW below (Earnings, Account,
  // Settings): their gates sit far past the 1008 dock (900/1500/1900), so the
  // nav's re-dock only narrows their panes and never folds one - no inversion
  // to fix, and their fold behavior stays byte-identical to what it was.
  const bool wide = urnw::kit::kWideBreakpointDip <= content;
  const bool ultra = urnw::kit::kUltraWideDip <= content;
  // Home's third pane has its own gate (kConnectThreePaneContentDip), wider
  // than `wide`, so the early-out has to test it as a third applied state:
  // a drag across it with `wide` and `ultra` both unchanged must still re-run.
  const bool connectThree = kConnectThreePaneContentDip <= content;
  // The list the sidecar's shell docks beside a destination is not the
  // destination's: 0 while the shell is closed.
  const double page = width - (sidecarShell_ ? sidecarShell_->DockedWidth() : 0.0);
  const bool twoPanes = 640.0 <= page;
  const bool stripTraffic = kStatusStripTrafficFloorDip <= width;
  const bool earningsThree = 1500.0 <= page;
  const bool earningsTwo = 900.0 <= page;
  const bool accountFour = 1900.0 <= page;
  const bool accountThree = 1500.0 <= page;
  const bool accountTwo = 900.0 <= page;
  const bool settingsThree = 1400.0 <= page;
  const bool settingsTwo = 900.0 <= page;
  // EVERY gate is computed above the early-out and EVERY gate is one of the
  // applied states it compares, because a gate the early-out does not compare
  // is a gate a resize can cross without re-running the layout - the panes
  // keep whatever an older size decided. That shipped: only the three content
  // gates were tracked, so a drag that crossed only 640, 900, 1500 or 1900
  // returned early - Earnings shrunk 1300 -> 640 with both panes crushed side
  // by side, and Home kept two crushed panes at 512dip with its 640 fold never
  // applied. Each gate is one cheap compare (SizeChanged fires on every pixel
  // of a drag); the stale panes were the expensive part.
  if (breakpointApplied_ && wide == wideLayout_ && ultra == ultraLayout_ &&
      connectThree == connectThreeLayout_ && twoPanes == twoPanesLayout_ &&
      stripTraffic == stripTrafficLayout_ &&
      earningsThree == earningsThreeLayout_ && earningsTwo == earningsTwoLayout_ &&
      accountFour == accountFourLayout_ && accountThree == accountThreeLayout_ &&
      accountTwo == accountTwoLayout_ && settingsThree == settingsThreeLayout_ &&
      settingsTwo == settingsTwoLayout_) return;
  breakpointApplied_ = true;
  wideLayout_ = wide;
  ultraLayout_ = ultra;
  connectThreeLayout_ = connectThree;
  twoPanesLayout_ = twoPanes;
  stripTrafficLayout_ = stripTraffic;
  earningsThreeLayout_ = earningsThree;
  earningsTwoLayout_ = earningsTwo;
  accountFourLayout_ = accountFour;
  accountThreeLayout_ = accountThree;
  accountTwoLayout_ = accountTwo;
  settingsThreeLayout_ = settingsThree;
  settingsTwoLayout_ = settingsTwo;

  // ---- Home: HOW MANY PANES FIT ---------------------------------------------
  //
  // R3 deleted Home's card layout outright, and with it everything this branch
  // used to do. There is no centring column, no MaxWidth cap, and no Reparent:
  // the three panes are declared where they live and they always fill the
  // window. All that is left to decide is how many of them there is room FOR,
  // which is a width question and nothing else.
  //
  //   >= 1042dip   three panes   connect(330) | activity(*) | statistics(380)
  //   <  1042dip   two panes     connect(330) | activity(*)
  //
  // 1042 ON THE CONTENT, and wider than the app-wide 1000: pane C opens only
  // when the activity star pane keeps a rail's width of its own - 330 (A) + 1
  // + 330 (activity's floor) + 1 + 380 (C), the arithmetic
  // kConnectThreePaneContentDip carries. The old gate was the app-wide
  // breakpoint read on the WINDOW: with the expanded nav docked that is a
  // 780dip content, pane C opened into it, and the activity "table" read
  // ~76dip - opened by the same pixel that grew the window.
  //
  // The statistics pane is the one that folds because it is the inspector: its
  // charts, session figures, contracts, split rules and DNS are all reachable
  // from the sheets its group headers open, so it just stops being on screen at
  // the same time. But those group headers fold WITH the pane (and the Advanced
  // inspector's Reason-row link, the transport bar and the provider-locations
  // line fold with theirs), which is exactly the "content with no second door"
  // the fold rule bars - so the sheets' doors are built twice, Support-contact
  // style: once in pane C and once in ConnectPage's fold-gated section at the
  // foot of pane A, shown exactly while pane C is folded (ApplyPaneCFolded,
  // pushed just below). The transport settings door rides with them because it
  // covers the 640dip fold too: the transport bar lives in pane B.
  //
  // Below ~640dip OF WINDOW the connect pane would leave the activity pane too
  // narrow to be a table, so it takes the whole window and activity folds too.
  // This gate stays on the window on purpose: it is the flyout question, and
  // it cannot invert - the compact rail docking at 641 narrows the activity
  // pane by 48 but never folds it, and the expanded dock at 1008 happens
  // 368dip past the gate. The gate itself is computed above the early-out,
  // with the rest - see the comment there.
  SetWidth(ConnectPaneCColumn(), connectThree ? 380 : 0);
  ConnectPaneCRule().Visibility(connectThree ? Visibility::Visible : Visibility::Collapsed);
  ConnectPaneC().Visibility(connectThree ? Visibility::Visible : Visibility::Collapsed);
  // the connect pane is a fixed rail beside a table, EXCEPT when it is the only
  // pane left, where it takes the star and the activity pane closes
  if (twoPanes) {
    SetWidth(ConnectPaneAColumn(), 330);
    SetStar(ConnectPaneBColumn(), 1);
    ConnectPaneB().Visibility(Visibility::Visible);
    ConnectPaneBRule().Visibility(Visibility::Visible);
  } else {
    SetStar(ConnectPaneAColumn(), 1);
    SetWidth(ConnectPaneBColumn(), 0);
    ConnectPaneB().Visibility(Visibility::Collapsed);
    ConnectPaneBRule().Visibility(Visibility::Collapsed);
  }
  // The fold rule's second doors: the page mirrors the gate this function just
  // applied (the same push shape as ApplyAdvancedMode - the window computes the
  // one gate, the page renders it) and shows pane A's fold-gated section exactly
  // while pane C is folded. See the note above the gate arithmetic.
  connect_->ApplyPaneCFolded(!connectThree);
  // ...and how many panes the two gates left on screen: the slow-internet pill
  // rides the rightmost one's header (ConnectPage::ApplyPaneCount)
  connect_->ApplyPaneCount(connectThree ? 3 : twoPanes ? 2 : 1);

  // ---- Network: the list, and what one row IS ------------------------------
  // The inverse of Home's rail: here the LIST takes the star and the detail is
  // the fixed column, because a location row is a name and a figure and gains
  // nothing past a few hundred dips, while the detail pane is a fixed set of
  // key/value rows that gains nothing either. 400 rather than Home's 380: the
  // longest row in it is a country name beside a provider count.
  //
  // Below the breakpoint the detail folds and the list takes the window. Nothing
  // becomes unreachable: selecting a row still connects, which is the only thing
  // the detail pane's content is about.
  //
  // This gate had Home's 1008 inversion in the same shape: read on the window,
  // the nav's expanded dock and the detail pane's opening landed on the same
  // pixel, and the list dropped 959 -> 387dip as the window GREW. Read on the
  // content the two can no longer coincide, and at the gate the list keeps
  // 1000 - 400 - 1 = 599dip.
  SetWidth(NetworkPaneBColumn(), wide ? 400 : 0);
  NetworkPaneBRule().Visibility(wide ? Visibility::Visible : Visibility::Collapsed);
  NetworkPaneB().Visibility(wide ? Visibility::Visible : Visibility::Collapsed);

  // ---- Earnings: sources, ledger, explanation ------------------------------
  // Home's shape again: a fixed rail of the figures and the wallets, a wide
  // middle that is the TABLE, and a fixed rail of the reasons the table reads
  // the way it does.
  //
  //   >= 1500dip   three panes   wallets(360) | ledger(*) | points(380)
  //   >=  900dip   two panes     wallets(360) | ledger(*)
  //   <   900dip   one pane      ledger(*)
  //
  // The points rail folds first and the LEDGER is what survives to the smallest
  // width, because a payouts table is the thing a user opens this destination
  // to read; points and reliability explain a number they can already see.
  // The gates are computed above the early-out, with the rest.
  SetWidth(WalletPaneCColumn(), earningsThree ? 380 : 0);
  WalletPaneCRule().Visibility(earningsThree ? Visibility::Visible : Visibility::Collapsed);
  WalletPaneC().Visibility(earningsThree ? Visibility::Visible : Visibility::Collapsed);
  SetWidth(WalletPaneAColumn(), earningsTwo ? 360 : 0);
  WalletPaneBRule().Visibility(earningsTwo ? Visibility::Visible : Visibility::Collapsed);
  WalletPaneA().Visibility(earningsTwo ? Visibility::Visible : Visibility::Collapsed);
  // The fold rule's doors, in the same applied-state pass as the gates (the
  // fold-doors design note's placement rule: moved on SizeChanged, the rows
  // could be stranded by the early-out above). The overflow is pane A's command
  // door exactly while the rail is folded; the fold hosts hold pane C's rows.
  EarningsActionsButton().Visibility(earningsTwo ? Visibility::Collapsed
                                                 : Visibility::Visible);
  ApplyWalletFold(earningsThree, earningsTwo);

  // ---- Account: plan, identity, codes ---------------------------------------
  // Home's shape, applied to an account: a fixed rail of figures, a wide middle
  // that is the one list worth widening, and a fixed table on the right.
  //
  //   >= 1900dip   four panes    plan(360) | account(*) | extenders(380) | codes(380)
  //   >= 1500dip   three panes   plan(360) | account(*) | extenders(380)
  //   >=  900dip   two panes     plan(360) | account(*)
  //   <   900dip   one pane      account(*)
  //
  // The codes table folds first because it is a record, not a control: nothing
  // in it is actionable and Redeem lives in the plan pane. Below 640 the PLAN
  // pane folds rather than the account pane, because at that width a 360 rail
  // beside a ~340 column is two half-columns and neither is readable - and the
  // usage figures are also on the status strip and the tray.
  // 1500 for the third pane, not the app-wide 1000. Measured at 1240 with three
  // panes open: the nav pane takes 220, the plan rail 360 and the codes table
  // 380, which left the account list 278dip - and a row that is a label, a value
  // and a Copy button in 278dip renders as "..." beside "Please login to
  // URnetwork". A pane that cannot show its labels is not a pane.
  //
  // EXTENDERS (connect/EXTENDER.md K6) is the fourth pane, and it takes the
  // THIRD slot in the fold order rather than the fourth. The rule this
  // generalises is the one already written above: the codes table folds first
  // because it is a RECORD, nothing in it is actionable, and the same sentence
  // decides between it and a pane that is entirely controls - the extender dns
  // name, the gossip url, the manual host list, share and import. So codes need
  // a fourth column's worth of room; extenders keep the third.
  // The gates are computed above the early-out, with the rest.
  SetWidth(AccountPaneCColumn(), accountFour ? 380 : 0);
  AccountPaneCRule().Visibility(accountFour ? Visibility::Visible : Visibility::Collapsed);
  AccountPaneC().Visibility(accountFour ? Visibility::Visible : Visibility::Collapsed);
  SetWidth(AccountPaneDColumn(), accountThree ? 380 : 0);
  AccountPaneDRule().Visibility(accountThree ? Visibility::Visible : Visibility::Collapsed);
  AccountPaneD().Visibility(accountThree ? Visibility::Visible : Visibility::Collapsed);
  SetWidth(AccountPaneAColumn(), accountTwo ? 360 : 0);
  AccountPaneBRule().Visibility(accountTwo ? Visibility::Visible : Visibility::Collapsed);
  AccountPaneA().Visibility(accountTwo ? Visibility::Visible : Visibility::Collapsed);
  // The fold rule's doors, in the same applied-state pass as the gates: the
  // plan pane's action rows and the whole extender section are reparented into
  // pane B's fold hosts (pane B survives to the smallest width).
  ApplyAccountFold(accountThree, accountTwo);

  // (Leaderboard's branch is gone with its destination: it is a tab inside
  // Earnings' ledger pane now, and shares that pane's widths.)

  // ---- Settings: three constrained columns ---------------------------------
  // Windows guidance says settings is a single column of rows at a constrained
  // width; the pane model says full bleed with no cap. Three equal star columns
  // split the difference.
  //
  //   >= 1400dip   three panes   general | device | about
  //   >=  900dip   two panes     general | device
  //   <   900dip   one pane      general
  //
  // About folds first, and the fold rule bars a foldable pane from owning
  // content with no second door - the version rows were exactly such content,
  // and About was once deleted over it. The rule now has its answer in
  // SettingsPage: the version rows and the Licenses row build fold copies at
  // the foot of General, and below 900 the Device pane's Advanced-mode toggle
  // does the same. The two gates below are computed above the early-out, with
  // the rest - settingsThree in particular must stay a tracked applied state,
  // or the About pane's fold is the next stale-layout bug.
  SetStar(SettingsPaneCColumn(), settingsThree ? 1 : 0);
  SettingsPaneCRule().Visibility(settingsThree ? Visibility::Visible : Visibility::Collapsed);
  SettingsPaneC().Visibility(settingsThree ? Visibility::Visible : Visibility::Collapsed);
  SetStar(SettingsPaneBColumn(), settingsTwo ? 1 : 0);
  SettingsPaneBRule().Visibility(settingsTwo ? Visibility::Visible : Visibility::Collapsed);
  SettingsPaneB().Visibility(settingsTwo ? Visibility::Visible : Visibility::Collapsed);
  // The page mirrors the gates just applied (the same push shape as Home's
  // ApplyPaneCFolded above): pane A's fold-gated copies show exactly while the
  // pane each copies is folded - the Advanced toggle with pane B, the version
  // rows and the Licenses row with About.
  settings_->ApplyPaneBFolded(!settingsTwo);
  settings_->ApplyAboutPaneVisible(settingsThree);
  // The Licenses page, shown in Settings' place, splits list | detail at the
  // same width Settings keeps two panes.
  licenses_->ApplyBreakpoint(settingsTwo);

  // ---- Support: the form, and the way to reach a human beside it -----------
  //
  //   >= 1000dip   two panes   feedback(*) | support(360)
  //   <  1000dip   one pane    feedback(*)
  //
  // (1000dip OF NAV CONTENT, like Network above - the fold read on the window
  // had the same 1008 inversion, and at the gate the form keeps 1000 - 360 - 1
  // = 639dip.)
  //
  // Pane B is the fixed column for the same reason Network's detail pane is:
  // it is a sentence and a link row, and prose gains nothing past a few
  // hundred dips, while the form it sits beside is the thing that should take
  // whatever width the window has.
  //
  // The fold is NOT reachability-losing: pane B's contents are built twice
  // (SettingsPage::BuildSupportContactSection), once into the pane and once
  // into SupportContactInline under the Send button, and below the breakpoint
  // the inline copy shows instead. On a destination named Support the mailto
  // is the one link with no second door anywhere else in the app, so it is
  // the one pane whose content may not fold away.
  SetWidth(SupportPaneBColumn(), wide ? 360 : 0);
  SupportPaneBRule().Visibility(wide ? Visibility::Visible : Visibility::Collapsed);
  SupportPaneB().Visibility(wide ? Visibility::Visible : Visibility::Collapsed);
  SupportContactInline().Visibility(wide ? Visibility::Collapsed : Visibility::Visible);

  // ---- the status strip ----------------------------------------------------
  // Captions off below the breakpoint. The app's minimum window is 400dip
  // (WindowShell kMinWidthDips) and four captioned fields want ~600, so at the
  // flyout sizes the right-hand fields were simply running off the edge -
  // silently, which is the one thing a status line must not do. Without the
  // captions the same four fields fit from ~520dip, and they are still the
  // values' accessible names, so a screen reader loses nothing.
  //
  // D5: the four Advanced fields are in this loop too, but captions were NOT
  // enough for them. Measured at the 720x520 minimum with the mode on: eight
  // fields ran off the right edge and RPC and Raw were cut in half -- the exact
  // silent overflow the caption rule exists to stop, just four fields later. So
  // below the breakpoint the Advanced fields are dropped ENTIRELY rather than
  // shortened; the same values are on the Developer destination, which is
  // revealed in this mode anyway. ApplyStatusStrip owns that (it is also the
  // signed-out gate) and is called from here so a resize applies it.
  //
  // The strip FLOOR is the same rule one field earlier: below
  // kStatusStripTrafficFloorDip even the four caption-less fields no longer
  // fit, and the traffic field was the one cut in half (verified live at a
  // 400dip window). ApplyStatusStrip drops it and its separator there too,
  // through statusTrafficParts_, the same handle-and-gate shape as the
  // advanced four. The floor constant carries the measured arithmetic, and
  // where the reading lives while it is off the strip.
  for (auto const* field : {&statusNetwork_, &statusProvider_, &statusTraffic_,
                            &statusMode_, &statusRoutes_, &statusRpcPort_,
                            &statusRaw_}) {
    if (field->caption) {
      field->caption.Visibility(wide ? Visibility::Visible : Visibility::Collapsed);
    }
  }
  ApplyStatusStrip();

  // Both widths go in the log: the gates read the content, and the next
  // inversion-shaped bug will need the window beside it to see the nav's dock.
  urnw::LogInfo("layout: {} at {:.0f}dip of nav content (window {:.0f}dip){}",
                ultra ? "ultra" : wide ? "wide" : "narrow", content, width,
                connectThree ? ", Home in three panes" : "");
}

// ---- the fold doors (docs/superpowers/2026-09-29-fold-doors-design.md) -------

// Where every reparented row lives at rest, captured on the first breakpoint
// application. STRUCTURAL, not Parent()'s: measured live, Parent() answers
// NULL for every account element at ctor time (the account view is not yet
// attached when the first ApplyBreakpoint runs, and the wallet view is) - the
// pre-R3 Reparent's comment trail warned about exactly this. The homes are the
// named pane containers; the index within each comes from the identity search,
// which is what FoldBack's ascending-order restore relies on.
void MainWindow::RecordFoldHomes() {
  if (foldHomesRecorded_) return;
  foldHomesRecorded_ = true;
  auto record = [](FrameworkElement const& element, Panel const& panel, FoldHome& home) {
    home.parent = panel;
    if (uint32_t i = FoldIndexOf(panel, element); i != static_cast<uint32_t>(-1)) {
      home.index = i;
    }
  };
  record(ProtocolNetworkHost(), WalletPaneCStack(), protocolNetworkHome_);
  record(PointsNetworkHost(), WalletPaneCStack(), pointsNetworkHome_);
  record(DataRankingHost(), WalletPaneCStack(), dataRankingHome_);
  record(WalletProviderTransportBarRow(), WalletPaneCStack(), walletTransportHome_);
  record(WalletPaneCFold(), WalletPaneAStack(), walletPaneCFoldHome_);
  record(AccountUpgradeButton(), AccountPaneAStack(), accountUpgradeHome_);
  record(RedeemRowButton(), AccountPaneAStack(), redeemRowHome_);
  record(AccountPlanExtraHost(), AccountPaneAStack(), accountPlanExtraHome_);
  // the extender host is pane D's scroller Content directly (a ContentControl
  // home; the index is unused on that shape)
  accountExtenderHome_.parent = AccountPaneDScroll();
}

// EARNINGS. Below 1500 pane C folds, and its state-writing rows have no second
// door: the points network block and the own-rank + public-toggle block (both
// direct API writes with echo guards, not sheet doors) and the provider
// transport row (its sheet's only door). They are
// REPARENTED into WalletPaneCFold at the foot of pane A's scroll - and below
// 900 pane A folds too, so the host itself moves into the ledger pane's foot
// strip (the note's option i: the rows ride with the host, wiring untouched).
// The visibility writers (ShowBoard, ApplyStatsSections) hold element
// references, so they keep working across the move.
//
// The Protocol board's block (the banners, the own-status card, the
// explainer) folds elsewhere: to the top of the board's own scroll, ahead of
// its rows, which is the design's compact order (apple/LEADERTOP.md §3:
// banner, card, explainer, then the list). A card with a chart does not fit
// the 132px foot strip, and at the foot of the wallet rail it would sit far
// from the list it explains.
void MainWindow::ApplyWalletFold(bool earningsThree, bool earningsTwo) {
  RecordFoldHomes();
  auto fold = WalletPaneCFold();
  if (earningsThree) {
    // ascending recorded-index order within pane C's stack - see FoldBack
    FoldBack(ProtocolNetworkHost(), ProtocolCompactHost(), protocolNetworkHome_.parent,
             protocolNetworkHome_.index);
    FoldBack(PointsNetworkHost(), fold, pointsNetworkHome_.parent, pointsNetworkHome_.index);
    FoldBack(DataRankingHost(), fold, dataRankingHome_.parent, dataRankingHome_.index);
    FoldBack(WalletProviderTransportBarRow(), fold, walletTransportHome_.parent,
             walletTransportHome_.index);
    fold.Visibility(Visibility::Collapsed);
  } else {
    FoldIn(ProtocolNetworkHost(), ProtocolCompactHost(), protocolNetworkHome_.parent);
    FoldIn(PointsNetworkHost(), fold, pointsNetworkHome_.parent);
    FoldIn(DataRankingHost(), fold, dataRankingHome_.parent);
    FoldIn(WalletProviderTransportBarRow(), fold, walletTransportHome_.parent);
    fold.Visibility(Visibility::Visible);
  }
  if (earningsTwo) {
    FoldBack(fold, WalletPaneBFootHost(), walletPaneCFoldHome_.parent,
             walletPaneCFoldHome_.index);
    WalletPaneBFoot().Visibility(Visibility::Collapsed);
  } else {
    FoldIn(fold, WalletPaneBFootHost(), walletPaneCFoldHome_.parent);
    WalletPaneBFoot().Visibility(Visibility::Visible);
  }
}

// ACCOUNT. Below 900 the plan pane folds: its figures are readings with second
// doors (the status strip and the tray), but its three action rows - upgrade,
// redeem, manage subscription - are the pane's only commands, so they are
// REPARENTED into AccountPlanFoldHost. Below 1500 the extender pane folds, and
// its share/import sheets' only door plus the dns/gossip/hosts fields live in
// one named host, so the WHOLE AccountExtenderHost moves into
// AccountExtenderFoldHost (pane B survives to the smallest width, so nothing
// further is needed below 900). The extender's build-once guard, save handlers
// and re-localization registry all hold element references, not tree paths.
void MainWindow::ApplyAccountFold(bool accountThree, bool accountTwo) {
  RecordFoldHomes();
  auto planFold = AccountPlanFoldHost();
  if (accountTwo) {
    // ascending recorded-index order within pane A's stack - see FoldBack
    FoldBack(AccountUpgradeButton(), planFold, accountUpgradeHome_.parent,
             accountUpgradeHome_.index);
    FoldBack(RedeemRowButton(), planFold, redeemRowHome_.parent, redeemRowHome_.index);
    FoldBack(AccountPlanExtraHost(), planFold, accountPlanExtraHome_.parent,
             accountPlanExtraHome_.index);
    planFold.Visibility(Visibility::Collapsed);
  } else {
    FoldIn(AccountUpgradeButton(), planFold, accountUpgradeHome_.parent);
    FoldIn(RedeemRowButton(), planFold, redeemRowHome_.parent);
    FoldIn(AccountPlanExtraHost(), planFold, accountPlanExtraHome_.parent);
    planFold.Visibility(Visibility::Visible);
  }
  auto extenderFold = AccountExtenderFoldHost();
  if (accountThree) {
    FoldBack(AccountExtenderHost(), extenderFold, accountExtenderHome_.parent,
             accountExtenderHome_.index);
    extenderFold.Visibility(Visibility::Collapsed);
  } else {
    FoldIn(AccountExtenderHost(), extenderFold, accountExtenderHome_.parent);
    extenderFold.Visibility(Visibility::Visible);
  }
}

// ---- the persistent status strip (D4) --------------------------------------
//
// ProtonVPN pins an IP / country / provider line to the bottom of the window on
// every destination. This app had no equivalent: the connection state existed
// only on Connect, so on five of the seven destinations there was no way at all
// to tell whether traffic was flowing without navigating away from what you
// were doing.
//
// Three facts, in the order Proton reads them: WHAT the client is doing (a
// state-coloured dot and the same wording the connect screen uses), WHOSE
// network it is doing it on, and THROUGH WHOM. The traffic field closes it,
// because "connected" and "carrying packets" are different claims and this
// client can be the first without being the second (an rpc-only session is
// exactly that, and LiveStats clamps its counters to say so).
//
// Built rather than declared: the product tiering decision (spec 511c26c) makes
// this the flagship Advanced Mode surface, and four more fields must cost four
// more calls to MakeStatusField.

void MainWindow::BuildStatusStrip() {
  auto fields = StatusStripFields();
  fields.Children().Clear();
  statusSessionParts_.clear();
  statusAdvancedParts_.clear();
  statusTrafficParts_.clear();

  // The strip as a whole is a landmark: one accessible name over the row, so a
  // screen reader announces "URnetwork Status" and then the fields, instead of
  // four unrelated values at the end of every page.
  Automation::AutomationProperties::SetName(StatusStrip(), Loc("urnetwork_status"));

  // Field 1 carries NO caption. The dot and the word beside it already say what
  // they are, and "URnetwork Status: Connected" in a 12sp strip is the caption
  // spending more room than the fact. Its accessible name supplies what the
  // caption would have.
  statusState_ = urnw::kit::MakeStatusField(hstring{}, /*withDot=*/true,
                                            Loc("urnetwork_status"));
  fields.Children().Append(statusState_.root);

  auto section = [&](urnw::kit::StatusField& field, std::string_view labelKey) {
    auto rule = urnw::kit::MakeStatusSeparator();
    fields.Children().Append(rule);
    field = urnw::kit::MakeStatusField(Loc(labelKey));
    fields.Children().Append(field.root);
    statusSessionParts_.push_back(rule);
    statusSessionParts_.push_back(field.root);
  };
  section(statusNetwork_, "network");
  section(statusProvider_, "selected_provider");
  section(statusTraffic_, "data");
  // ...and the traffic pair on its own list too, so the strip floor
  // (kStatusStripTrafficFloorDip) can drop exactly those the way the breakpoint
  // drops the advanced four. The last two parts the lambda appended are that
  // pair; they stay in statusSessionParts_ as well (a sign-out hides them with
  // the rest), this is the narrower handle for the width rule.
  statusTrafficParts_.assign(statusSessionParts_.end() - 2, statusSessionParts_.end());

  // ---- ADVANCED DENSITY (D5) ----------------------------------------------
  // The promise this strip was built to keep: four more facts cost four more
  // calls to MakeStatusField and no layout change. They do.
  //
  // These four are what an operator asks when the three above look fine and the
  // client still is not carrying traffic, and NOT ONE of them is inferable from
  // the Normal reading: which KIND of session the service granted, whether
  // routes and DNS are installed RIGHT NOW, where the rpc endpoint is, and what
  // the SDK said before LiveStats clamped it. `mode` and `routes_installed` in
  // particular are the difference between "connected" and "carrying packets",
  // which is the distinction this strip exists to keep visible.
  //
  // Their labels are Adv() ids, store keys of their own. See pages::Adv in
  // PageContext.h.
  //
  // NOT here, and reported rather than invented: the egress interface index.
  // The spec's advanced list names it, the driver knows it, and nothing on the
  // app side of the pipe carries it — proto::TunnelStatus has state, mode,
  // rpc_listen_hostport, routes_installed, service_version and two counters, and
  // no interface at all. A field that would have to be made up is not a field.
  if (advancedMode_) {
    auto advSection = [&](urnw::kit::StatusField& field, hstring const& label) {
      auto rule = urnw::kit::MakeStatusSeparator();
      fields.Children().Append(rule);
      field = urnw::kit::MakeStatusField(label);
      fields.Children().Append(field.root);
      statusSessionParts_.push_back(rule);
      statusSessionParts_.push_back(field.root);
      // ...and separately, so the breakpoint can drop these four without
      // touching the three the Normal reading needs.
      statusAdvancedParts_.push_back(rule);
      statusAdvancedParts_.push_back(field.root);
    };
    advSection(statusMode_, Adv("adv_session_mode", L"Session"));
    advSection(statusRoutes_, Adv("adv_routes", L"Routes"));
    advSection(statusRpcPort_, Adv("adv_rpc", L"RPC"));
    advSection(statusRaw_, Adv("adv_raw_status", L"Raw status"));

    // ---- the mode tag ------------------------------------------------------
    // A standing "Advanced" tag closing the strip while the mode is on: the
    // mode changes what half the surfaces in the app mean, so the chrome
    // should say which reading it is in. Caption-less, like the state field -
    // the word IS the fact - and in the action blue (kToggleAccent #638BFC),
    // NOT the lime kAccent: lime is the earnings/premium colour and a mode
    // tag is chrome, and blue is what chrome actions already wear here (the
    // primary button, the toggle on-state, the focused field).
    //
    // In BOTH part lists, for the same two reasons as the four above:
    // statusSessionParts_ so a sign-out hides it (a session-less strip
    // describes no session and no mode), statusAdvancedParts_ so the
    // breakpoint drops it with the four below the wide gate - the marker
    // goes before the strip overflows, and the mode is still named on the
    // Settings toggle that owns it. "advanced" is a shipped store key, so
    // the word itself comes through Loc rather than an Adv() fallback.
    {
      auto rule = urnw::kit::MakeStatusSeparator();
      fields.Children().Append(rule);
      statusAdvancedPill_ = urnw::kit::MakeStatusField(
          hstring{}, /*withDot=*/false, Adv("adv_advanced_mode", L"Advanced mode"));
      urnw::kit::SetStatusFieldValue(statusAdvancedPill_, Loc("advanced"));
      statusAdvancedPill_.value.Foreground(
          urnw::colors::MakeBrush(urnw::colors::kActionText));
      fields.Children().Append(statusAdvancedPill_.root);
      statusSessionParts_.push_back(rule);
      statusSessionParts_.push_back(statusAdvancedPill_.root);
      statusAdvancedParts_.push_back(rule);
      statusAdvancedParts_.push_back(statusAdvancedPill_.root);
    }
  } else {
    statusMode_ = {};
    statusRoutes_ = {};
    statusRpcPort_ = {};
    statusRaw_ = {};
    statusAdvancedPill_ = {};
  }

  ApplyStatusStrip();
  // A rebuild is not a state push, so nothing else redraws the one field the
  // strip is named after — and under a pinned preview sample no push is ever
  // coming. Replay what was last drawn. (Same lesson as sessionFailure_, one
  // layer up: a value produced before the view existed has to be replayable.)
  if (!statusStateText_.empty()) RenderStatusState(statusStateText_, statusStateDot_);
}

void MainWindow::ApplyThemeSurfaces() {
  // the peers list's fade: the pane's page color, from clear to solid
  winrt::Microsoft::UI::Xaml::Media::LinearGradientBrush fade;
  fade.StartPoint(winrt::Windows::Foundation::Point{0, 0});
  fade.EndPoint(winrt::Windows::Foundation::Point{0, 1});
  winrt::Microsoft::UI::Xaml::Media::GradientStop clear;
  clear.Offset(0);
  clear.Color(urnw::colors::WithAlpha(urnw::colors::kBackground, 0));
  fade.GradientStops().Append(clear);
  winrt::Microsoft::UI::Xaml::Media::GradientStop solid;
  solid.Offset(1);
  solid.Color(urnw::colors::kBackground);
  fade.GradientStops().Append(solid);
  PaneAScrollFade().Background(fade);
}

void MainWindow::RenderStatusState(hstring const& text,
                                   urnw::colors::ThemeColor dot) {
  // Recorded before the null check, so a rebuild can replay it even if the very
  // first push landed before the strip existed.
  statusStateText_ = text;
  statusStateDot_ = dot;
  if (!statusState_.value) return;
  urnw::kit::SetStatusFieldValue(statusState_, text);
  // The state field is the one line on the strip that is never muted: it is the
  // fact the other three qualify.
  statusState_.value.Foreground(urnw::colors::TextBrush());
  if (statusState_.dot) statusState_.dot.Fill(urnw::colors::MakeBrush(dot));
}

void MainWindow::ApplyStatusStripConnection(hstring const& text,
                                            urnw::colors::ThemeColor dot) {
  if (statusSamplePinned_) return;
  // With no session the connect page still has a status line, and its idle
  // wording is "Ready to connect" - which on the strip would be a standing
  // claim that the client is one press away from carrying traffic when it has
  // no account at all. Measured on a signed-out preview run: the strip read
  // "Ready to connect" under a Wallet page with nothing on it. The signed-out
  // reading belongs to ApplyStatusStrip and wins here.
  if (!statusSignedIn_) return;
  RenderStatusState(text, dot);
}

void MainWindow::ApplyStatusStrip() {
  if (!statusNetwork_.value) return;  // not built yet

  // The strip belongs to the signed-in shell. On the sign-in flow it would be a
  // status line about a session that does not exist, under a screen whose whole
  // subject is creating one.
  const bool home = HomeNav().Visibility() == Visibility::Visible;
  StatusStrip().Visibility(home ? Visibility::Visible : Visibility::Collapsed);
  if (!home) return;

  // No session (a signed-out shell, which is what --preview-ui shows): say so
  // once and hide the three fields that would be captions over blanks. The
  // store has no "Not signed in" string, so this uses the instruction it does
  // have; see the D4 report.
  if (!statusSignedIn_) {
    RenderStatusState(Loc("sign_in"), urnw::colors::kTextFaint);
    for (auto const& part : statusSessionParts_) part.Visibility(Visibility::Collapsed);
    return;
  }
  for (auto const& part : statusSessionParts_) part.Visibility(Visibility::Visible);
  // ...and then the Advanced four back off again below the breakpoint. See the
  // note in ApplyBreakpoint: eight fields do not fit a 720dip window even with
  // every caption hidden, and a status line that silently runs off the edge is
  // worse than one that admits it has no room.
  for (auto const& part : statusAdvancedParts_) {
    part.Visibility(wideLayout_ ? Visibility::Visible : Visibility::Collapsed);
  }
  // ...and the traffic pair below the strip floor (kStatusStripTrafficFloorDip;
  // the constant's comment carries the measured arithmetic). Three fields fit
  // the 400dip minimum window where four were verified cut in half, and the
  // reading keeps its page-side doors: the activity pane's header throughput
  // figure (from the 640dip two-pane gate up) and the statistics pane's
  // Remote/Local session rows.
  for (auto const& part : statusTrafficParts_) {
    part.Visibility(stripTrafficLayout_ ? Visibility::Visible : Visibility::Collapsed);
  }

  urnw::kit::SetStatusFieldValue(statusNetwork_,
                                 statusGuest_ || statusNetworkName_.empty()
                                     ? Loc("guest")
                                     : H(statusNetworkName_));
  urnw::kit::SetStatusFieldValue(statusProvider_,
                                 statusLocationName_.empty()
                                     ? Loc("best_available_provider")
                                     : H(statusLocationName_));
  // "Connected" and "carrying traffic" are different claims. An rpc-only
  // session reports the first and none of the second, and LiveStats has already
  // clamped its counters to zero for exactly that reason - so this reads the
  // clamped values and says what they mean rather than printing two zeroes.
  urnw::kit::SetStatusFieldValue(
      statusTraffic_,
      statusConnected_ ? H("↓ " + urnw::FormatBitRate(statusDownBps_) + "   ↑ " +
                           urnw::FormatBitRate(statusUpBps_))
                       : Loc("site_app_no_traffic"));

  // ---- the advanced four (D5) ---------------------------------------------
  // Only built when the mode is on, so a null field is "Normal", not an error.
  if (!statusMode_.value) return;
  // NO SESSION IS ITS OWN READING, and it has to be, because "rpc-only" is what
  // this field said in that state. sessionMode_ defaults to RpcOnly on purpose
  // — it is the mode that claims less, so a stray read cannot render as
  // connected — and the strip turned that fail-safe default into a positive
  // claim: with no session at all, on a machine with no rpc_session.json and a
  // service that had never been asked for one, the strip read "Session rpc-only"
  // and "RPC none". Naming a state the app is not in is worse than naming none.
  //
  // HasSession() is the lock-free read for exactly this (see SdkHost.h): "there
  // is a DeviceRemote AND the service that holds it is still there".
  const bool haveSession = Sdk().HasSession();
  urnw::kit::SetStatusFieldValue(
      statusMode_,
      !haveSession ? Adv("adv_none", L"none")
      : statusSessionMode_ == urnw::proto::StartMode::RpcOnly
          ? Adv("adv_mode_rpc_only", L"rpc-only")
          : Adv("adv_mode_tunnel", L"tunnel"));
  // Routes on, DNS not applied, is a DEGRADED tunnel, not a working one: the
  // service reports state=up and routes_installed=true while every name lookup
  // either leaves in the clear or fails closed. A bare "on" here was the only
  // signal that state had, and it was the wrong one. The firewall state
  // qualifies it further — "on" with no leak-prevention policy in force means
  // IPv6 and other adapters' resolvers are still open.
  // ...and with no routes at all there is still one thing left to say. A kill
  // switch that armed on a drop leaves the machine BLOCKED with no tunnel: no
  // route is installed, so the first branch is right, but a bare "off" is the
  // reading of an untouched machine and this one has had its network taken away
  // on purpose. That is precisely the "no network and no obvious cause" state
  // the service's own comments keep naming as the failure to avoid, and the
  // strip is the surface that can name the cause.
  urnw::kit::SetStatusFieldValue(
      statusRoutes_,
      !statusRoutesInstalled_
          ? (statusWfpState_ == "off"
                 ? Loc("off")
                 : Adv("adv_routes_kill_switch_armed", L"off, kill switch armed"))
          : (!statusDnsApplied_
                 ? Adv("adv_routes_dns_degraded", L"on, dns not applied")
                 : (statusWfpState_ == "off"
                        ? Adv("adv_routes_no_firewall", L"on, no leak guard")
                        : Loc("on"))));
  // ...and the endpoint of a session that no longer exists is not an endpoint.
  // Same rule as the field above: a stale host:port under "Session: none" reads
  // as a live rpc listener.
  urnw::kit::SetStatusFieldValue(
      statusRpcPort_, (!haveSession || statusRpcHostPort_.empty())
                          ? Adv("adv_none", L"none")
                          : H(statusRpcHostPort_));
  // The PRE-CLAMP status. LiveStats.rawConnectionStatus is populated ONLY in an
  // rpc-only session — it exists to see through that one clamp, not as a general
  // mirror — so outside that session the clamped value IS the raw one and
  // printing it is honest. Getting this backwards would put an empty field on
  // every ordinary session and make the one case it was built for look broken.
  urnw::kit::SetStatusFieldValue(statusRaw_,
                                 statusRawConnection_.empty()
                                     ? Adv("adv_none", L"none")
                                     : H(statusRawConnection_));
}

// ---- Advanced Mode (D5) ----------------------------------------------------
//
// Not a page. A reading that EVERY surface has two of: Normal assumes the VPN
// just works and hides everything that operating it would need; Advanced reveals
// raw values, ids and the Developer destination. So this is
// the ApplyStrings() of the mode — one function, called once per change, after
// which every surface has re-read itself — and each page grows an
// ApplyAdvancedMode() the way it already has an ApplyStrings().

void MainWindow::ApplyDeveloperNavItem(bool on) {
  auto footer = HomeNav().FooterMenuItems();
  uint32_t index = 0;
  const bool present = footer.IndexOf(DeveloperNavItem(), index);
  if (on && !present) {
    footer.InsertAt(1, DeveloperNavItem());  // Support, Developer, Settings
  } else if (!on && present) {
    footer.RemoveAt(index);
  }
}

void MainWindow::ApplyAdvancedMode(bool on) {
  // Remembered for the fade below: the fade plays only on an actual FLIP. A
  // replay of the standing value (the ctor's bind-then-replay) re-reads every
  // surface exactly as a flip does, but fading surfaces that were never shown
  // in the other mode would be motion for its own sake.
  const bool wasAdvanced = advancedMode_;
  advancedMode_ = on;

  // THE DEVELOPER DESTINATION FOLDS. A Normal user whose VPN "just works" has no
  // 34-knob destination in the nav (spec 2026-08-06, "Scope settled"); Advanced
  // reveals it and the inline surfaces everywhere else.
  //
  // This is done by inserting/removing the item from FooterMenuItems, NOT by
  // toggling Visibility. NavigationView's UpdatePaneLayout() stamps an explicit
  // MaxHeight on the footer ScrollViewer from its last real measure; a
  // Visibility change inside the repeater does not invalidate that cached
  // value, so a footer that grew while collapsed clips its last item
  // (Settings) instead of scrolling to it. A collection change is the
  // mutation NavigationView actually re-measures against.
  // While the sidecar's shell has the navigation, Developer is a row of its
  // Account list, which moves on from the page itself.
  if (sidecarShell_) {
    sidecarShell_->SetDeveloper(on);
  } else {
    ApplyDeveloperNavItem(on);
  }
  // ...and if it is the destination the user is STANDING ON when the mode goes
  // off, move them. Collapsing the item alone leaves the developer surface on
  // screen with no selected item in the nav and no way back to it — the page
  // would be simultaneously hidden and showing.
  if (!on && !sidecarShell_) {
    if (auto item = HomeNav().SelectedItem().try_as<NavigationViewItem>()) {
      if (winrt::unbox_value_or<hstring>(item.Tag(), L"") == L"developer") {
        HomeNav().SelectedItem(ConnectNavItem());
      }
    }
  }

  // The strip gains or loses four fields. Rebuilt rather than toggled, because
  // the separators belong to the fields and hiding a field without its rule
  // leaves a hairline against nothing.
  //
  // On the way OFF, what is on screen fades out FIRST and the rebuild + the
  // connect page's re-read are deferred to the fade's Completed: a surface
  // already removed cannot fade (the FadeDestinationOut lesson, one function
  // down). CompleteAdvancedModeOff runs the deferred half and guards the flip
  // back ON inside the 120ms. With animations off - or nothing actually on
  // screen to fade (a narrow window drops the strip's advanced fields, and a
  // hidden Connect destination hides the inspector) - the swap stays instant,
  // the same rule the destination crossfade keeps.
  std::vector<UIElement> leaving;
  if (!on && wasAdvanced &&
      winrt::Windows::UI::ViewManagement::UISettings().AnimationsEnabled()) {
    if (ConnectView().Visibility() == Visibility::Visible &&
        ConnectPaneC().Visibility() == Visibility::Visible &&
        InspectorGroup().Visibility() == Visibility::Visible) {
      leaving.push_back(InspectorGroup());
    }
    for (auto const& part : statusAdvancedParts_) {
      if (part.Visibility() == Visibility::Visible) leaving.push_back(part);
    }
  }
  if (!leaving.empty()) {
    FadeAdvancedSurfaces(leaving, false);
  } else {
    BuildStatusStrip();
    connect_->ApplyAdvancedMode(on);
  }

  // The pages. Each re-reads its own surfaces; none of them polls this.
  // (connect_ ran just above: it owns the inspector, whose collapse is what
  // the fade-out defers.)
  developer_->ApplyAdvancedMode(on);
  // Settings owns the toggle, so it has to be told as well — otherwise a mode
  // restored from disk leaves the very control that sets it reading Off.
  settings_->ApplyAdvancedMode(on);

  // ...and on the way ON the surfaces the applies just revealed fade IN, one
  // board over the group. Collected AFTER the applies, because what appeared
  // is the applies' output (the strip's advanced fields stay collapsed below
  // the wide gate; the inspector follows pane C and the Connect destination).
  if (on && !wasAdvanced) {
    std::vector<UIElement> appearing;
    if (ConnectView().Visibility() == Visibility::Visible &&
        ConnectPaneC().Visibility() == Visibility::Visible &&
        InspectorGroup().Visibility() == Visibility::Visible) {
      appearing.push_back(InspectorGroup());
    }
    for (auto const& part : statusAdvancedParts_) {
      if (part.Visibility() == Visibility::Visible) appearing.push_back(part);
    }
    FadeAdvancedSurfaces(appearing, true);
  }

  // R4 HOOK — Account / Wallet.
  // Those two pages are owned by the concurrent R4 branch, so their
  // ApplyAdvancedMode() is theirs to add and this is where the calls go:
  //
  //     account_->ApplyAdvancedMode(on);
  //     wallet_->ApplyAdvancedMode(on);
  //
  // Their Advanced readings are already scoped in the markup — MainWindow.xaml
  // carries "Advanced Mode will add id / raw columns here" on the payouts table
  // and the leaderboard rank card, and on the transfer table's id columns.
  // Adding the two calls is the whole integration; nothing else here changes.
}

// The Advanced-Mode flip's entrance and exit, pointed at a GROUP of surfaces.
// The inspector group and the strip's advanced fields appear and disappear
// together when the mode flips, and a hard cut on a toggle the user just
// flipped read as a glitch next to the destination crossfade. The shape is the
// crossfade's (FadeDestinationIn / FadeDestinationOut, above): opacity only,
// which is independently animatable and so costs the compositor rather than
// the UI thread (the standing rule, ConnectCanvas.h); 180ms 0 -> 1 in, 120ms
// 1 -> 0 out, both behind a CubicEase EaseOut; gated on
// UISettings::AnimationsEnabled(); ONE bounded pass - nothing repeats, nothing
// idles. ONE storyboard for the whole group rather than one per surface, so
// every surface starts and settles on the same frame.
//
// A fade-out's surfaces are still parented and visible when this runs - that
// is the whole reason ApplyAdvancedMode defers its strip rebuild and the
// connect page's re-read to the board's Completed (CompleteAdvancedModeOff);
// removing them at the moment of the flip was the blink-to-black
// FadeDestinationOut documents.
void MainWindow::FadeAdvancedSurfaces(
    std::vector<winrt::Microsoft::UI::Xaml::UIElement> const& surfaces, bool fadeIn) {
  if (surfaces.empty()) return;
  if (!winrt::Windows::UI::ViewManagement::UISettings().AnimationsEnabled()) return;
  namespace anim = winrt::Microsoft::UI::Xaml::Media::Animation;
  anim::CubicEase ease;
  ease.EasingMode(anim::EasingMode::EaseOut);
  anim::Storyboard board;
  for (auto const& surface : surfaces) {
    // begun synchronously below, so the first presented frame shows the
    // from-pose (the AnimateDrawerIn shape)
    if (fadeIn) surface.Opacity(0);
    anim::DoubleAnimation fade;
    fade.From(fadeIn ? 0.0 : 1.0);
    fade.To(fadeIn ? 1.0 : 0.0);
    fade.Duration(Duration{std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(
                               std::chrono::milliseconds(fadeIn ? 180 : 120)),
                           DurationType::TimeSpan});
    fade.EasingFunction(ease);
    anim::Storyboard::SetTarget(fade, surface);
    anim::Storyboard::SetTargetProperty(fade, L"Opacity");
    board.Children().Append(fade);
  }
  if (!fadeIn) {
    // Weak refs only, the FadeDestinationOut lifetime rule: a started board is
    // held by the framework until it completes, so Completed still runs - and
    // the handler must NOT capture the board itself (board -> handler -> board
    // would keep both alive forever).
    std::vector<winrt::weak_ref<winrt::Microsoft::UI::Xaml::UIElement>> weakSurfaces;
    weakSurfaces.reserve(surfaces.size());
    for (auto const& surface : surfaces) weakSurfaces.push_back(winrt::make_weak(surface));
    board.Completed([weakSelf = get_weak(), weakSurfaces = std::move(weakSurfaces)](
                        winrt::Windows::Foundation::IInspectable const&,
                        winrt::Windows::Foundation::IInspectable const&) {
      if (auto const self = weakSelf.get()) self->CompleteAdvancedModeOff();
      // Clean slate, the FadeDestinationOut rule: a HoldEnd fill would
      // otherwise leave the exit's 0 as the presented opacity of a surface
      // that shows again - the inspector is the SAME element the next time
      // the mode comes on.
      for (auto const& weak : weakSurfaces) {
        if (auto const surface = weak.get()) surface.Opacity(1.0);
      }
    });
  }
  board.Begin();
}

void MainWindow::CompleteAdvancedModeOff() {
  // The mode flipped back ON inside the 120ms exit: that flip already rebuilt
  // the strip and re-read the connect page, so writing the OFF reading over it
  // now would be the stale write this guard exists for. (ConnectPage's own
  // ApplyAdvancedMode early-outs on an unchanged mode, so in that case the
  // page never rendered Normal at all.)
  if (advancedMode_) return;
  BuildStatusStrip();
  connect_->ApplyAdvancedMode(false);
}

void MainWindow::SetAdvancedMode(bool on) {
  // Persist only. SdkHost publishes back through the handler bound in the
  // constructor, which is what calls ApplyAdvancedMode — so there is exactly one
  // apply path, and it is the same one a value restored from disk takes.
  Sdk().SetAdvancedMode(on);
}

// Two gates, as WalletPage's sample rows have: --preview-ui says there is no
// session, and URNETWORK_PREVIEW_SAMPLE says the operator asked for synthetic
// content. Without this the strip could only ever be screenshotted in its
// signed-out state, which is the one state that does not exercise its layout.
// The second of the two gates every synthetic-content path in this window
// shares: --preview-ui says there is no session, and URNETWORK_PREVIEW_SAMPLE
// says the operator explicitly asked for made-up content. Both are required,
// and this is the one place the second one is read.
bool MainWindow::PreviewSampleRequested() const {
  if (!previewUi_) return false;
  size_t len = 0;
  char value[16]{};
  if (getenv_s(&len, value, sizeof(value), "URNETWORK_PREVIEW_SAMPLE") != 0 || len == 0) {
    return false;
  }
  return std::string_view(value) == "1";
}

void MainWindow::ShowBlockedLocationsFromNetwork() { settings_->ShowBlockedLocationsSheet(); }

void MainWindow::PreviewSampleStatusStrip() {
  if (!PreviewSampleRequested()) return;
  urnw::LogWarn(
      "preview-sample: rendering a SYNTHETIC status strip - no session, no api, "
      "none of these values came from the network");
  statusSignedIn_ = true;
  statusNetworkName_ = "sample-network";
  statusGuest_ = false;
  statusConnected_ = true;
  statusLocationName_ = "Frankfurt, Germany";
  statusDownBps_ = 24'600'000;
  statusUpBps_ = 3'100'000;
  ApplyStatusStrip();
  RenderStatusState(Loc("connected"), urnw::colors::kUrGreen);
  // Pinned LAST: the two calls above are the ones that must land, and every
  // real push after this point is a push from a session that does not exist.
  statusSamplePinned_ = true;
}

// ---- login / home roots ----------------------------------------------------

void MainWindow::ShowLoginRoot() {
  HomeNav().Visibility(Visibility::Collapsed);
  LoginRoot().Visibility(Visibility::Visible);
  ApplyStatusStrip();
}

void MainWindow::ShowHomeRoot() {
  LoginRoot().Visibility(Visibility::Collapsed);
  HomeNav().Visibility(Visibility::Visible);
  ApplyStatusStrip();
}

// --preview-ui. This does not authenticate: no token is read or written and no
// session is created. It forces the root swap, picks a destination, and lets the
// panels render against the empty local snapshots — which is the state a real
// signed-in user's FIRST frame is in, before any response lands.
//
// It is NOT a promise of "no network". Selecting a destination runs the same
// navigation relay a real user does, and that relay is what would issue the
// per-destination API loads; those are skipped explicitly in
// OnNavSelectionChanged, because there is no token and the only thing they
// could produce is a 401. The drawer's own EnsureLocations still runs, exactly
// as it does on a normal signed-out launch.
void MainWindow::EnterPreviewUi(std::string const& destination) {
  previewUi_ = true;
  urnw::LogInfo("preview-ui: showing the signed-in shell at '{}' with no session",
                destination);
  ShowHomeRoot();
  // The strip's signed-out reading is the one a preview run would otherwise be
  // stuck in, and it is the one that does not exercise its layout. This is
  // gated a second time, on URNETWORK_PREVIEW_SAMPLE.
  PreviewSampleStatusStrip();

  // "seedphrase" is a modal, not a destination: show the connect drawer behind
  // it and raise the sheet. It is the only surface in the app that cannot be
  // reached any other way — it appears once, right after an account is
  // created, and creating one on a dev box is exactly what must not happen.
  if (destination == "seedphrase") {
    login_->ShowPreviewSeedphraseSheet();
    return;
  }

  // the sidecar's shell over written values (Sidecar/Shell/Previews.cpp)
  constexpr std::string_view kSidecarPreview = "sidecar.";
  if (destination.starts_with(kSidecarPreview)) {
    std::string name = destination.substr(kSidecarPreview.size());
    // how to show it, after its name: ".wide" or ".low", then ".light", then ".rtl". None
    // is stored.
    const auto took = [&name](std::string_view option) {
      if (!name.ends_with(option)) return false;
      name.resize(name.size() - option.size());
      return true;
    };
    if (took(".rtl")) urnw::sidecar::kit::PreviewFromRight();
    if (took(".light")) urnw::theme::OnStoredChoice(urnw::appearance::Choice::Light);
    const auto resize = [this](int width, int height) {
      const auto window = AppWindow();
      const double scale = ::GetDpiForWindow(winrt::Microsoft::UI::GetWindowFromWindowId(window.Id())) / 96.0;
      window.MoveAndResize({0, 0, static_cast<int32_t>(width * scale), static_cast<int32_t>(height * scale)});
    };
    // room for a list beside its page
    if (took(".wide")) resize(1200, 740);
    // the smallest the window can be
    if (took(".low")) resize(urnw::shell::kMinWidthDips, urnw::shell::kMinHeightDips);
    // the compute balance's bar in its other places, and its page over the introduction
    const bool introduces = took(".introduction");
    const bool informs = took(".sheet");
    OpenSidecarShell();
    sidecarShell_->ShowPreview(name);
    settings_->ShowSidecarRows(sidecarShell_->SettingsGroups());
    if (introduces) {
      EnsureOnboarding();
      onboarding_->ShowBandwidthPreview();
      const urnw::sidecar::Areas areas = urnw::sidecar::MakeAreas();
      const auto* preview = areas.FindPreview(name);
      if (preview && preview->detail) OpenComputePage(preview->detail, {});
    }
    // a dialog needs the window's content to be laid out
    if (informs) {
      DispatcherQueue().TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
                                   [weak = get_weak()] {
                                     if (auto self = weak.get()) self->ShowDataInfoSheet();
                                   });
    }
    return;
  }

  // D5: the Developer destination lives behind Advanced Mode now, and a
  // collapsed nav item cannot be selected — so `--preview-ui=developer` against
  // a Normal profile would silently land on Home. Asking for that destination IS
  // asking for the advanced surface. Applied in memory only; nothing is
  // persisted, so a preview run does not change the operator's saved preference.
  if (destination == "developer" && !advancedMode_) {
    urnw::LogInfo(
        "preview-ui: '{}' lives behind Advanced Mode; turning it on for this "
        "process only (not persisted)",
        destination);
    ApplyAdvancedMode(true);
  }

  const hstring tag = H(destination);
  for (auto const& item : {ConnectNavItem(), NetworkNavItem(), WalletNavItem(),
                           AccountNavItem(), SupportNavItem(), SettingsNavItem(),
                           DeveloperNavItem()}) {
    if (winrt::unbox_value_or<hstring>(item.Tag(), L"") == tag) {
      HomeNav().SelectedItem(item);  // the SelectionChanged relay shows the panel
      break;
    }
  }

  connect_->ResyncDrawer();
  // R3: and then, if the operator asked for it, fill Home's panes with synthetic
  // rows. AFTER ResyncDrawer, which would otherwise overwrite them with the
  // empty snapshots a session-less process has. Gated the same second time on
  // URNETWORK_PREVIEW_SAMPLE (ConnectPage::PreviewSampleActive): a pane layout
  // whose whole claim is density cannot be reviewed empty.
  connect_->ApplyPreviewSample();
  // ...and Network's, for the same reason and behind the same two gates: a
  // location list with nothing in it cannot show whether a location list fills.
  if (PreviewSampleRequested()) network_->ApplyPreviewSample();
  if (ConnectView().Visibility() == Visibility::Visible) connect_->AnimateDrawerIn();

  // Both snackbar call sites are signed-in-only and had never rendered. Raise
  // the one belonging to the destination being previewed, and deliberately pick
  // opposite severities across the two so both behaviours are visible: the
  // wallet error must PERSIST, the support acknowledgement must time out.
  if (destination == "wallet") wallet_->ShowPreviewSnackbar();
  if (destination == "support") settings_->ShowPreviewSnackbar();
  // The per-destination preview states are NOT raised here any more. They
  // belong to whichever destination is selected, at the moment it is selected,
  // and this function runs exactly once — so gating them on the LAUNCH tag left
  // every other destination stranded: `--preview-ui=leaderboard`, then click
  // Wallet, and Payout Wallets / Account points / Network reliability / Payouts
  // all sat on "Loading..." for good, which is precisely the hang this switch
  // exists to rule out (screenshotted). OnNavSelectionChanged settles them on
  // every navigation instead, and the SelectedItem assignment above has already
  // been through it.
}

// ---- navigation ----------------------------------------------------------

void MainWindow::FadeDestinationIn(winrt::Microsoft::UI::Xaml::FrameworkElement const& view) {
  if (!view) return;
  if (!winrt::Windows::UI::ViewManagement::UISettings().AnimationsEnabled()) return;
  // The exact AnimateDrawerIn shape (ConnectPage.cpp): 180ms opacity 0 -> 1
  // behind a CubicEase EaseOut, begun synchronously so the first presented
  // frame shows the from-pose. Opacity is independently animatable, so this
  // costs the compositor, not the UI thread - the standing rule for every
  // repeating or high-frequency animation in this app (ConnectCanvas.h).
  namespace anim = winrt::Microsoft::UI::Xaml::Media::Animation;
  view.Opacity(0);
  anim::CubicEase ease;
  ease.EasingMode(anim::EasingMode::EaseOut);
  anim::Storyboard storyboard;
  anim::DoubleAnimation fade;
  fade.From(0.0);
  fade.To(1.0);
  fade.Duration(Duration{std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(
                             std::chrono::milliseconds(180)),
                         DurationType::TimeSpan});
  fade.EasingFunction(ease);
  anim::Storyboard::SetTarget(fade, view);
  anim::Storyboard::SetTargetProperty(fade, L"Opacity");
  storyboard.Children().Append(fade);
  storyboard.Begin();
}

void MainWindow::FadeDestinationOut(winrt::Microsoft::UI::Xaml::FrameworkElement const& view,
                                    winrt::hstring const& viewTag) {
  if (!view) return;
  if (!winrt::Windows::UI::ViewManagement::UISettings().AnimationsEnabled()) return;
  // The exit half of the destination crossfade: 120ms opacity 1 -> 0, faster
  // than the 180ms entrance (FadeDestinationIn) so the swap reads as one
  // motion. The view stays Visible until the board's Completed handler
  // collapses it - collapsing it at the moment of the swap was the
  // blink-to-black this replaces. Opacity is independently animatable, so
  // this costs the compositor, not the UI thread (the standing rule,
  // ConnectCanvas.h). Same lifetime discipline as AnimateDrawerIn and
  // FadeDestinationIn: a local board begun synchronously - a started board is
  // held by the framework until it completes, so Completed still runs. The
  // handler captures only weak refs (and must NOT capture the board itself:
  // board -> handler -> board would keep both alive forever).
  namespace anim = winrt::Microsoft::UI::Xaml::Media::Animation;
  anim::CubicEase ease;
  ease.EasingMode(anim::EasingMode::EaseOut);
  anim::Storyboard storyboard;
  anim::DoubleAnimation fade;
  fade.From(1.0);
  fade.To(0.0);
  fade.Duration(Duration{std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(
                             std::chrono::milliseconds(120)),
                         DurationType::TimeSpan});
  fade.EasingFunction(ease);
  anim::Storyboard::SetTarget(fade, view);
  anim::Storyboard::SetTargetProperty(fade, L"Opacity");
  storyboard.Children().Append(fade);
  // A leaving view must not take input while it is still on screen.
  view.IsHitTestVisible(false);
  const auto weakView = winrt::make_weak(view);
  const auto weakSelf = get_weak();
  storyboard.Completed([weakView, weakSelf, viewTag](
                           winrt::Windows::Foundation::IInspectable const&,
                           winrt::Windows::Foundation::IInspectable const&) {
    const auto v = weakView.get();
    if (!v) return;
    v.IsHitTestVisible(true);
    // The user navigated BACK to this view inside the 120ms exit window: it
    // is the current destination again, so it stays shown (its entrance is
    // either AnimateDrawerIn, FadeDestinationIn, or no board at all - the
    // Opacity(1) below covers the no-board case; a running entrance board
    // wins over the local value either way).
    if (const auto self = weakSelf.get(); self && self->currentTag_ == viewTag) {
      v.Opacity(1.0);
      return;
    }
    v.Visibility(Visibility::Collapsed);
    // Clean slate for the next time this view shows: a HoldEnd fill would
    // otherwise leave the last animated value (0) as its presented opacity.
    v.Opacity(1.0);
  });
  storyboard.Begin();
}

void MainWindow::OnNavSelectionChanged(NavigationView const&,
                                       NavigationViewSelectionChangedEventArgs const& args) {
  // the sidecar's shell has the navigation while its gate is open
  if (sidecarShown_) return;
  auto item = args.SelectedItem().try_as<NavigationViewItem>();
  if (!item) return;
  const auto tag = winrt::unbox_value_or<hstring>(item.Tag(), L"connect");
  // LeftMinimal collapses the destination list behind the pane toggle, so the
  // header is the only thing telling the user where they are. The item's own
  // Content is already the localized name (ApplyStrings), so this needs no new
  // string and cannot drift from the menu.
  //
  // EXCEPT on Home. A 60px page title in the display face above the content is
  // itself a phone-app signal, and it is the one thing that would stop the R3
  // panes reaching the ceiling. The panes carry their own 40px header strips and
  // those name the columns; the destination is named by the selected item in the
  // nav pane beside them, which is on screen at every width the header is. So
  // Home clears the header and the pane shell starts at the top of the content
  // area. (AlwaysShowHeader is not the lever: it hides the header only in the
  // minimal pane mode. A null Header collapses the presenter at every width.)
  //
  // R4 extends that from Home to every destination REBUILT in the pane shell,
  // which is now all of them (Developer was the last card-model page). A 60px
  // display-face title above a pane layout is the one thing that stops the
  // panes reaching the ceiling, and it looked exactly as wrong on Network as
  // it had on Home - measured side by side against the approved Connect
  // capture.
  // (The leaderboard tag is gone with its destination: the leaderboard is a
  // tab inside Earnings' ledger pane now, not its own nav item - MainWindow.xaml
  // carries no NavigationViewItem with that tag, so the wallet arm below is the
  // only earnings reading this list needs.)
  const bool paneShell = tag == L"connect" || tag == L"network" || tag == L"wallet" ||
                         tag == L"account" || tag == L"settings" ||
                         tag == L"support" || tag == L"developer";
  HomeNav().Header(paneShell ? IInspectable{nullptr} : item.Content());
  ShowDestination(tag);
}

// Shows one destination in HomeContentRoot in place of the one before: a rail
// navigation's, or the sidecar shell's (Sidecar/Shell/SidecarShell.h), which has
// screens of its own in their place and then shows none, an empty tag.
void MainWindow::ShowDestination(hstring const& tag) {
  const bool wasConnectVisible = ConnectView().Visibility() == Visibility::Visible;
  const hstring previousTag = currentTag_;
  currentTag_ = tag;
  // leaving Settings ends the visit the product-updates prompt opened
  if (previousTag == L"settings" && tag != L"settings") settings_->EndProductUpdatesPromptVisit();
  // a rail navigation always lands on the destination itself, never on the
  // Refer and earn page that may have been open in Account's place
  referralsOpen_ = false;
  ReferralsView().Visibility(Visibility::Collapsed);
  // ...nor on the Sessions page, whose session controller closes with it
  if (sessionsOpen_) {
    sessionsOpen_ = false;
    sessions_->Close();
  }
  SessionsView().Visibility(Visibility::Collapsed);
  // ...nor on the API keys page, whose answers still out are dropped with it
  if (apiKeysOpen_) {
    apiKeysOpen_ = false;
    apiKeys_->Close();
  }
  ApiKeysView().Visibility(Visibility::Collapsed);
  // ...and never on the Licenses page that may have been open in Settings'
  if (LicensesView().Visibility() == Visibility::Visible) licenses_->OnClosed();
  LicensesView().Visibility(Visibility::Collapsed);
  // The outgoing view, for the crossfade: it must stay Visible (overlapping
  // the incoming view inside HomeContentRoot) until its 120ms exit board's
  // Completed handler collapses it. Without that deferral the swap reads as a
  // blink to the background - the outgoing vanishes on this frame while the
  // incoming is still at opacity 0. AnimationsEnabled() off keeps the old
  // instant swap (FadeDestinationOut is itself a no-op then, but skipping the
  // deferral is what keeps the swap instant rather than 120ms late).
  FrameworkElement outgoing{nullptr};
  if (previousTag == L"connect") outgoing = ConnectView();
  else if (previousTag == L"network") outgoing = NetworkView();
  else if (previousTag == L"account") outgoing = AccountView();
  else if (previousTag == L"wallet") outgoing = WalletView();
  else if (previousTag == L"support") outgoing = SupportView();
  else if (previousTag == L"settings") outgoing = SettingsView();
  else if (previousTag == L"developer") outgoing = DeveloperView();
  const bool crossfade =
      outgoing && previousTag != tag && outgoing.Visibility() == Visibility::Visible &&
      winrt::Windows::UI::ViewManagement::UISettings().AnimationsEnabled();
  ConnectView().Visibility(tag == L"connect" ? Visibility::Visible : Visibility::Collapsed);
  NetworkView().Visibility(tag == L"network" ? Visibility::Visible : Visibility::Collapsed);
  const bool asksSignIn = tag == L"account" && !previewUi_ && Sdk().AccountSignInNeeded();
  AccountSignInView().Visibility(asksSignIn ? Visibility::Visible : Visibility::Collapsed);
  AccountView().Visibility(tag == L"account" && !asksSignIn ? Visibility::Visible
                                                            : Visibility::Collapsed);
  WalletView().Visibility(tag == L"wallet" ? Visibility::Visible : Visibility::Collapsed);
  SupportView().Visibility(tag == L"support" ? Visibility::Visible : Visibility::Collapsed);
  SettingsView().Visibility(tag == L"settings" ? Visibility::Visible : Visibility::Collapsed);
  DeveloperView().Visibility(tag == L"developer" ? Visibility::Visible
                                                 : Visibility::Collapsed);
  if (crossfade) {
    outgoing.Visibility(Visibility::Visible);
    FadeDestinationOut(outgoing, previousTag);
  }
  // The developer screen's 5s poll is four synchronous rpcs into the service:
  // it runs only while this destination is selected AND the window is
  // presenting (SetPresentationActive supplies the other half).
  developer_->SetSelected(tag == L"developer");
  // R4: opening Network opens the SDK's locations/peer view controllers and
  // re-renders from whatever snapshot exists now. Same shape as the developer
  // poll above - a destination that is not on screen does not hold a feed open.
  network_->SetSelected(tag == L"network");
  // ...and Earnings' provider status (P008): the controller opens the first
  // time the destination shows, and polls only while it shows.
  wallet_->SetSelected(tag == L"wallet");
  // The Earnings statistics (EXTENDER.md O8) re-seed from SdkHost's caches as the
  // destination shows. A cache read with no request, so it runs in preview too.
  if (tag == L"wallet") wallet_->ResyncProviderStats();

  if (tag == L"connect" && !wasConnectVisible) {
    connect_->AnimateDrawerIn();
  } else if (previousTag != tag) {
    // The destination swap entrance: every non-Connect destination gets the
    // same 180ms opacity fade the Connect drawer's AnimateDrawerIn uses
    // (Connect itself gets its when it first shows, above - two boards on one
    // property would collide, so this is the else-branch). A destination that
    // re-selects itself (SameItem) plays nothing.
    FrameworkElement incoming{nullptr};
    if (tag == L"connect") incoming = ConnectView();
    else if (tag == L"network") incoming = NetworkView();
    else if (tag == L"account") incoming = asksSignIn ? AccountSignInView() : AccountView();
    else if (tag == L"wallet") incoming = WalletView();
    else if (tag == L"support") incoming = SupportView();
    else if (tag == L"settings") incoming = SettingsView();
    else if (tag == L"developer") incoming = DeveloperView();
    FadeDestinationIn(incoming);
  }

  // --preview-ui has no session. apiReady() is NOT the guard for that: it is
  // api_.has_value(), set at SDK INIT, not at login — so without this the
  // preview fired LoadAccount, Balance().Refresh(), LoadWallet() and
  // LoadLeaderboard() with no token, and the API answered 401 four times. A
  // development switch that ships in Release must not talk to production.
  if (previewUi_) {
    urnw::LogInfo("preview-ui: '{}' selected - skipping its API loads (no session)",
                  urnw::Narrow(std::wstring{tag}));
    // Skipping the loads is only half of it: a panel whose fetch never runs sits
    // on "Loading..." for good, which is indistinguishable from a hang. Settle
    // the destination the user just navigated TO, every time - not only the one
    // named on the command line, which is what EnterPreviewUi used to do and
    // which left Wallet stranded for anyone who arrived from another tag.
    // One destination now, so both preview states settle together: the ledger
    // pane's two tables are both on screen-in-waiting behind its switch.
    if (tag == L"wallet") {
      wallet_->ShowPreviewWalletState();
      wallet_->ShowPreviewLeaderboardState();
    }
    // Carried over from EnterPreviewUi at merge. P4 moved the per-destination
    // preview states here and P2 added the developer surface in parallel, so
    // taking either side wholesale would have dropped the other's: P4's branch
    // predates DeveloperPage entirely. The notice needs a session to fire and
    // every card below the intro is gated on a live settings read, so without
    // these two a preview run reaches the destination and finds it blank.
    if (tag == L"developer") {
      developer_->ShowPreviewModeNotice();
      developer_->ShowPreviewSnapshot();
    }
    return;
  }
  LoadCurrentDestination();
}

// Opens a destination as a press on its item does.
void MainWindow::SelectDestination(hstring const& tag) {
  CloseComputePage(false);
  if (sidecarShell_) {
    sidecarShell_->OpenDestination(urnw::Narrow(tag));
    return;
  }
  for (auto const& item : {ConnectNavItem(), NetworkNavItem(), WalletNavItem(), AccountNavItem(),
                           SupportNavItem(), SettingsNavItem(), DeveloperNavItem()}) {
    if (winrt::unbox_value_or<hstring>(item.Tag(), L"") == tag) {
      HomeNav().SelectedItem(item);  // the SelectionChanged relay shows it
      return;
    }
  }
}

void MainWindow::OpenSurvey() { SelectDestination(L"support"); }

void MainWindow::CheckForUpdate() {
  urnw::pages::Updates().CheckNow();
  SelectDestination(L"settings");
  settings_->ShowUpdateRow();
}

void MainWindow::OpenSidecarSetting(std::string const& screen) {
  if (!sidecarShell_) return;
  sidecarShell_->Follow(urnw::sidecar::Section::Account, {{"settings", ""}, {screen, ""}});
}
void MainWindow::OpenSidecarProgram(std::string const& programId) {
  if (!sidecarShell_) return;
  sidecarShell_->Follow(urnw::sidecar::Section::Bot, {{"T13", ""}, {"T14", programId}});
}
void MainWindow::OpenSidecarProvider(std::string const& provider) {
  if (!sidecarShell_) return;
  sidecarShell_->Follow(urnw::sidecar::Section::Bot, {{"T7", ""}, {"T60", provider}});
}

void MainWindow::OpenSidecarLeftOpen() {
  if (sidecarShell_) sidecarShell_->Follow(urnw::sidecar::Section::Bot, {{"T35", ""}});
}

void MainWindow::OpenSidecarTeam(std::string const& networkId, bool current) {
  using namespace urnw::sidecar;
  if (!sidecarShell_) return;
  sidecarShell_->Follow(Section::Account, {{account::kTeam, ""}, current ? Route{account::kTeamPeople, ""}
                                                                         : Route{account::kTeamNetworks, networkId}});
}

void MainWindow::OpenSidecarTakeout() {
  using namespace urnw::sidecar;
  if (sidecarShell_) sidecarShell_->Follow(Section::Account, {{"ST3", ""}, {storage::kTakeout, ""}});
}

// ---- the sidecar's shell (Sidecar/Shell/SidecarShell.h) ----------------------
// Made as the sidecar's gate opens and ended as it closes. The gate is closed as
// the app ships, and then nothing here runs but the first test.

void MainWindow::OnSidecarChanged() {
  if (previewUi_) return;  // no session, so no gate; a preview opens its own
  ApplyAccountSignInNotice();
  ApplyErasing();
  if (!identityShown_) ApplySignedOutNotice();
  if (!urnw::App().sidecarHost().isOpen()) {
    if (!sidecarShell_) return;
    // it has the shell's plans
    CloseComputePage(false);
    const hstring tag = H(sidecarShell_->End());
    sidecarShell_.reset();
    sidecarShown_ = false;
    settings_->ShowSurveyRow(false);
    settings_->ShowStartupSidecarLine(false);
    settings_->ShowSidecarRows({});
    account_->ShowDomainsNav(false);
    ApplyDeveloperNavItem(advancedMode_);
    SelectDestination(tag);
    ApplyBreakpoint();
    return;
  }
  if (sidecarShell_) {
    sidecarShell_->OnHost();
  } else {
    OpenSidecarShell();
  }
  if (computePage_) computePage_->OnHost();
  settings_->ShowStartupSidecarLine(urnw::App().sidecarHost().endsWithApp());
  settings_->ShowSidecarRows(sidecarShell_->SettingsGroups());
  if (urnw::App().sidecarHost().AsksToBeLetIn()) {
    sidecarShell_->Follow(urnw::sidecar::Section::Account,
                          {{urnw::sidecar::account::kTeam, ""}, {urnw::sidecar::account::kTeamAsk, ""}});
  }
}

void MainWindow::OpenSidecarShell() {
  sidecarShown_ = true;
  // Support's section is the conversation, so the survey is Settings'
  settings_->ShowSurveyRow(true);
  auto weak = get_weak();
  sidecarShell_ = urnw::sidecar::SidecarShell::Open(
      urnw::App().sidecarHost(),
      {.nav = HomeNav(), .content = HomeContentShell(), .notice = AccountSignInNotice(),
       .destinations = HomeContentRoot()},
      {.accountSignInNeeded = [] { return Sdk().AccountSignInNeeded(); },
       .signInToAccount =
           [weak] {
             if (auto self = weak.get()) self->OpenAccountSignIn({});
           },
       .showDestination =
           [weak](urnw::sidecar::Route const& route) {
             auto self = weak.get();
             if (!self) return;
             self->ShowDestination(H(route.screen));
             if (route.argument == "leaderboard") self->wallet_->ShowLeaderboardTab();
           },
       .sheetOpen =
           [weak] {
             auto self = weak.get();
             return !self || self->sheetOpen_;
           },
       .setSheetOpen =
           [weak](bool opened) {
             if (auto self = weak.get()) self->sheetOpen_ = opened;
           },
       .uncover =
           [weak] {
             auto self = weak.get();
             if (!self) return;
             self->CloseComputePage(false);
             self->HideOnboarding();
           },
       .leaveOutOfCapture =
           [weak](bool leave) {
             if (auto self = weak.get()) self->LeaveOutOfCapture(leave);
           },
       .accountDomains =
           [weak](bool shown) {
             if (auto self = weak.get()) self->account_->ShowDomainsNav(shown);
           },
       .editName =
           [weak] {
             if (auto self = weak.get()) self->account_->EditNetworkName();
           },
       .nameChanged =
           [weak](std::string const& name) {
             if (auto self = weak.get()) self->account_->ShowNetworkName(name);
             // the sign-in says the old one until it is renewed
             Sdk().RefreshJwt();
           },
       .browsers = previewUi_ ? nullptr : urnw::App().browserWatch(),
       .plans =
           {.readAccount =
                [weak] {
                  // it was told already where the read changed it
                  Balance().FetchThen([weak] {
                    if (auto self = weak.get()) self->TellSidecarBalance();
                  });
                  Balance().RefreshSubscriptionState();
                },
            .addSignIn =
                [weak](std::function<void(bool)> ended) {
                  auto self = weak.get();
                  // the step says nothing where it can't open
                  if (!self || self->sheetOpen_) {
                    ended(false);
                    return;
                  }
                  self->login_->OpenGuestConversion(std::move(ended));
                },
            .signInToAccount =
                [weak](const char* whyKey, std::function<void(std::optional<bool>)> ended) {
                  auto self = weak.get();
                  if (!self || !self->OpenAccountSignIn(whyKey, ended)) ended(std::nullopt);
                }},
       .settingsGroups =
           [weak] {
             auto self = weak.get();
             if (self && self->sidecarShell_) self->settings_->ShowSidecarRows(self->sidecarShell_->SettingsGroups());
           }},
      urnw::sidecar::MakeAreas(), advancedMode_, sidecarSight_, urnw::Narrow(currentTag_));
  TellSidecarBalance();
}

// The Team's plan is not sold to a guest.
void MainWindow::TellSidecarBalance() {
  if (!sidecarShell_ || !balance_.loaded) return;
  sidecarShell_->SetPlanGuest(balance_.guest ? urnet::SidecarComputeGuestYes : urnet::SidecarComputeGuestNo);
}

// ---- the compute balance's page, from its bars ---------------------------------

void MainWindow::OpenComputeBalance(std::function<void()> returned) {
  // the shell is there exactly while the gate is open, and nothing leads here without it
  if (!sidecarShell_) return;
  if (onboarding_ && onboarding_->Visible()) {
    OpenComputePage(urnw::sidecar::compute::MakeBalance, std::move(returned));
  } else {
    sidecarShell_->OpenOver({"T7", ""}, std::move(returned));
  }
}

void MainWindow::OpenComputePage(urnw::sidecar::Areas::Factory const& make, std::function<void()> returned) {
  CloseComputePage(false);
  auto weak = get_weak();
  computeReturned_ = std::move(returned);
  computePage_ = urnw::sidecar::LonePage::Open(
      urnw::App().sidecarHost(), ComputePageOverlay(), make, sidecarShell_->plans(),
      {.back =
           [weak] {
             if (auto self = weak.get()) self->CloseComputePage(true);
           },
       .follow =
           [weak](urnw::sidecar::Section section, std::vector<urnw::sidecar::Route> routes) {
             auto self = weak.get();
             if (!self || !self->sidecarShell_) return;
             self->CloseComputePage(false);
             self->HideOnboarding();
             self->sidecarShell_->Follow(section, std::move(routes));
           },
       .sheetOpen =
           [weak] {
             auto self = weak.get();
             return !self || self->sheetOpen_;
           },
       .setSheetOpen =
           [weak](bool opened) {
             if (auto self = weak.get()) self->sheetOpen_ = opened;
           }},
      sidecarSight_);
}

void MainWindow::CloseComputePage(bool returns) {
  const auto page = std::exchange(computePage_, nullptr);
  const auto returned = std::exchange(computeReturned_, nullptr);
  if (!page) return;
  page->Leave();
  // the press that closed it may be a button of its own, still in its handler
  DispatcherQueue().TryEnqueue([page] {});
  if (returns && returned) returned();
}

// ---- an Owner repairs their Team's sign-in ----------------------------------------
// By itself, whether or not somebody is signed in, and with no way into the Team.

void MainWindow::OpenTeamRepair(std::function<void()> returned) {
  if (previewUi_ || teamRepairPage_) {
    if (returned) returned();
    return;
  }
  auto weak = get_weak();
  teamRepairReturned_ = std::move(returned);
  teamRepairPage_ = urnw::sidecar::LonePage::Open(
      urnw::App().sidecarHost(), TeamRepairOverlay(),
      [](urnw::sidecar::ScreenContext const& context) {
        return urnw::sidecar::account::MakeTeamRepair(context, [] { return urnw::App().sdk().OpenTeamRepair(); });
      },
      nullptr,
      {.back =
           [weak] {
             if (auto self = weak.get()) self->CloseTeamRepair();
           },
       .follow = [](urnw::sidecar::Section, std::vector<urnw::sidecar::Route>) {},
       .sheetOpen =
           [weak] {
             auto self = weak.get();
             return !self || self->sheetOpen_;
           },
       .setSheetOpen =
           [weak](bool opened) {
             if (auto self = weak.get()) self->sheetOpen_ = opened;
           }},
      sidecarSight_, {{"team_repair", ""}, L"team.repair.page"});
}

void MainWindow::CloseTeamRepair() {
  const auto page = std::exchange(teamRepairPage_, nullptr);
  const auto returned = std::exchange(teamRepairReturned_, nullptr);
  if (!page) return;
  page->Leave();
  // the press that closed it may be a button of its own, still in its handler
  DispatcherQueue().TryEnqueue([page] {});
  if (returned) returned();
}

// The per-destination API loads, keyed off whatever destination is selected NOW.
//
// This is called from the navigation relay AND from the auth relay, and the
// second caller is the load-bearing one. Selecting a destination was the only
// thing that ever ran these, and the selection SURVIVES a sign-out: the sign-out
// button is itself on the Settings page, so signing out of A and into B returned
// to a still-selected Settings rendering A's data, against B's session. For the
// delete-account gate that was not a stale label but a way to destroy the wrong
// network, since Api::networkDelete acts on the current JWT and takes no
// arguments.
void MainWindow::LoadCurrentDestination() {
  if (previewUi_) return;  // no session; the relay already said so
  // IsLoggedIn(), not apiReady(): apiReady is api_.has_value(), set at SDK INIT
  // rather than at login, so it is true with no token at all.
  if (!Sdk().IsLoggedIn()) return;
  const hstring tag = currentTag_;
  if (AccountSignInView().Visibility() == Visibility::Visible) return;  // in Account's place
  if (tag == L"account") {
    account_->LoadAccount();
    Balance().Refresh();  // macOS AccountRootView onAppear parity
    // the plan pane shows the subscription state: the tracker reads the
    // details again (a free trial, a renewal switched off in a store)
    Balance().RefreshSubscriptionState();
    // a crypto invoice saved on this device and not paid comes back as the
    // plan pane's "Payment in progress" (crypto-pay §6.2)
    urnw::pages::CryptoInvoice().Resume();
    // R4: login methods, the auth code, the client id, the bonus referral code
    // and the referral network live on Account now, and SettingsPage is what
    // loads them (it still owns those rows - see BuildSections). Without this
    // they sit on "Please login to URnetwork" on the destination that shows
    // them, which is indistinguishable from being signed out.
    settings_->LoadSettings();
    if (referralsOpen_) referrals_->Load();  // the page is up in Account's place
  } else if (tag == L"wallet") {
    wallet_->LoadWallet();
    // (The leaderboard tag is gone with its destination, so this branch could
    // never run: no NavigationViewItem carries it since Wallet + Leaderboard
    // merged into Earnings, where the leaderboard is a tab on the ledger pane.
    // WalletPage still owns LoadLeaderboard for its own callers - the board's
    // first show in a session loads it, whether the tab is selected then or was
    // already selected when LoadWallet ran (LoadLeaderboardIfShowing), and the
    // ranking toggle re-reads the board when our row masks or unmasks.)
  } else if (tag == L"settings") {
    settings_->LoadSettings();
  }
}

// ---- the Refer and earn page (reached from Account's Referrals row) ---------

void MainWindow::OpenReferrals() {
  referralsOpen_ = true;
  AccountView().Visibility(Visibility::Collapsed);
  ReferralsView().Visibility(Visibility::Visible);
  // With no session (signed out, --preview-ui) Load settles every field on its
  // no-session state without a request; the referral-network row is
  // SettingsPage's, so its load (the sdk controller's lookup) runs alongside.
  referrals_->Load();
  if (!previewUi_ && Sdk().IsLoggedIn()) {
    settings_->LoadReferral();
    Balance().Refresh();  // the card paints from the store's referral figures
  }
}

void MainWindow::CloseReferrals() {
  referralsOpen_ = false;
  ReferralsView().Visibility(Visibility::Collapsed);
  AccountView().Visibility(Visibility::Visible);
}

// ---- the Sessions page (reached from Account's Sessions row) -----------------
// The page opens its own session controller on the in-process Api (with no
// session, --preview-ui included, it opens none and says so), and closes it
// with the page.

void MainWindow::OpenSessions() {
  sessionsOpen_ = true;
  AccountView().Visibility(Visibility::Collapsed);
  SessionsView().Visibility(Visibility::Visible);
  sessions_->Open();
}

void MainWindow::CloseSessions() {
  sessionsOpen_ = false;
  sessions_->Close();
  SessionsView().Visibility(Visibility::Collapsed);
  AccountView().Visibility(Visibility::Visible);
  // keyboard focus back on the row that opened the page
  account_->FocusSessionsNav();
}

// ---- the API keys page (reached from Account's API keys row) -----------------
// The page lists the network's keys on the in-process Api when it opens (with
// no session, --preview-ui included, it asks nothing and says so), and drops
// every answer still out when it closes.

void MainWindow::OpenApiKeys() {
  apiKeysOpen_ = true;
  AccountView().Visibility(Visibility::Collapsed);
  ApiKeysView().Visibility(Visibility::Visible);
  apiKeys_->Open();
}

void MainWindow::CloseApiKeys() {
  apiKeysOpen_ = false;
  apiKeys_->Close();
  ApiKeysView().Visibility(Visibility::Collapsed);
  AccountView().Visibility(Visibility::Visible);
  // keyboard focus back on the row that opened the page
  account_->FocusApiKeysNav();
}

bool MainWindow::OpenNamePage() {
  if (!sidecarShell_) return false;
  sidecarShell_->OpenOver({urnw::sidecar::account::kName, ""}, [weak = get_weak()] {
    if (auto self = weak.get()) self->account_->FocusNetworkName();
  });
  return true;
}

void MainWindow::OpenNameReport(std::string const& networkName) {
  if (!sidecarShell_) return;
  sidecarShell_->OpenOver(
      urnw::sidecar::account::ReportOf(networkName, urnet::SidecarNameReportPlaceLeaderboard), {});
}

void MainWindow::OpenOwnDomains() {
  if (!sidecarShell_) return;
  sidecarShell_->OpenOver({urnw::sidecar::account::kTeamDomains, ""}, [weak = get_weak()] {
    if (auto self = weak.get()) self->account_->FocusDomainsNav();
  });
}

// ---- the Licenses page (reached from Settings' Licenses row) -----------------
// No session and no API: the list is embedded in the SDK dll, so this opens the
// same way signed in, signed out and under --preview-ui.

void MainWindow::OpenLicenses() {
  SettingsView().Visibility(Visibility::Collapsed);
  LicensesView().Visibility(Visibility::Visible);
  licenses_->Load();
}

void MainWindow::CloseLicenses() {
  licenses_->OnClosed();
  LicensesView().Visibility(Visibility::Collapsed);
  SettingsView().Visibility(Visibility::Visible);
}

// ---- balance / plan (SubscriptionBalanceStore relay) -----------------------
// This used to paint two plan cards - the account panel's and Home's - which is
// why it lives at window level rather than in a page. Home's copy is gone (spec
// §5: the full plan belongs to Account), so what is left here is the Account
// card, the wallet checkout affordance and the quota warning. It stays at window
// level because the warning and the checkout button are on other destinations
// than the card is.

void MainWindow::OnBalanceChanged(urnw::BalanceSnapshot const& snapshot,
                                  urnw::BalancePollState const& poll) {
  if (onboarding_ && onboarding_->Visible()) onboarding_->OnBalance(snapshot);
  if (referrals_) referrals_->OnBalance();  // the Refer and earn card follows the store
  // ...and so do the referral network row and its update sheet
  if (settings_) settings_->OnReferral();
  // The Pro celebration, once per purchase: the store confirms the free ->
  // Pro flip after checkout (the upgrade sheet's success page reads the same
  // snapshot), and the flight plays over whatever is on screen.
  // A guest that paid first celebrates too.
  const bool becamePro =
      balance_.loaded && !balance_.isPro && snapshot.isPro &&
      !urnw::GuestSignsInFirst(balance_.guest, balance_.guestCanPay) &&
      !urnw::GuestSignsInFirst(snapshot.guest, snapshot.guestCanPay);
  const bool guestChanged = balance_.guest != snapshot.guest;
  balance_ = snapshot;
  balancePoll_ = poll;
  ApplyBalance();
  // the connect page's mode pill is UR Pro's (ConnectPage::ApplyPillStack)
  if (connect_) connect_->ApplyPillStack();
  // the low data and Pro ending notices follow the balance (DataPlanAlerts.h)
  ApplyDataPlanNotices();
  // a refreshed guest is known only from the server's guest: relabel it
  if (guestChanged) ApplyNetworkIdentity();
  TellSidecarBalance();
  // a converted guest's purchase continues once the server stops reporting a guest
  guestUpgrade_.Poll(balance_.guest);
  // ...unless a coin invoice's refund code is on screen: then once its sheet
  // closes (ReleaseProCelebration), so the buyer keeps the code first
  if (becamePro && proCelebrationHold_.PlayOnPro(ProCelebrationWaits())) LaunchProCelebration();
  // a guest that has paid is asked to add a sign-in, after the celebration
  OfferGuestSignIn();
}

bool MainWindow::ProCelebrationWaits() const {
  return urnw::cryptopay::HoldsProCelebration(upgradeSheet_ && upgradeSheet_->ShowsRefundCode(),
                                              !pendingPaidRefundCode_.empty());
}

void MainWindow::ReleaseProCelebration() {
  if (proCelebrationHold_.PlayOnClose(ProCelebrationWaits())) LaunchProCelebration();
}

// ---- the Pro celebration ----------------------------------------------------
// One flight at a time; the flight itself declines to start while one is in
// the air or when the system has animations off, so the callers stay simple.
void MainWindow::LaunchProCelebration() {
  if (!proCelebration_) {
    // the window content is what the mosaic freezes: the whole root grid,
    // title bar to status strip, which is what the host and canvas cover
    proCelebration_ = std::make_unique<urnw::ProCelebrationFlight>(
        ProCelebrationCanvas(), ProCelebrationMosaic(), Content());
  }
  proCelebration_->Launch();
}

// ---- referral crowning (the ur.io king-frog gold celebrations) --------------
//
// The store observed new referrals for this network. The first ever earns the
// full-window gold crowning overlay; later batches get the passing gold toast.
// Baseline bookkeeping already happened in the store, so showing UI is all
// that is left to do here.
void MainWindow::OnReferralCelebration(urnw::ReferralCelebration const& celebration) {
  if (celebration.isFirst) {
    ShowReferralCelebration(celebration);
    return;
  }
  if (!referralSnackbar_) {
    referralSnackbar_ =
        std::make_unique<urnw::kit::Snackbar>(ReferralSnackbar(), DispatcherQueue());
  }
  // a celebration comes from a loaded snapshot: its terms are the sdk's
  const std::optional<urnet::ReferralSnapshot> referral = Balance().Referral();
  referralSnackbar_->Show(
      hstring{urnw::PluralFormat("referral_toast_joined", celebration.joined, celebration.joined,
                                 referral ? referral->bonus_gib_per_day : 0)},
      InfoBarSeverity::Informational);
}

void MainWindow::ShowReferralCelebration(urnw::ReferralCelebration const& celebration) {
  namespace anim = Microsoft::UI::Xaml::Media::Animation;

  const std::optional<urnet::ReferralSnapshot> referral = Balance().Referral();
  ReferralCelebrationTitle().Text(Loc("referral_royalty"));
  ReferralCelebrationDetail().Text(
      hstring{urnw::PluralFormat("referral_celebration_detail", celebration.joined, celebration.joined,
                                 referral ? referral->bonus_gib_per_day : 0)});

  ReferralCelebrationCode().Text(referral ? H(referral->referral_code) : L"");
  ReferralCelebrationCopy().Content(LocBox("copy"));
  ReferralCelebrationShare().Content(LocBox("share"));

  if (!referralCelebrationWired_) {
    referralCelebrationWired_ = true;
    auto weak = get_weak();
    ReferralCelebrationClose().Click([weak](auto const&, auto const&) {
      if (auto self = weak.get()) self->HideReferralCelebration();
    });
    urnw::dismiss::CloseOnDismiss(ReferralCelebrationOverlay(), ReferralCelebrationCard(),
                                  ReferralCelebrationClose(), [weak] {
      if (auto self = weak.get()) self->HideReferralCelebration();
    });
    ReferralCelebrationCopy().Click([weak](auto const&, auto const&) {
      auto self = weak.get();
      if (!self) return;
      const auto current = Balance().Referral();
      if (!current || current->referral_code.empty()) return;
      winrt::Windows::ApplicationModel::DataTransfer::DataPackage package;
      package.SetText(H(current->referral_code));
      winrt::Windows::ApplicationModel::DataTransfer::Clipboard::SetContent(package);
      self->ReferralCelebrationCopy().Content(LocBox("copied"));
    });
    // windows has no share sheet in this app: "share" copies the invite
    // message, exactly like the account menu's share item
    ReferralCelebrationShare().Click([weak](auto const&, auto const&) {
      auto self = weak.get();
      if (!self) return;
      const auto current = Balance().Referral();
      if (!current || current->referral_code.empty()) return;
      winrt::Windows::ApplicationModel::DataTransfer::DataPackage package;
      package.SetText(hstring{urnw::ReferralShareText(
          urnw::Format("referral_share_message", urnw::Widen(current->referral_code)),
          urnw::Widen(urnw::ReferralLinkUrl(Sdk().linkHostName(), current->referral_code)))});
      winrt::Windows::ApplicationModel::DataTransfer::Clipboard::SetContent(package);
      self->HideReferralCelebration();
      if (!self->referralSnackbar_) {
        self->referralSnackbar_ = std::make_unique<urnw::kit::Snackbar>(
            self->ReferralSnackbar(), self->DispatcherQueue());
      }
      self->referralSnackbar_->Show(Loc("bonus_referral_code_copied_to_clipboard"),
                                    InfoBarSeverity::Success);
    });
  }

  ReferralCelebrationOverlay().Visibility(Visibility::Visible);

  // the site's aura pulse; skipped when the system disables animations
  if (winrt::Windows::UI::ViewManagement::UISettings().AnimationsEnabled()) {
    if (!referralAuraStoryboard_) {
      anim::DoubleAnimation pulse;
      pulse.From(0.55);
      pulse.To(0.95);
      pulse.Duration(Duration{
          std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(
              std::chrono::milliseconds(1700)),
          DurationType::TimeSpan});
      pulse.AutoReverse(true);
      pulse.RepeatBehavior(anim::RepeatBehavior{
          .Count = 0, .Duration = {}, .Type = anim::RepeatBehaviorType::Forever});
      anim::Storyboard::SetTarget(pulse, ReferralCelebrationAura());
      anim::Storyboard::SetTargetProperty(pulse, L"Opacity");
      referralAuraStoryboard_ = anim::Storyboard{};
      referralAuraStoryboard_.Children().Append(pulse);
    }
    referralAuraStoryboard_.Begin();
  }
}

// ---- onboarding ---------------------------------------------------------------

void MainWindow::ShowOnboarding() {
  EnsureOnboarding();
  onboarding_->Show();
}

void MainWindow::EnsureOnboarding() {
  if (!onboarding_) {
    auto weak = get_weak();
    urnw::Onboarding::Actions actions;
    actions.finish = [weak] {
      if (auto self = weak.get()) self->HideOnboarding();
    };
    actions.startCheckout = [weak](bool yearly, std::string const& method, bool skipTrial) {
      auto self = weak.get();
      if (!self) return;
      // a coin opens its invoice instead of the card checkout (crypto-pay §6.3)
      if (urnw::cryptopay::IsCoin(method)) {
        self->ShowCryptoCheckout(method);
      } else {
        self->ShowUpgradeCheckout(yearly, skipTrial);
      }
    };
    actions.redeemCode = [weak] {
      if (auto self = weak.get()) self->ShowRedeemSheet();
    };
    actions.openCompute = [weak](std::function<void()> returned) {
      if (auto self = weak.get()) self->OpenComputeBalance(std::move(returned));
    };
    onboarding_ = urnw::Onboarding::Create(OnboardingOverlay(), std::move(actions));
  }
}

void MainWindow::HideOnboarding() {
  if (onboarding_) onboarding_->Hide();
}

namespace {
// percent-decoding for the campaign link's query (the same rules as the
// checkout callbacks': '+' is a space)
std::string DecodeQueryValue(std::string const& s) {
  auto hexv = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
  };
  std::string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '%' && i + 2 < s.size()) {
      const int hi = hexv(s[i + 1]), lo = hexv(s[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
        continue;
      }
    }
    out.push_back(s[i] == '+' ? ' ' : s[i]);
  }
  return out;
}
}  // namespace

void MainWindow::HandleOnboardingLink(std::string const& url) {
  if (!Sdk().IsLoggedIn()) return;
  std::map<std::string, std::string> query;
  if (const size_t q = url.find('?'); q != std::string::npos) {
    size_t i = q + 1;
    while (i < url.size()) {
      const size_t amp = url.find('&', i);
      const std::string pair =
          url.substr(i, amp == std::string::npos ? std::string::npos : amp - i);
      if (const size_t eq = pair.find('='); eq != std::string::npos) {
        query[pair.substr(0, eq)] = DecodeQueryValue(pair.substr(eq + 1));
      }
      if (amp == std::string::npos) break;
      i = amp + 1;
    }
  }
  switch (urnw::ParseOnboardingLink(url)) {
    case urnw::OnboardingLink::Connect:
      SelectDestination(L"connect");
      break;
    case urnw::OnboardingLink::Widgets:
      // no widgets on the desktop: the Account page is the closest destination
      SelectDestination(L"account");
      break;
    case urnw::OnboardingLink::Offer:
      if (balance_.offer.active) {
        if (!onboarding_) ShowOnboarding();  // builds it (and shows page 1)
        if (onboarding_) onboarding_->ShowOffer();
      } else {
        ShowUpgradeSheet(URNET_PAYWALL_ENTRY_POINT_EMAIL_LINK, "");
      }
      break;
    case urnw::OnboardingLink::Feedback: {
      SelectDestination(L"support");
      int rating = 0;
      if (auto r = query.find("r"); r != query.end()) rating = std::atoi(r->second.c_str());
      const std::string why = query.count("why") ? query["why"] : std::string();
      std::string token = query.count("token") ? query["token"] : std::string();
      if (token.empty() && query.count("t")) token = query["t"];
      if (settings_) settings_->PrefillFromCampaign(token, rating, why);
      break;
    }
    case urnw::OnboardingLink::None:
      break;
  }
}

void MainWindow::HandleTop200SignLink(std::string const& url) {
  if (!Sdk().IsLoggedIn()) return;
  const urnw::top200sign::Link link = urnw::top200sign::ParseSignLink(url);
  if (!link.sign) return;
  SelectDestination(L"wallet");
  // never the binding in the log
  urnw::LogInfo("top200 sign: link {}", link.ok ? "pre-fills the sheet" : "is not a binding");
  wallet_->ShowTop200Sign(link.ok ? link.binding : std::string(), /*linkInvalid=*/!link.ok);
}

void MainWindow::OpenEarningsKeyScreen() {
  if (!Sdk().IsLoggedIn() || previewUi_) return;
  // the Earnings load this navigation starts makes the flow the screen needs
  SelectDestination(L"wallet");
  wallet_->OpenKeyScreenWhenReady();
}

void MainWindow::OpenTop200Claim() {
  if (!Sdk().IsLoggedIn() || previewUi_) return;
  SelectDestination(L"wallet");
  auto content = Content().try_as<FrameworkElement>();
  if (content && !content.XamlRoot()) {
    // a window made for this click: the screen opens when its content loads, once
    auto loaded = std::make_shared<winrt::event_token>();
    *loaded = content.Loaded([weak = get_weak(), loaded](auto const& sender, auto const&) {
      if (auto element = sender.try_as<FrameworkElement>()) element.Loaded(*loaded);
      if (auto self = weak.get()) self->wallet_->ShowTop200Claim();
    });
    return;
  }
  wallet_->ShowTop200Claim();
}

void MainWindow::OnTop200ClaimChanged() { wallet_->ReadTop200Claim(); }

void MainWindow::OpenHotspotProxySheet(std::string const& link) {
  if (!Sdk().IsLoggedIn() || previewUi_) return;
  SelectDestination(L"settings");
  auto content = Content().try_as<FrameworkElement>();
  if (content && !content.XamlRoot()) {
    // a window made for this link: the sheet opens when its content loads,
    // once
    auto loaded = std::make_shared<winrt::event_token>();
    *loaded = content.Loaded([weak = get_weak(), loaded, link](auto const& sender, auto const&) {
      if (auto element = sender.try_as<FrameworkElement>()) element.Loaded(*loaded);
      if (auto self = weak.get()) self->settings().OpenHotspotProxySheet(link);
    });
    return;
  }
  settings().OpenHotspotProxySheet(link);
}

void MainWindow::OpenAccountPlan() {
  if (!Sdk().IsLoggedIn() || previewUi_) return;
  // Account already selected raises no navigation, which would close a page up
  // in its place: close them here
  if (referralsOpen_) CloseReferrals();
  if (sessionsOpen_) CloseSessions();
  if (apiKeysOpen_) CloseApiKeys();
  SelectDestination(L"account");
}

winrt::fire_and_forget MainWindow::ShowCryptoPayment(std::string entryPoint) {
  if (SignsInFirst()) {  // the server refuses this guest's payment (ShowUpgradeSheet)
    DivertGuestToConversion([weak = get_weak(), entryPoint] {
      if (auto self = weak.get()) self->ShowCryptoPayment(entryPoint);
    });
    co_return;
  }
  if (sheetOpen_) co_return;
  auto self = get_strong();
  self->sheetOpen_ = true;
  bool guestSignInRequired = false;
  try {
    self->upgradeSheet_ = urnw::UpgradeSheet::CreateForCrypto(Content().XamlRoot(), Sdk(), Balance(),
                                                              urnw::pages::CryptoInvoice());
    // the paywall impression, once for this opening: the past due notice's
    // Pay with crypto is a payment that did not go through (the sdk's
    // payment_failed, as apple's and android's notices send it), the Account
    // button's year a Get Pro
    if (Sdk().eventsReady()) {
      Sdk().events().PaywallShown(entryPoint, "", self->balance_.offer.active);
    }
    co_await self->upgradeSheet_->Dialog().ShowAsync();
    guestSignInRequired = self->upgradeSheet_->GuestSignInRequired();
  } catch (...) {
  }
  self->upgradeSheet_.reset();
  self->sheetOpen_ = false;
  // a Pro celebration held while the sheet showed a refund code plays now
  self->ReleaseProCelebration();
  // the server refused the invoice for a guest network the balance had not
  // reported yet: the conversion, then the products once it is done
  if (guestSignInRequired) {
    self->DivertGuestToConversion([weak = self->get_weak(), entryPoint] {
      if (auto self = weak.get()) self->ShowCryptoPayment(entryPoint);
    });
  }
}

void MainWindow::NoteConnected() {
  // connect.first: once per network. The network id keys the memory, so a
  // second account on the same machine gets its own first connect.
  if (!Sdk().eventsReady()) return;
  auto byJwt = Sdk().ParsedJwt();
  if (!byJwt) return;
  const std::string networkId = byJwt->NetworkId ? *byJwt->NetworkId : byJwt->NetworkName;
  if (networkId.empty()) return;
  const std::string key = "connect_first_" + networkId;
  // every stats push while connected comes here: the memory is asked once a
  // network (firstConnectAsked_)
  if (key == firstConnectAsked_) return;
  firstConnectAsked_ = key;
  // The memory is the app prefs file: read and written off this thread
  // (SdkHost::PostFileWork), and the event sent back on this one, as before.
  auto queue = DispatcherQueue();
  Sdk().PostFileWork("a network's first connect", [queue, key] {
    if (urnw::LoadAppPrefs().value(key, false)) return;
    urnw::SaveAppPref(key.c_str(), true);
    queue.TryEnqueue([] {
      if (Sdk().eventsReady()) Sdk().events().ConnectFirst();
    });
  });
}

// The upgrade sheet opened straight on the checkout for the plan the
// onboarding page picked (its own products page would only ask again).
winrt::fire_and_forget MainWindow::ShowUpgradeCheckout(bool yearly, bool skipTrial) {
  if (SignsInFirst()) {  // the server refuses this guest's payment (ShowUpgradeSheet)
    DivertGuestToConversion([weak = get_weak(), yearly, skipTrial] {
      if (auto self = weak.get()) self->ShowUpgradeCheckout(yearly, skipTrial);
    });
    co_return;
  }
  if (sheetOpen_) co_return;
  auto self = get_strong();
  self->sheetOpen_ = true;
  bool guestSignInRequired = false;
  try {
    self->upgradeSheet_ = urnw::UpgradeSheet::CreateForCheckout(
        Content().XamlRoot(), Sdk(), Balance(), urnw::pages::CryptoInvoice(), yearly,
        urnw::cryptopay::kMethodCard, skipTrial);
    co_await self->upgradeSheet_->Dialog().ShowAsync();
    guestSignInRequired = self->upgradeSheet_->GuestSignInRequired();
  } catch (...) {
  }
  self->upgradeSheet_.reset();
  self->sheetOpen_ = false;
  // a Pro celebration held while the sheet showed a refund code plays now
  self->ReleaseProCelebration();
  // the server refused the checkout for a guest network the balance had not
  // reported yet: the conversion, then this checkout once it is done
  if (guestSignInRequired) {
    self->DivertGuestToConversion([weak = self->get_weak(), yearly, skipTrial] {
      if (auto self = weak.get()) self->ShowUpgradeCheckout(yearly, skipTrial);
    });
  }
}

// The upgrade sheet opened straight on the invoice of the coin an onboarding
// page picked (crypto-pay §6.3): its products page stands behind the invoice
// for a refusal and for Pay another way.
winrt::fire_and_forget MainWindow::ShowCryptoCheckout(std::string method) {
  if (SignsInFirst()) {  // the server refuses this guest's payment (ShowUpgradeSheet)
    DivertGuestToConversion([weak = get_weak(), method] {
      if (auto self = weak.get()) self->ShowCryptoCheckout(method);
    });
    co_return;
  }
  if (sheetOpen_) co_return;
  auto self = get_strong();
  self->sheetOpen_ = true;
  bool guestSignInRequired = false;
  try {
    self->upgradeSheet_ =
        urnw::UpgradeSheet::CreateForCheckout(Content().XamlRoot(), Sdk(), Balance(),
                                              urnw::pages::CryptoInvoice(), /*yearly=*/true, method);
    co_await self->upgradeSheet_->Dialog().ShowAsync();
    guestSignInRequired = self->upgradeSheet_->GuestSignInRequired();
  } catch (...) {
  }
  self->upgradeSheet_.reset();
  self->sheetOpen_ = false;
  // a Pro celebration held while the sheet showed a refund code plays now
  self->ReleaseProCelebration();
  // the server refused the invoice for a guest network the balance had not
  // reported yet: the conversion, then this invoice once it is done
  if (guestSignInRequired) {
    self->DivertGuestToConversion([weak = self->get_weak(), method] {
      if (auto self = weak.get()) self->ShowCryptoCheckout(method);
    });
  }
}

// The Account page's "Payment in progress": the upgrade sheet on the invoice
// the store resumed, its products page behind it.
winrt::fire_and_forget MainWindow::ShowCryptoInvoice() {
  if (SignsInFirst()) {  // the server refuses this guest's payment (ShowUpgradeSheet)
    DivertGuestToConversion([weak = get_weak()] {
      if (auto self = weak.get()) self->ShowCryptoInvoice();
    });
    co_return;
  }
  if (sheetOpen_) co_return;
  auto self = get_strong();
  self->sheetOpen_ = true;
  bool guestSignInRequired = false;
  try {
    self->upgradeSheet_ = urnw::UpgradeSheet::CreateForInvoice(Content().XamlRoot(), Sdk(), Balance(),
                                                               urnw::pages::CryptoInvoice());
    co_await self->upgradeSheet_->Dialog().ShowAsync();
    guestSignInRequired = self->upgradeSheet_->GuestSignInRequired();
  } catch (...) {
  }
  self->upgradeSheet_.reset();
  self->sheetOpen_ = false;
  // a Pro celebration held while the sheet showed a refund code plays now
  self->ReleaseProCelebration();
  if (guestSignInRequired) {
    self->DivertGuestToConversion([weak = self->get_weak()] {
      if (auto self = weak.get()) self->ShowUpgradeSheet(URNET_PAYWALL_ENTRY_POINT_OTHER, "");
    });
  }
}

void MainWindow::HideReferralCelebration() {
  if (referralAuraStoryboard_) referralAuraStoryboard_.Stop();
  ReferralCelebrationOverlay().Visibility(Visibility::Collapsed);
  // reset the copy acknowledgement for the next showing
  ReferralCelebrationCopy().Content(LocBox("copy"));
}

namespace {

// An Account balance figure (Daily Data Balance, Used, Pending, Available):
// the compact byte count once a snapshot has landed, its state before
// (PlanView.h FigureFor), never an invented "0 B".
void ApplyBalanceFigure(TextBlock const& value, urnw::planview::FigureView figureView,
                        int64_t byteCount) {
  switch (figureView) {
    case urnw::planview::FigureView::Figure:
      value.Text(H(urnw::FormatByteCountCompact(byteCount)));
      // the value style's own colour, after a state's
      value.ClearValue(TextBlock::ForegroundProperty());
      return;
    case urnw::planview::FigureView::Loading:
      urnw::rows::ApplyFieldState(value, urnw::rows::FieldState::Loading);
      return;
    case urnw::planview::FigureView::Failed:
      // the read failed or ran past its deadline: the plan value's Try again
      // reads it again (planview::OffersBalanceRetry)
      urnw::rows::ApplyFieldState(value, urnw::rows::FieldState::Failed);
      return;
    case urnw::planview::FigureView::NoSession:
      urnw::rows::ApplyFieldState(value, urnw::rows::FieldState::NoSession);
      return;
  }
}

}  // namespace

void MainWindow::ApplyBalance() {
  // plan value: Guest / Free / Pro (macOS AccountRootView), and while unknown
  // Loading, or Something went wrong with Try again, never Free (PlanView.h)
  const urnw::planview::PlanView planView = balance_.planView;
  // the figures' state, from the same snapshot (below)
  const urnw::planview::FigureView figureView =
      urnw::planview::FigureFor(balance_.loaded, balance_.lastReadFailed, Sdk().IsLoggedIn());
  const bool planUnknown = planView == urnw::planview::PlanView::Loading ||
                           planView == urnw::planview::PlanView::Failed;
  AccountPlanValueText().Text(Loc(urnw::planview::PlanValueKey(planView, balance_.guest)));
  AccountPlanRetryButton().Content(LocBox("try_again"));
  // Try again for the plan's failed read, and for the figures' too: a Pro
  // claim or a guest shows the plan, and only the figures show the failure
  AccountPlanRetryButton().Visibility(
      urnw::planview::OffersBalanceRetry(planView, figureView, balance_.guest)
          ? Visibility::Visible
          : Visibility::Collapsed);
  // Pro gold (android theme/Color.kt ProGold). Android spends this colour on the
  // Pro entitlement and on nothing else, so the plan value is the ONE place on
  // these cards that may wear it — until now "Supporter" was a word in the same
  // white as every other label, and the entitlement was invisible. The quiet
  // button beside it, which sells Pro more, stays un-gilded.
  auto planBrush = balance_.isPro ? urnw::colors::ProGoldBrush()
                   // an unknown plan's words are a state, not a plan: muted
                   : (planUnknown && !balance_.guest) ? urnw::colors::MutedBrush()
                                                      : urnw::colors::TextBrush();
  AccountPlanValueText().Foreground(planBrush);
  // a Pro network's plan label replays the Pro celebration on a tap (android
  // AccountRootSubscription onPlanLabelTap); free and guest labels stay text
  if (!proPlanTapWired_) {
    proPlanTapWired_ = true;
    AccountPlanValueText().Tapped([weak = get_weak()](auto const&, auto const&) {
      if (auto self = weak.get()) {
        if (self->balance_.isPro && !self->balance_.guest) self->LaunchProCelebration();
      }
    });
  }
  AccountPlanValueText().IsTapEnabled(balance_.isPro && !balance_.guest);

  // the upgrade affordances show for every plan but Pro, one still being read
  // or whose read failed too (PlanView.h). A guest whose payment the server
  // refuses gets a create-account affordance in its place (macOS
  // AccountRootView, linux ConnectDrawer), which adds a sign-in to its own
  // network (LoginPage::OpenGuestConversion); one that pays first has both.
  const bool signsInFirst = SignsInFirst();
  const auto upgradeVisibility = urnw::planview::OffersUpgrade(planView, signsInFirst)
                                     ? Visibility::Visible
                                     : Visibility::Collapsed;
  AccountUpgradeButton().Content(LocBox(signsInFirst ? "create_an_account" : "upgrade"));
  AccountUpgradeButton().Visibility(signsInFirst ? Visibility::Visible : upgradeVisibility);
  AccountCreateAccountButton().Content(LocBox("create_an_account"));
  AccountCreateAccountButton().Visibility(
      balance_.guest && !signsInFirst ? Visibility::Visible : Visibility::Collapsed);
  // the wallet panel's checkout stays hidden where an account comes first
  UpgradeButton().Visibility(upgradeVisibility);

  // Someone with Pro can buy more, on this card alone (owner, 2026-12-22): the
  // sdk's button and the line under it, in its words.
  const bool buyMore =
      urnw::substate::ShowsBuyMorePro(balance_.buyPro, balance_.isPro, signsInFirst);
  if (buyMore) {
    AccountBuyMoreProButton().Content(LocBox(balance_.buyPro->labelKey));
    AccountBuyMoreProNote().Text(balance_.buyPro->noteKey.empty()
                                     ? hstring{}
                                     : Loc(balance_.buyPro->noteKey));
  }
  AccountBuyMoreProButton().Visibility(buyMore ? Visibility::Visible : Visibility::Collapsed);
  AccountBuyMoreProNote().Visibility(
      buyMore && !balance_.buyPro->noteKey.empty() ? Visibility::Visible : Visibility::Collapsed);

  // the Stripe customer portal only manages a Stripe subscription
  if (settings_) settings_->ApplySubscriptionStore(balance_.subscriptionStoreFamily);
  // the payment failed notice and the free trial's line: the sdk's
  // subscription state, whatever the plan and its store say
  if (settings_) settings_->ApplySubscriptionState(balance_.subscriptionState);

  // the small ring while the post-checkout confirmation poll runs
  AccountPlanRing().IsActive(balancePoll_.confirming);
  AccountPlanRing().Visibility(balancePoll_.confirming ? Visibility::Visible
                                                       : Visibility::Collapsed);

  if (accountUsageBar_) {
    accountUsageBar_->Update(balance_.usedByteCount, balance_.pendingByteCount,
                             balance_.availableByteCount);
  }
  // The bar shows the shape of the balance (one faint track before any); these
  // rows carry the daily balance and the three figures the legend dots only
  // colour. Same snapshot fields, same compact format, once a snapshot has
  // landed. Before it there is no balance to report, and "0 B" asserted a
  // figure the server never gave: their state is Loading while the read is on
  // its way and Failed once it failed or ran past its deadline, never Loading
  // for good (monitor alert 213).
  ApplyBalanceFigure(AccountDailyValue(), figureView, balance_.startBalanceByteCount);
  ApplyBalanceFigure(AccountUsedValue(), figureView, balance_.usedByteCount);
  ApplyBalanceFigure(AccountPendingValue(), figureView, balance_.pendingByteCount);
  ApplyBalanceFigure(AccountAvailableValue(), figureView, balance_.availableByteCount);

  // referral rows: "Total Referrals: N" and "+N GiB/Day" (the GiB per day the
  // referrals earn, per day -- pro.yml referral; this row said GiB/Month), from
  // the sdk's referral snapshot once its read lands; a failed read is not "0"
  // but the error and Try again
  const std::optional<urnet::ReferralSnapshot> referral = Balance().Referral();
  const std::string referralLoad = referral ? referral->load_state : std::string();
  if (referralLoad == urnet::ReferralLoadLoaded) {
    AccountReferralTotals().Text(hstring{urnw::Format("total_referrals_lld", referral->total_referrals)});
    AccountReferralBonus().Text(hstring{urnw::Format("referral_bonus", referral->earned_gib_per_day)});
  } else {
    AccountReferralTotals().Text(Loc("total_referrals"));
    AccountReferralBonus().Text(Loc(referralLoad == urnet::ReferralLoadFailed
                                        ? "something_went_wrong"
                                        : "loading"));
  }
  AccountReferralRetry().Content(LocBox("try_again"));
  AccountReferralRetry().Visibility(referralLoad == urnet::ReferralLoadFailed
                                        ? Visibility::Visible
                                        : Visibility::Collapsed);
  // the program's rule under its numbers, from the same terms the bonus figure
  // above is computed with (pro.yml through the sdk, not a hardcoded 3); none
  // signed out
  AccountReferralDetail().Text(
      referral ? hstring{urnw::Format("referral_panel_detail", referral->bonus_gib_per_day)}
               : hstring{});

  // "Does not renew" under a crypto year, and the term notice once it ended
  if (cryptoAccount_) cryptoAccount_->ApplyBalance(balance_);

  UpdateBalanceWarning();
  // the open upgrade sheet watches for the plan flip / poll timeout
  if (upgradeSheet_) upgradeSheet_->OnBalance(balance_, balancePoll_);
}

void MainWindow::OnCryptoInvoiceChanged(urnw::cryptopay::CryptoInvoiceView const& view) {
  // the invoice's refund code, kept for it from the sdk's state as it comes,
  // before anything dismisses the invoice; forgotten with no invoice to name
  // (a sign-out, a dismissed or a new one)
  if (view.intentId.empty()) cryptoRefundKept_ = urnw::cryptopay::KeptRefundCode{};
  const std::string refundCode = cryptoRefundKept_.Apply(view);
  // "Payment in progress" while a saved invoice is not paid
  if (cryptoAccount_) cryptoAccount_->ApplyInvoice(view);
  // the open upgrade sheet: the answer to its start, and the invoice it shows
  if (upgradeSheet_) upgradeSheet_->OnInvoice(view);
  // An invoice credited with no sheet on it (an answer that was in flight when
  // its sheet closed, or a status read in the background): the success path a
  // sheet would take, once per invoice (the store remembers which, and a sheet
  // that showed it paid has noted it). The plan is read again at once, and
  // the Pro celebration plays when it flips. With a refund code the upgrade
  // sheet then opens on its success page with the code (the owner,
  // 2026-12-16, as Apple does), which reports the purchase completed once and
  // never closes by itself. Without one, as before refund codes.
  auto& invoices = urnw::pages::CryptoInvoice();
  const urnw::cryptopay::PaidAwayAction action = urnw::cryptopay::PaidAwayActionFor(
      view, upgradeSheet_ != nullptr, invoices.PaidHandled(view.intentId), refundCode);
  if (action == urnw::cryptopay::PaidAwayAction::None) return;
  invoices.NotePaidHandled(view.intentId);
  Balance().StartConfirmationPolling();
  if (action == urnw::cryptopay::PaidAwayAction::ShowSuccess) {
    pendingPaidInvoice_ = view;
    pendingPaidRefundCode_ = refundCode;
    ShowPendingCryptoPaidSuccess();
  }
}

void MainWindow::ShowPendingCryptoPaidSuccess() {
  if (pendingPaidRefundCode_.empty()) return;
  // the code belongs to the network that paid: a sign-out drops it
  if (!Sdk().IsLoggedIn()) {
    pendingPaidRefundCode_.clear();
    pendingPaidInvoice_ = urnw::cryptopay::CryptoInvoiceView{};
    return;
  }
  const auto content = Content();
  if (sheetOpen_ || !content || !content.XamlRoot()) {
    // another sheet holds the window (only one ContentDialog shows at a
    // time), or the window is not laid out yet: again in a moment
    if (!paidSuccessRetry_) {
      paidSuccessRetry_ = DispatcherQueue().CreateTimer();
      paidSuccessRetry_.Interval(std::chrono::seconds(1));
      paidSuccessRetry_.IsRepeating(false);
      paidSuccessRetry_.Tick([weak = get_weak()](auto const&, auto const&) {
        if (auto self = weak.get()) self->ShowPendingCryptoPaidSuccess();
      });
    }
    paidSuccessRetry_.Stop();
    paidSuccessRetry_.Start();
    return;
  }
  urnw::cryptopay::CryptoInvoiceView paid = std::move(pendingPaidInvoice_);
  std::string refundCode = std::move(pendingPaidRefundCode_);
  pendingPaidInvoice_ = urnw::cryptopay::CryptoInvoiceView{};
  pendingPaidRefundCode_.clear();
  ShowCryptoPaidSuccess(std::move(paid), std::move(refundCode));
}

// A coin's invoice credited with no upgrade sheet on it: the sheet on its
// success page, the refund code under the success card, until the buyer
// closes it.
winrt::fire_and_forget MainWindow::ShowCryptoPaidSuccess(urnw::cryptopay::CryptoInvoiceView paid,
                                                         std::string refundCode) {
  if (sheetOpen_) co_return;  // ShowPendingCryptoPaidSuccess waits for the window
  auto self = get_strong();
  self->sheetOpen_ = true;
  try {
    self->upgradeSheet_ = urnw::UpgradeSheet::CreateForPaidInvoice(
        Content().XamlRoot(), Sdk(), Balance(), urnw::pages::CryptoInvoice(), paid, refundCode);
    co_await self->upgradeSheet_->Dialog().ShowAsync();
  } catch (...) {
  }
  self->upgradeSheet_.reset();
  self->sheetOpen_ = false;
  // a Pro celebration held while the sheet showed a refund code plays now
  self->ReleaseProCelebration();
  // this frame's copy of the code, now the sheet is gone
  refundCode.clear();
}

void MainWindow::SetInsufficientBalance(bool insufficient) {
  insufficientBalance_ = insufficient;
  UpdateBalanceWarning();
}

void MainWindow::SetBalanceExhausted(bool exhausted) {
  // pushed with every balance push; re-render only on a change
  if (exhausted == balanceExhausted_) return;
  balanceExhausted_ = exhausted;
  UpdateBalanceWarning();
}

void MainWindow::SetBalanceRecovery(urnw::balance::RecoveryState state) {
  // pushed with every stats and balance push; re-render only on a change
  if (state == balanceRecovery_) return;
  balanceRecovery_ = state;
  UpdateBalanceWarning();
}

void MainWindow::SetDataLimit(bool dataLimit) {
  // pushed with every stats and balance push; re-render only on a change
  if (dataLimit == dataLimit_) return;
  dataLimit_ = dataLimit;
  UpdateBalanceWarning();
}

void MainWindow::ApplyBalanceDisconnect(bool offered) {
  if (balanceDisconnect_) {
    balanceDisconnect_.Visibility(offered ? Visibility::Visible : Visibility::Collapsed);
  }
}

void MainWindow::UpdateBalanceWarning() {
  // macOS ConnectActions: the insufficient-balance CTA shows for a non-Pro
  // account when no confirmation poll is bridging a just-made purchase. A
  // refused start waiting on the balance keeps it open with its Cancel, and a
  // paying account refused at a data limit gets it in words for the limit.
  BalanceWarning().IsOpen(urnw::balance::BannerOpen(outOfBalance() || dataLimit_, balanceRecovery_));
  const auto offered = urnw::balance::BannerOffersUpgrade(dataLimit_) ? Visibility::Visible
                                                                      : Visibility::Collapsed;
  if (balanceUpgrade_) balanceUpgrade_.Visibility(offered);
  if (balanceWhy_) balanceWhy_.Visibility(offered);
  // a Pro plan at its data limit is offered data instead (D3)
  const auto data = urnw::planalerts::BannerOffersData(dataLimit_) ? Visibility::Visible : Visibility::Collapsed;
  if (balanceBuyData_) balanceBuyData_.Visibility(data);
  if (balanceRedeem_) balanceRedeem_.Visibility(data);
  // Buy data's note goes with the data limit, but not before its page opened:
  // the disconnect itself may end the limit's banner
  if (data == Visibility::Collapsed && !(buyDataTimer_ && buyDataTimer_.IsRunning())) {
    BuyDataNotice().IsOpen(false);
  }
  // upsell.out_of_data.shown, once while the banner is open
  ObserveOutOfDataUpsell();
  if (balanceRecoveryCancel_) {
    const bool cancel = urnw::balance::RecoveryLinesFor(outOfBalance(), false, outOfBalanceKind(),
                                                        balanceRecovery_)
                            .cancel;
    balanceRecoveryCancel_.Visibility(cancel ? Visibility::Visible : Visibility::Collapsed);
  }
  // The hero canvas renders the same two account states (error / processing)
  // off the same fields, so it is re-rendered from the ONE place they change.
  // Guarded: the balance relay can land before the pages are constructed.
  if (connect_) connect_->ApplyConnectStatus();
}

// ---- the client limit notice (ClientLimitNotice.h) ------------------------------

void MainWindow::SetClientLimitNotice(std::optional<urnw::clientlimit::Notice> notice) {
  if (notice == clientLimitNotice_) return;
  clientLimitNotice_ = notice;
  ApplyClientLimitNotice();
}

void MainWindow::ApplyClientLimitNotice() {
  auto bar = ClientLimitNotice();
  if (!clientLimitNotice_) {
    bar.IsOpen(false);
    return;
  }
  // what to do for the plan: upgrade, or free a slot (the sdk's prompt)
  const bool offersUpgrade = clientLimitNotice_->offersUpgrade;
  bar.Title(Loc(urnw::clientlimit::kTitleKey));
  bar.Message(
      hstring{urnw::clientlimit::MessageText(urnw::clientlimit::MessageKey(*clientLimitNotice_))});
  if (clientLimitUpgrade_)
    clientLimitUpgrade_.Visibility(offersUpgrade ? Visibility::Visible : Visibility::Collapsed);
  if (clientLimitManage_)
    clientLimitManage_.Visibility(offersUpgrade ? Visibility::Collapsed : Visibility::Visible);
  bar.IsOpen(true);
}

void MainWindow::OpenNoticeUpgrade(std::string entryPoint, std::string feature) {
  // a guest whose payment the server refuses first creates a full account, then
  // the sheet (GuestUpgradeContinuation)
  if (SignsInFirst()) {
    DivertGuestToConversion([weak = get_weak(), entryPoint, feature] {
      if (auto self = weak.get()) self->ShowUpgradeSheet(entryPoint, feature);
    });
    return;
  }
  ShowUpgradeSheet(entryPoint, feature);
}

// ---- the Pro features notice (ProFeaturesNotice.h) ------------------------------

void MainWindow::SetProFeaturesNotice(urnw::profeatures::Notice const& notice) {
  if (notice == proFeaturesNotice_) return;
  proFeaturesNotice_ = notice;
  ApplyProFeaturesNotice();
}

void MainWindow::SetHostedProxies(urnw::profeatures::HostedProxies const& hostedProxies) {
  if (hostedProxies == hostedProxies_) return;
  hostedProxies_ = hostedProxies;
  if (settings_) settings_->ApplyHostedProxies(hostedProxies_);
}

void MainWindow::ApplyProFeaturesNotice() {
  auto bar = ProFeaturesNotice();
  // the words for the sdk's prompt: before the switch, or after it
  const std::optional<urnw::profeatures::Words> words =
      urnw::profeatures::WordsFor(proFeaturesNotice_.prompt);
  if (!words) {
    bar.IsOpen(false);
    // a closed InfoBar still measures its margin: no gap under the client limit notice
    bar.Visibility(Visibility::Collapsed);
    return;
  }
  bar.Title(Loc(words->titleKey));
  bar.Message(urnw::profeatures::MessageText(*words, proFeaturesNotice_.endTimeMillis));
  proFeaturesProxyNeeds_.Visibility(words->asksProxyNeeds ? Visibility::Visible
                                                         : Visibility::Collapsed);
  bar.Visibility(Visibility::Visible);
  bar.IsOpen(true);
}

// ---- the account sign-in notice (AuthLogoutNotice.h) ----------------------------

void MainWindow::ApplyAccountSignInNotice() {
  const std::string& notice = urnw::App().sidecarHost().accountNoticeId();
  if (notice == accountNoticeId_) return;
  accountNoticeId_ = notice;
  auto bar = AccountSignInNotice();
  const char* lead = urnw::authlogout::AccountSignInLeadKey(accountNoticeId_);
  const char* line = urnw::authlogout::AccountSignInLineKey(accountNoticeId_);
  if (!*line) {
    bar.IsOpen(false);
    // a closed InfoBar still measures its margin: no gap above the destinations
    bar.Visibility(Visibility::Collapsed);
    return;
  }
  // "This session was signed out from another device." ahead of "Sign in
  // again to manage sessions." only when the server confirmed it
  bar.Message(*lead ? Loc(lead) + L" " + Loc(line) : Loc(line));
  bar.Visibility(Visibility::Visible);
  bar.IsOpen(true);
}

void MainWindow::SetSignUpPasswordRetired(bool retired) {
  auto bar = SignUpPasswordRetiredNotice();
  if (retired) bar.Message(Loc("sign_up_password_retired"));
  // a closed InfoBar still measures its margin: no gap in the connect column
  bar.Visibility(retired ? Visibility::Visible : Visibility::Collapsed);
  bar.IsOpen(retired);
}

// ---- the low-data warning (the sdk's LowDataWarningForBalance) -----------------

void MainWindow::SetLowDataWarning(std::wstring const& message) {
  if (message == lowDataWarningMessage_) return;
  lowDataWarningMessage_ = message;
  ApplyLowDataWarning();
}

void MainWindow::ApplyLowDataWarning() {
  auto bar = LowDataWarningNotice();
  if (lowDataWarningMessage_.empty()) {
    bar.IsOpen(false);
    // a closed InfoBar still measures its margin: no gap in the connect column
    bar.Visibility(Visibility::Collapsed);
    return;
  }
  bar.Title(Loc("low_data_warning_title"));
  bar.Message(hstring{lowDataWarningMessage_});
  // a Pro plan has no upgrade to offer
  if (lowDataWarningUpgrade_)
    lowDataWarningUpgrade_.Visibility(balance_.isPro ? Visibility::Collapsed : Visibility::Visible);
  bar.Visibility(Visibility::Visible);
  bar.IsOpen(true);
}

winrt::fire_and_forget MainWindow::ShowManageDevicesSheet(bool forSignIn, hstring message) {
  if (!forSignIn && AsksAccountSignIn([weak = get_weak(), message] {
        if (auto self = weak.get()) self->ShowManageDevicesSheet(false, message);
      })) {
    co_return;
  }
  if (sheetOpen_) co_return;  // only one ContentDialog can show at a time
  auto self = get_strong();
  self->sheetOpen_ = true;
  bool upgrade = false;
  try {
    self->manageDevicesSheet_ =
        urnw::ManageDevicesSheet::Create(Content().XamlRoot(), Sdk(), forSignIn, message);
    co_await self->manageDevicesSheet_->Dialog().ShowAsync();
    upgrade = self->manageDevicesSheet_->UpgradeRequested();
  } catch (...) {
  }
  // the list closes with the sheet, whatever closed it
  if (self->manageDevicesSheet_) self->manageDevicesSheet_->Close();
  self->manageDevicesSheet_.reset();
  self->sheetOpen_ = false;
  // a proxy removed there changes what the Pro features notice says
  urnw::App().RefreshProFeatures();
  // its Pro features notice's Get Pro, now that no sheet is open
  if (upgrade)
    self->OpenNoticeUpgrade(URNET_PAYWALL_ENTRY_POINT_FEATURE_GATE, URNET_PAYWALL_FEATURE_PROXY_PROTOCOL);
}

void MainWindow::OfferSignInManageDevices(std::string const& error) {
  const char* key = urnw::clientlimit::SignInRefusalMessageKey(error);
  if (manageDevicesSheet_ && manageDevicesSheet_->ForSignIn()) {
    // a retry of the refused sign-in answered: what it said, above the list,
    // in words for either refusal token (the account's session cap can refuse
    // the retry too, SessionLimitNotice.h), never the token
    const char* words = urnw::sessionlimit::SignInRefusalKey(error);
    manageDevicesSheet_->SetMessage(words ? hstring{urnw::clientlimit::MessageText(words)}
                                          : hstring{urnw::Widen(error)});
    return;
  }
  // The network's client limit refused the sign-in: the device list, where a
  // removal frees a slot and runs the sign-in again (SdkHost keeps it). No Get
  // Pro here: a purchase needs a signed-in account, and the server signs the
  // apps in and holds a free plan at connect, where the notice offers it.
  if (key && Sdk().HasRefusedSignIn())
    ShowManageDevicesSheet(true, hstring{urnw::clientlimit::MessageText(key)});
}

// ---- the in-app service manager (beta spec §3) ------------------------------
//
// One snapshot, one writer set. RefreshServiceSetup and the two Begin* verbs
// are the only things that assign serviceSetup_, all on the UI thread, and
// every assignment ends in ApplyServiceSetup — the same shape as the balance
// relay above, for the same reason: the banner and the Settings row must never
// disagree about what the SCM said.

void MainWindow::ApplyServiceSetup() {
  // Guarded like UpdateBalanceWarning's connect_ guard: the first refresh is
  // kicked from the ctor and could in principle land before the pages exist.
  if (connect_) connect_->ApplyServiceSetup(serviceSetup_);
  if (settings_) settings_->ApplyServiceSetup(serviceSetup_);
}

winrt::fire_and_forget MainWindow::RefreshServiceSetup() {
  // While an elevated verb runs, ITS completion is the next truth — a refresh
  // racing it would publish the pre-verb state over the post-verb one.
  if (serviceProbeInFlight_ || serviceSetup_.busy) co_return;
  serviceProbeInFlight_ = true;
  auto weak = get_weak();
  auto queue = DispatcherQueue();

  co_await winrt::resume_background();
  auto observation = urnw::ServiceSetup::Classify();

  queue.TryEnqueue([weak, observation = std::move(observation)]() mutable {
    auto self = weak.get();
    if (!self) return;
    self->serviceProbeInFlight_ = false;
    if (self->serviceSetup_.busy) return;  // a verb started meanwhile; it publishes
    // A standing notice survives a refresh that observes the SAME state.
    // Declining the UAC prompt hands focus back to this window, which fires
    // Activated, which lands here — a notice wiped by that refresh would
    // exist for one frame. A state CHANGE is different evidence and clears it.
    const bool sameState =
        observation.state == self->serviceSetup_.observation.state;
    self->serviceSetup_.observation = std::move(observation);
    if (!sameState) self->serviceSetup_.notice = urnw::ServiceSetup::Notice::None;
    self->ApplyServiceSetup();
  });
}

winrt::fire_and_forget MainWindow::BeginServiceSetupAction() {
  using State = urnw::ServiceSetup::State;
  using Notice = urnw::ServiceSetup::Notice;
  const State state = serviceSetup_.observation.state;
  const bool actionable = state == State::NotInstalled ||
                          state == State::Stopped ||
                          state == State::VersionMismatch;
  if (!actionable || serviceSetup_.busy) co_return;
  serviceSetup_.busy = true;
  serviceSetup_.notice = Notice::None;
  ApplyServiceSetup();
  auto weak = get_weak();
  auto queue = DispatcherQueue();

  co_await winrt::resume_background();
  // ONE UAC prompt, one verb. The wait is generous against the verb's own
  // bounded budgets (10s stop + 10s start, InstallVerb.h) because a wait that
  // expires under a verb still working would report failure over a success.
  auto run = urnw::ServiceSetup::RunElevatedVerb(L"install", 60000);
  urnw::ServiceSetup::Observation observation;
  Notice notice = Notice::None;
  if (run.declined) {
    // The calm case: no error, no drama. The banner stays with one line
    // saying what happened, and clicking again asks again.
    notice = Notice::UacDeclined;
    observation = urnw::ServiceSetup::Classify();
  } else if (!run.launched) {
    notice = Notice::ActionFailed;
    observation = urnw::ServiceSetup::Classify();
  } else if (run.exited && run.exitCode != 0) {
    // The exit code is the verb's ENTIRE interface (InstallVerb.h), and a
    // nonzero one already proved the service will never reach Running — an
    // install that fails fast (StartService refusal, stop-budget miss) exits
    // within seconds, and the 15s Running poll below would only pin the
    // banner on a disabled "Setting up…" while the verdict sits unread.
    notice = Notice::ActionFailed;
    observation = urnw::ServiceSetup::Classify();
    urnw::LogWarn(
        "servicesetup: install exited {} — reporting the failure without "
        "polling for Running",
        run.exitCode);
  } else {
    // Exit 0, or the straggler that outlived the wait: the verb holds (or
    // held) a success verdict, so this poll usually returns on its first
    // classification; the budget covers an SCM still settling.
    observation =
        urnw::ServiceSetup::AwaitState(State::Running, 15000);
    if (observation.state != State::Running) {
      notice = Notice::ActionFailed;
      urnw::LogWarn(
          "servicesetup: install finished (exited={} code={}) but the service "
          "did not reach Running",
          run.exited, run.exitCode);
    } else {
      urnw::LogInfo("servicesetup: the service is installed and running");
    }
  }

  queue.TryEnqueue([weak, observation = std::move(observation), notice]() mutable {
    auto self = weak.get();
    if (!self) return;
    self->serviceSetup_ = {std::move(observation), false, notice};
    self->ApplyServiceSetup();
  });
}

// ---- the update checker (beta spec §5) --------------------------------------

void MainWindow::ApplyUpdateChecker() {
  // Same guard as ApplyServiceSetup: the replay runs in the ctor, and in
  // principle before the pages exist.
  if (connect_) connect_->ApplyUpdateChecker(updateSnapshot_);
  // The sign-in screen's banner, by the same renderer from the same snapshot.
  // This runs for every snapshot, signed in or out; a screen hook would not
  // (LoadCurrentDestination returns while signed out). Collapsed while
  // closed, so the sign-in column keeps no gap for it.
  auto signedOutBar = SignedOutUpdateBar();
  urnw::ConnectPage::RenderUpdateBanner(signedOutBar, updateSnapshot_);
  signedOutBar.Visibility(signedOutBar.IsOpen() ? Visibility::Visible : Visibility::Collapsed);
  if (developer_) developer_->ApplyUpdateCheck(updateSnapshot_);
  if (settings_) settings_->ApplyUpdateCheck(updateSnapshot_);
}

void MainWindow::OnUpdateBannerAction() {
  using Phase = urnw::UpdateChecker::Phase;
  using Failure = urnw::UpdateChecker::Failure;
  switch (updateSnapshot_.phase) {
    case Phase::Available:
    case Phase::Failed:
      // the installer closes the app
      if (!urnw::sidecar::MayQuit(::GetActiveWindow())) return;
      // Download / verify / install, or retry it from scratch — the
      // checker re-runs the whole pipeline rather than resuming a half state.
      // An installer that could not be shown because GitHub could not be
      // asked is asked for again as an installer.
      if (updateSnapshot_.phase == Phase::Failed &&
          updateSnapshot_.failure == Failure::Unconfirmed) {
        urnw::pages::Updates().ShowInstaller();
        break;
      }
      // A Windows that elevates only signed programs gets the installer.
      if (updateSnapshot_.failure == Failure::Unsigned && updateSnapshot_.phase == Phase::Failed)
        urnw::pages::Updates().ShowInstaller();
      else
        urnw::pages::Updates().BeginApply();
      break;
    case Phase::ManualInstall:
      // The installer is already downloaded and checked; the only help left to
      // offer is showing it again, once it is checked again.
      urnw::pages::Updates().RevealInstaller();
      break;
    case Phase::Result:
      // A release that did not install and is still offered: its installer
      // (ConnectPage::ApplyUpdateChecker says so on the button). Otherwise
      // the report, read: it is not shown again.
      if (urnw::UpdateChecker::OffersInstaller(updateSnapshot_))
        urnw::pages::Updates().ShowInstaller();
      else
        urnw::pages::Updates().DismissResult();
      break;
    case Phase::None:
      // The only banner None shows: checks have not worked for 72 hours.
      if (updateSnapshot_.checkStale) urnw::pages::Updates().CheckNow();
      break;
    default:
      break;  // Applying: the button is disabled
  }
}

winrt::fire_and_forget MainWindow::BeginServiceUninstall() {
  using State = urnw::ServiceSetup::State;
  using Notice = urnw::ServiceSetup::Notice;
  const State state = serviceSetup_.observation.state;
  // The row is hidden in these states, but a stale window can still click it.
  if (serviceSetup_.busy || state == State::NotInstalled ||
      state == State::ConsoleMode || state == State::Unknown) {
    co_return;
  }
  serviceSetup_.busy = true;
  serviceSetup_.notice = Notice::None;
  ApplyServiceSetup();
  auto weak = get_weak();
  auto queue = DispatcherQueue();

  co_await winrt::resume_background();
  auto run = urnw::ServiceSetup::RunElevatedVerb(L"uninstall", 30000);
  // Declined is the user changing their mind at the second ask — silence, not
  // an error. Anything else that is not a clean exit 0 gets said out loud,
  // because a "removed" service that is still there teaches distrust.
  const bool failed =
      !run.declined && (!run.launched || !run.exited || run.exitCode != 0);
  urnw::ServiceSetup::Observation observation =
      failed || run.declined
          ? urnw::ServiceSetup::Classify()
          : urnw::ServiceSetup::AwaitState(State::NotInstalled, 5000);
  if (failed) {
    urnw::LogWarn(
        "servicesetup: uninstall failed (launched={} exited={} code={})",
        run.launched, run.exited, run.exitCode);
  }

  queue.TryEnqueue([weak, observation = std::move(observation), failed]() mutable {
    auto self = weak.get();
    if (!self) return;
    self->serviceSetup_ = {std::move(observation), false,
                           urnw::ServiceSetup::Notice::None};
    self->ApplyServiceSetup();
    if (failed && self->settings_) {
      self->settings_->settingsSnackbar().Show(
          Loc("something_went_wrong"),
          Microsoft::UI::Xaml::Controls::InfoBarSeverity::Error);
    }
  });
}

void MainWindow::OnOpenUpgrade(IInspectable const&, RoutedEventArgs const&) {
  // a guest whose payment the server refuses first creates a full account (the
  // plan card's affordance reads "Create an account" for them)
  if (SignsInFirst()) {
    // the plan card's "Create an account": the conversion is all it asked for
    login_->OpenGuestConversion();
    return;
  }
  // a blocked connect (OpenUpgradeForBlockedConnect) is out of data: Pro
  // first, the welcome offer while it can be redeemed (DataPlanAlerts.h, D2);
  // the plan card's and the menus' are a Get Pro
  if (upgradeForBlockedConnect_) {
    OpenOutOfDataUpsell(/*blockedConnect=*/true, /*upsellTap=*/true);
    return;
  }
  ShowUpgradeSheet(URNET_PAYWALL_ENTRY_POINT_GET_PRO, "");
}

void MainWindow::OnCreateAccount(IInspectable const&, RoutedEventArgs const&) {
  login_->OpenGuestConversion();
}

void MainWindow::OnBuyMorePro(IInspectable const&, RoutedEventArgs const&) {
  switch (urnw::substate::BuyProActionFor(balance_.buyPro)) {
    case urnw::substate::BuyProAction::ChangeToYearly:
      ShowPlanChange();
      return;
    case urnw::substate::BuyProAction::Crypto:
      ShowCryptoPayment(URNET_PAYWALL_ENTRY_POINT_GET_PRO);
      return;
    case urnw::substate::BuyProAction::Plans:
      ShowUpgradeSheet(URNET_PAYWALL_ENTRY_POINT_GET_PRO, "");
      return;
    case urnw::substate::BuyProAction::None:
      return;
  }
}

winrt::fire_and_forget MainWindow::ShowPlanChange() {
  if (sheetOpen_) co_return;  // only one ContentDialog can show at a time
  auto self = get_strong();
  self->sheetOpen_ = true;
  auto left = urnw::planchange::Leave::Stay;
  try {
    self->planChangeSheet_ = urnw::PlanChangeSheet::Create(Content().XamlRoot(), Sdk());
    co_await self->planChangeSheet_->Dialog().ShowAsync();
    left = self->planChangeSheet_->Left();
  } catch (...) {
  }
  self->planChangeSheet_.reset();
  self->sheetOpen_ = false;
  // yearly now, or a payment that was sent and not answered, or one that
  // failed: the card and its notices say which
  Balance().Refresh();
  Balance().RefreshSubscriptionState();
  // no monthly card plan to change any more: the plans, as Get Pro opens them
  if (left == urnw::planchange::Leave::OpenPlans) {
    self->ShowUpgradeSheet(URNET_PAYWALL_ENTRY_POINT_GET_PRO, "");
  }
}

// ---- a guest that has paid adds a sign-in (owner, 2026-12-22) ------------------

void MainWindow::OfferGuestSignIn() {
  if (!balance_.subscriptionState.asksGuestSignIn || !Sdk().IsLoggedIn()) return;
  // out of sight: the read on the window's return asks (OnBalanceChanged)
  if (!Visible()) return;
  const auto content = Content();
  if (sheetOpen_ || !pendingPaidRefundCode_.empty() || (onboarding_ && onboarding_->Visible()) ||
      (proCelebration_ && proCelebration_->Active()) || !content || !content.XamlRoot()) {
    // something else holds the window, the payment's own success page
    // included: again in a moment
    if (!guestSignInRetry_) {
      guestSignInRetry_ = DispatcherQueue().CreateTimer();
      guestSignInRetry_.Interval(std::chrono::seconds(1));
      guestSignInRetry_.IsRepeating(false);
      guestSignInRetry_.Tick([weak = get_weak()](auto const&, auto const&) {
        if (auto self = weak.get()) self->OfferGuestSignIn();
      });
    }
    guestSignInRetry_.Stop();
    guestSignInRetry_.Start();
    return;
  }
  ShowGuestSignIn();
}

winrt::fire_and_forget MainWindow::ShowGuestSignIn() {
  if (sheetOpen_) co_return;  // OfferGuestSignIn waits for the window
  auto self = get_strong();
  self->sheetOpen_ = true;
  bool add = false;
  try {
    ContentDialog dialog = urnw::rows::MakeSheet(Content().XamlRoot(), Loc(urnw::substate::kGuestSignInTitle));
    TextBlock body;
    body.Text(Loc(urnw::substate::kGuestSignInBody));
    body.TextWrapping(TextWrapping::Wrap);
    body.MaxWidth(440);
    dialog.Content(body);
    dialog.PrimaryButtonText(Loc(urnw::substate::kGuestSignInTitle));
    dialog.CloseButtonText(Loc(urnw::substate::kGuestSignInPutOff));
    dialog.DefaultButton(ContentDialogButton::Primary);
    winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
        dialog, L"acceptance.guest-paid-sign-in");
    add = co_await dialog.ShowAsync() == ContentDialogResult::Primary;
  } catch (...) {
  }
  self->sheetOpen_ = false;
  // asked for this start, whichever way it closed: the next start asks again
  // until there is a sign-in
  Balance().PutOffGuestSignIn();
  if (add) self->OpenGuestSignIn();
}

winrt::Windows::Foundation::IAsyncOperation<bool> MainWindow::MaySignOut() {
  if (!Balance().AsksBeforeSignOut()) co_return true;
  if (sheetOpen_) co_return false;  // one ContentDialog at a time
  auto self = get_strong();
  self->sheetOpen_ = true;
  ContentDialogResult result = ContentDialogResult::None;
  try {
    ContentDialog dialog = urnw::rows::MakeSheet(Content().XamlRoot(), Loc(urnw::substate::kGuestSignOutTitle));
    TextBlock body;
    body.Text(Loc(urnw::substate::kGuestSignOutBody));
    body.TextWrapping(TextWrapping::Wrap);
    body.MaxWidth(440);
    dialog.Content(body);
    dialog.PrimaryButtonText(Loc(urnw::substate::kGuestSignInTitle));
    dialog.SecondaryButtonText(Loc(urnw::substate::kGuestSignOutAnyway));
    // Escape, or closed any other way: still signed in
    dialog.CloseButtonText(Loc("cancel"));
    dialog.DefaultButton(ContentDialogButton::Primary);
    winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
        dialog, L"acceptance.guest-paid-sign-out");
    result = co_await dialog.ShowAsync();
  } catch (...) {
  }
  self->sheetOpen_ = false;
  if (!Sdk().IsLoggedIn()) co_return false;  // signed out since
  if (result == ContentDialogResult::Primary) self->OpenGuestSignIn();
  co_return result == ContentDialogResult::Secondary;
}

void MainWindow::OpenGuestSignIn() {
  // still a guest: nothing was added yet
  if (balance_.guest) {
    login_->OpenGuestConversion();
    return;
  }
  auto queue = DispatcherQueue();
  Sdk().api().getNetworkUser([queue, weak = get_weak()](std::optional<urnet::GetNetworkUserResult> result,
                                                        std::optional<std::string> err) {
    // a read that failed names no address: the sheet asks for one
    std::optional<urnet::NetworkUser> user;
    if (!err && result && !result->error) user = result->network_user;
    queue.TryEnqueue([weak, user = std::move(user)] {
      auto self = weak.get();
      if (!self || !Sdk().IsLoggedIn()) return;
      self->login_->OpenGuestConversion({}, Balance().GuestSignInCodeUserAuth(user));
    });
  });
}

void MainWindow::DivertGuestToConversion(std::function<void()> checkout) {
  guestUpgrade_.Divert(std::move(checkout));
  login_->OpenGuestConversion([weak = get_weak()](bool done) {
    auto self = weak.get();
    if (!self) return;
    if (done) self->guestUpgrade_.ConversionDone();
    self->guestUpgrade_.ConversionClosed();
    // the balance re-read may already have cleared the guest; else OnBalanceChanged
    self->guestUpgrade_.Poll(self->balance_.guest);
  });
}

void MainWindow::OnOpenRedeem(IInspectable const&, RoutedEventArgs const&) {
  ShowRedeemSheet();
}

void MainWindow::OnOpenDataInfo(IInspectable const&, RoutedEventArgs const&) {
  ShowDataInfoSheet();
}

void MainWindow::OpenUpgradeForBlockedConnect() {
  // ShowUpgradeSheet runs synchronously up to its ShowAsync, so the mark
  // reaches exactly this opening and no later one
  upgradeForBlockedConnect_ = true;
  OnOpenUpgrade(nullptr, nullptr);
  upgradeForBlockedConnect_ = false;
}

// ---- the out-of-data upsell (DataPlanAlerts.h, D2 and D3) -----------------------

bool MainWindow::OutOfDataOfferEligible() const {
  // the store's snapshot, which an issue answered just now is already in
  const urnw::BalanceSnapshot current = Balance().Current();
  const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  return urnw::planalerts::OfferEligible(current.offer.active,
                                         urnw::cryptopay::ParseRfc3339(current.offer.expiresAt), now);
}

void MainWindow::OpenOutOfDataUpsell(bool blockedConnect, bool upsellTap) {
  // a guest whose payment the server refuses first creates a full account, then
  // comes back here
  if (SignsInFirst()) {
    DivertGuestToConversion([weak = get_weak(), blockedConnect, upsellTap] {
      if (auto self = weak.get()) self->OpenOutOfDataUpsell(blockedConnect, upsellTap);
    });
    return;
  }
  // a Pro plan has no Pro to be offered: the sheet as it always opened
  if (balance_.isPro) {
    ShowOutOfDataTrial(blockedConnect);
    return;
  }
  const urnw::BalanceSnapshot current = Balance().Current();
  const bool eligible = OutOfDataOfferEligible();
  switch (urnw::planalerts::OutOfDataRoute(current.offerIssued, eligible, current.offerIssueTried)) {
    case urnw::planalerts::UpsellRoute::IssueOffer:
      // asked for now, and the plans open at once: buying never waits for the
      // server's answer (mmm DESIGNSTYLE "Paying is always easy"), and an offer
      // that lands goes on the plans already showing (Balance().SetOffer)
      IssueOutOfDataOffer();
      OpenOutOfDataTrial(blockedConnect, upsellTap);
      return;
    case urnw::planalerts::UpsellRoute::WelcomeOffer:
      if (upsellTap && Sdk().eventsReady()) {
        Sdk().events().UpsellOutOfDataTapped(urnw::planalerts::kPlanFree, urnw::planalerts::kOfferWelcome);
      }
      urnw::LogInfo("window: out of data -> the welcome offer");
      EnsureOnboarding();
      if (onboarding_) {
        onboarding_->ShowOffer(URNET_PAYWALL_ENTRY_POINT_OUT_OF_DATA, urnw::planalerts::kOfferSurfaceOutOfData);
      }
      return;
    case urnw::planalerts::UpsellRoute::Trial:
      OpenOutOfDataTrial(blockedConnect, upsellTap);
      return;
  }
}

void MainWindow::OpenOutOfDataTrial(bool blockedConnect, bool upsellTap) {
  if (upsellTap && Sdk().eventsReady()) {
    Sdk().events().UpsellOutOfDataTapped(urnw::planalerts::kPlanFree, urnw::planalerts::kOfferTrial);
  }
  urnw::LogInfo("window: out of data -> the trial");
  ShowOutOfDataTrial(blockedConnect);
}

void MainWindow::ShowOutOfDataTrial(bool blockedConnect) {
  // ShowUpgradeSheet reads the blocked connect's mark before its first
  // suspension, so it reaches exactly this opening
  const bool marked = upgradeForBlockedConnect_;
  upgradeForBlockedConnect_ = blockedConnect;
  ShowUpgradeSheet(URNET_PAYWALL_ENTRY_POINT_OUT_OF_DATA, "");
  upgradeForBlockedConnect_ = marked;
}

void MainWindow::IssueOutOfDataOffer() {
  if (outOfDataIssuing_ || !Sdk().IsLoggedIn()) return;
  outOfDataIssuing_ = true;
  // asked once a session, answered or not: a failure is the trial (D2)
  Balance().NoteOfferIssueTried();
  urnw::LogInfo("window: out of data -> issuing the welcome offer");
  urnet::OnboardingOfferIssueArgs args;
  args.surface = urnw::planalerts::kOfferSurfaceOutOfData;
  auto queue = DispatcherQueue();
  Sdk().api().onboardingOfferIssue(
      args, [queue, weak = get_weak()](std::optional<urnet::OnboardingOfferIssueResult> result,
                                       std::optional<std::string> err) {
        // the sdk's callback thread: only marshal
        queue.TryEnqueue([weak, result = std::move(result), err = std::move(err)] {
          auto self = weak.get();
          if (!self) return;
          self->outOfDataIssuing_ = false;
          if (err) {
            urnw::LogWarn("window: the out-of-data offer issue failed: {}", *err);
          } else if (result && result->error) {
            // an older server's "Unknown surface", or a holdout's refusal
            urnw::LogInfo("window: the out-of-data offer issue was refused: {}", result->error->message);
          }
          // the store publishes it to every plan surface, this window and an
          // open upgrade sheet included
          if (result && result->offer) Balance().SetOffer(*result->offer);
          // the banner's shown event, with what it offers now
          self->ObserveOutOfDataUpsell();
        });
      });
}

void MainWindow::ObserveOutOfDataUpsell() {
  // a free plan out of balance (the gate never holds Pro), or a paying
  // account at its data limit
  const bool free = outOfBalance();
  const bool pro = !free && dataLimit_;
  if (!free && !pro) {
    outOfDataUpsellShown_ = false;
    return;
  }
  if (outOfDataUpsellShown_ || !Visible()) return;
  if (pro) {
    outOfDataUpsellShown_ = true;
    if (Sdk().eventsReady()) {
      Sdk().events().UpsellOutOfDataShown(urnw::planalerts::kPlanPro, urnw::planalerts::kOfferData);
    }
    return;
  }
  // D2: a network never issued the welcome offer is issued it at this moment;
  // the shown event follows the answer, with what the banner offers then
  const urnw::BalanceSnapshot current = Balance().Current();
  if (!current.loaded || balance_.guest) return;
  const bool eligible = OutOfDataOfferEligible();
  const urnw::planalerts::UpsellRoute route =
      urnw::planalerts::OutOfDataRoute(current.offerIssued, eligible, current.offerIssueTried);
  if (route == urnw::planalerts::UpsellRoute::IssueOffer) {
    IssueOutOfDataOffer();
    return;
  }
  if (outOfDataIssuing_) return;
  outOfDataUpsellShown_ = true;
  if (Sdk().eventsReady()) {
    Sdk().events().UpsellOutOfDataShown(urnw::planalerts::kPlanFree, urnw::planalerts::FreeOfferProp(eligible));
  }
}

void MainWindow::BuyData() {
  const bool tunnelUp = connect_ && connect_->TunnelHoldsTraffic();
  if (!urnw::planalerts::BuyDataDisconnectsFirst(tunnelUp)) {
    OpenBuyData();
    return;
  }
  // at the data limit the tunnel holds all traffic: the page could not load
  urnw::LogInfo("window: Buy data -> disconnecting first so the page can load");
  auto bar = BuyDataNotice();
  bar.Message(Loc("out_of_data_buy_data_disconnect_note"));
  bar.Visibility(Visibility::Visible);
  bar.IsOpen(true);
  Sdk().Disconnect();
  buyDataWaitedMillis_ = 0;
  if (!buyDataTimer_) {
    buyDataTimer_ = DispatcherQueue().CreateTimer();
    buyDataTimer_.Interval(std::chrono::milliseconds(urnw::planalerts::kBuyDataPollMillis));
    buyDataTimer_.IsRepeating(true);
    buyDataTimer_.Tick([weak = get_weak()](auto const&, auto const&) {
      auto self = weak.get();
      if (!self) return;
      self->buyDataWaitedMillis_ += urnw::planalerts::kBuyDataPollMillis;
      const bool up = self->connect_ && self->connect_->TunnelHoldsTraffic();
      if (!urnw::planalerts::BuyDataOpensNow(up, self->buyDataWaitedMillis_)) return;
      self->buyDataTimer_.Stop();
      if (up) urnw::LogWarn("window: Buy data -> the disconnect did not settle; opening the page anyway");
      self->OpenBuyData();
      // the limit's banner ended meanwhile: so does its note
      if (!urnw::planalerts::BannerOffersData(self->dataLimit_)) self->BuyDataNotice().IsOpen(false);
    });
  }
  buyDataTimer_.Start();
}

winrt::fire_and_forget MainWindow::OpenBuyData() {
  auto self = get_strong();  // keep the window alive across the launch
  bool launched = false;
  try {
    launched = co_await winrt::Windows::System::Launcher::LaunchUriAsync(
        winrt::Windows::Foundation::Uri(winrt::hstring{urnw::planalerts::kBuyDataUrl}));
  } catch (...) {
    launched = false;
  }
  if (!launched) urnw::LogWarn("window: Buy data did not open the browser");
}

// ---- the data and plan alerts' notices (DataPlanAlerts.h, D4) -------------------

void MainWindow::ApplyDataPlanNotices() {
  const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
  // low data on a free plan, unless it was closed today (a UTC day)
  {
    auto bar = DataLowNotice();
    const bool low = urnw::planalerts::DataLow(balance_.loaded, balance_.isPro, balance_.startBalanceByteCount,
                                               balance_.availableByteCount);
    if (!low || urnw::App().DataLowNoticeClosedToday()) {
      bar.IsOpen(false);
      // a closed InfoBar still measures its margin: no gap in the connect column
      bar.Visibility(Visibility::Collapsed);
    } else {
      bar.Title(Loc("data_low_title"));
      bar.Message(hstring{urnw::DataLowBodyText(balance_)});
      bar.Visibility(Visibility::Visible);
      bar.IsOpen(true);
      // alert.data_low.shown once a UTC day, for the notice in sight (P14)
      if (Visible() && Sdk().eventsReady() && urnw::App().CountDataLowShown()) {
        Sdk().events().DataLowAlertShown();
      }
    }
  }
  // a year of Pro that ends without renewing, from 14 days before its end (a
  // coin's year not before its paid term ends), unless it was closed today.
  // One renewal notice per screen (P15): the crypto year's own is on Account's
  // plan pane, never here on Connect, so it holds nothing back.
  {
    auto bar = ProEndingNotice();
    const std::optional<int64_t> end = urnw::ProEndingEnd(balance_, now);
    const bool due = urnw::ProEndingDueAt(balance_, now);
    if (!urnw::planalerts::ProEndingShows(due, urnw::App().ProEndingNoticeClosedDay(),
                                          urnw::planalerts::UtcDay(now))) {
      bar.IsOpen(false);
      bar.Visibility(Visibility::Collapsed);
    } else {
      bar.Title(hstring{urnw::ProEndingTitleText(*end)});
      bar.Message(Loc("pro_ending_body"));
      bar.Visibility(Visibility::Visible);
      bar.IsOpen(true);
      // alert.pro_ending.shown once a UTC day, for the notice in sight (P14)
      if (Visible() && Sdk().eventsReady() && urnw::App().CountProEndingShown()) {
        Sdk().events().ProEndingAlertShown();
      }
    }
  }
}

void MainWindow::OnRetryReferralTotals(IInspectable const&, RoutedEventArgs const&) {
  // the rows' Try again: the sdk's controller reads again, loading meanwhile
  Balance().RetryReferral();
}

void MainWindow::OnRetryPlan(IInspectable const&, RoutedEventArgs const&) {
  // the background poll retries too; this reads the balance now
  Balance().Refresh();
}

winrt::fire_and_forget MainWindow::ShowUpgradeSheet(std::string entryPoint, std::string feature) {
  // A guest pays first and adds a sign-in after (OfferGuestSignIn), once its
  // server takes the payment. Until then it adds the sign-in first (every
  // entry point lands here or checks first)
  if (SignsInFirst()) {
    DivertGuestToConversion([weak = get_weak(), entryPoint, feature] {
      if (auto self = weak.get()) self->ShowUpgradeSheet(entryPoint, feature);
    });
    co_return;
  }
  if (sheetOpen_) co_return;  // only one ContentDialog can show at a time
  auto self = get_strong();
  self->sheetOpen_ = true;
  bool guestSignInRequired = false;
  try {
    // a blocked connect's sheet says when the free data refreshes
    const bool freeRefresh =
        urnw::datainfo::UpgradeShowsFreeRefresh(upgradeForBlockedConnect_, balance_.isPro);
    self->upgradeSheet_ = urnw::UpgradeSheet::Create(Content().XamlRoot(), Sdk(), Balance(),
                                                     urnw::pages::CryptoInvoice(), freeRefresh);
    // the paywall impression, once for this opening
    if (Sdk().eventsReady()) Sdk().events().PaywallShown(entryPoint, feature, self->balance_.offer.active);
    co_await self->upgradeSheet_->Dialog().ShowAsync();
    guestSignInRequired = self->upgradeSheet_->GuestSignInRequired();
  } catch (...) {
  }
  self->upgradeSheet_.reset();
  self->sheetOpen_ = false;
  // a Pro celebration held while the sheet showed a refund code plays now
  self->ReleaseProCelebration();
  // the server refused the checkout for a guest network the balance had not
  // reported yet: the conversion, then the upgrade once it is done
  if (guestSignInRequired) {
    self->DivertGuestToConversion([weak = self->get_weak(), entryPoint, feature] {
      if (auto self = weak.get()) self->ShowUpgradeSheet(entryPoint, feature);
    });
  }
}

winrt::fire_and_forget MainWindow::ShowDataInfoSheet() {
  if (sheetOpen_) co_return;  // only one ContentDialog can show at a time
  auto self = get_strong();
  self->sheetOpen_ = true;
  try {
    self->dataInfoSheet_ = urnw::DataInfoSheet::Create(Content().XamlRoot(), balance_,
                                                       urnw::App().sidecarHost().compute());
    co_await self->dataInfoSheet_->Dialog().ShowAsync();
  } catch (...) {
  }
  const bool asksForCompute = self->dataInfoSheet_ && self->dataInfoSheet_->asksForCompute();
  self->dataInfoSheet_.reset();
  self->sheetOpen_ = false;
  if (!asksForCompute) co_return;
  // back from the page, the sheet is up again as it was
  self->OpenComputeBalance([weak = get_weak()] {
    if (auto self = weak.get()) self->ShowDataInfoSheet();
  });
}

winrt::fire_and_forget MainWindow::ShowRedeemSheet() {
  if (sheetOpen_) co_return;
  auto self = get_strong();
  self->sheetOpen_ = true;
  try {
    auto weak = get_weak();
    self->redeemSheet_ = urnw::RedeemCodeSheet::Create(
        Content().XamlRoot(), Sdk(), [weak](bool /*credited*/) {
          // Redeemed now or earlier, what the code added is on the network: a
          // data code's data, or a gift code's year of Pro, which the redeem
          // grants before it answers. Read the balance once (a free plan flips
          // to Pro on that read, as after a checkout) and refresh the
          // redeemed-codes list. Never the Pro confirmation poll: there is no
          // payment to wait for, and it spins the plan ring and holds back the
          // balance notice for 2 minutes.
          urnw::App().balance().Refresh();
          if (auto self = weak.get()) self->account().LoadBalanceCodes();
        });
    co_await self->redeemSheet_->Dialog().ShowAsync();
  } catch (...) {
  }
  self->redeemSheet_.reset();
  self->sheetOpen_ = false;
}

// ---- the crash reports' question (CrashReports.h) --------------------------------

void MainWindow::OfferCrashQuestion() {
  if (previewUi_) return;
  urnw::CrashReportPrompt* const reports = urnw::App().crashReports();
  const bool asks = reports && reports->Asks();
  if (crashQuestion_) {
    // the network space it was asked for went, and the controller with it
    if (!asks) {
      crashQuestionWithdrawn_ = true;
      crashQuestion_.Hide();
    }
    return;
  }
  // out of sight: the window's return asks (AppController::ObserveCrashQuestion)
  if (!asks || !Visible()) return;
  const auto content = Content();
  if (sheetOpen_ || (onboarding_ && onboarding_->Visible()) ||
      (proCelebration_ && proCelebration_->Active()) || !content || !content.XamlRoot()) {
    if (!crashQuestionRetry_) {
      crashQuestionRetry_ = DispatcherQueue().CreateTimer();
      crashQuestionRetry_.Interval(std::chrono::seconds(1));
      crashQuestionRetry_.IsRepeating(false);
      crashQuestionRetry_.Tick([weak = get_weak()](auto const&, auto const&) {
        if (auto self = weak.get()) self->OfferCrashQuestion();
      });
    }
    crashQuestionRetry_.Stop();
    crashQuestionRetry_.Start();
    return;
  }
  ShowCrashQuestion();
}

winrt::fire_and_forget MainWindow::ShowCrashQuestion() {
  if (sheetOpen_) co_return;  // only one ContentDialog can show at a time
  auto self = get_strong();
  self->sheetOpen_ = true;
  bool opened = false;
  bool send = false;
  try {
    const winrt::hstring question = Loc("crash_report_prompt");
    ContentDialog dialog = urnw::rows::MakeSheet(Content().XamlRoot(), winrt::hstring{});
    // the question is the dialog's only text, so it has no title to leave room for
    dialog.Title(nullptr);
    TextBlock body;
    body.Text(question);
    body.TextWrapping(TextWrapping::Wrap);
    body.MaxWidth(440);
    dialog.Content(body);
    dialog.PrimaryButtonText(Loc("send"));
    dialog.CloseButtonText(Loc("dont_send"));
    // Accented as the dialog's one step, but not what Enter presses: it comes up
    // by itself, over whatever the user was typing, and only Send may send.
    if (auto style = Application::Current()
                         .Resources()
                         .TryLookup(winrt::box_value(L"AccentButtonStyle"))
                         .try_as<winrt::Microsoft::UI::Xaml::Style>()) {
      dialog.PrimaryButtonStyle(style);
    }
    winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(dialog, question);
    winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
        dialog, L"acceptance.crash-reports.question");
    dialog.Opened([&opened](auto const&, auto const&) { opened = true; });
    self->crashQuestion_ = dialog;
    self->crashQuestionWithdrawn_ = false;
    send = co_await dialog.ShowAsync() == ContentDialogResult::Primary;
  } catch (...) {
  }
  self->crashQuestion_ = nullptr;
  self->sheetOpen_ = false;
  // a dialog that never opened asked nobody, and one the app took away was not
  // answered: the reports stay
  urnw::CrashReportPrompt* const reports = urnw::App().crashReports();
  if (!opened || self->crashQuestionWithdrawn_ || !reports) co_return;
  if (send) {
    reports->Send();
  } else {
    reports->DontSend();
  }
}

// ---- the in-app re-engagement's welcome back (WelcomeBackSheet.h) ----------------

bool MainWindow::OfferWelcomeBack() {
  // the shell with no session: there is nobody to welcome back
  if (previewUi_) return true;
  if (!Sdk().IsLoggedIn()) return false;
  const auto content = Content();
  if (!content || !content.XamlRoot()) return false;  // not laid out yet
  const std::shared_ptr<urnw::ReengageInApp> reengage = Sdk().Reengage();
  if (!reengage) return false;
  // Never over another sheet: the person is busy with it, and the sdk has
  // recorded nothing, so the next start asks again.
  if (sheetOpen_) {
    urnw::LogInfo("reengage: another sheet is open at this start: no welcome back now");
    return true;
  }
  const std::optional<urnet::ReengageWelcomeBack> welcomeBack = reengage->GetWelcomeBack();
  if (welcomeBack) ShowWelcomeBackSheet(*welcomeBack);
  // a start the welcome back did not take may show the product-updates prompt
  if (!welcomeBack) OfferProductUpdatesPrompt();
  return true;
}

winrt::fire_and_forget MainWindow::ShowWelcomeBackSheet(urnet::ReengageWelcomeBack welcomeBack) {
  if (sheetOpen_) co_return;  // only one ContentDialog can show at a time
  auto self = get_strong();
  self->sheetOpen_ = true;
  // This start's re-engagement sheet: the product-updates prompt waits for the
  // next. Set as it goes up, before a hide to the tray resets it, since the
  // close that hide causes is settled only after the reset.
  self->welcomeBackShown_ = true;
  auto outcome = urnw::WelcomeBackSheet::Outcome::None;
  try {
    self->welcomeBackSheet_ =
        urnw::WelcomeBackSheet::Create(Content().XamlRoot(), Sdk().Reengage(), welcomeBack);
    const ContentDialogResult result = co_await self->welcomeBackSheet_->Dialog().ShowAsync();
    outcome = self->welcomeBackSheet_->Settle(result);
  } catch (...) {
  }
  self->welcomeBackSheet_.reset();
  self->sheetOpen_ = false;
  switch (outcome) {
    case urnw::WelcomeBackSheet::Outcome::Connect:
      // The app's one-tap connect, as the Connect button's: the selection, or
      // best available with none, through the start-connect gate every connect
      // passes (BalanceGate.h); the tap shows as connecting at once (TapHold.h).
      // A connect only: nothing here disconnects.
      self->SelectDestination(L"connect");
      Sdk().ConnectSelected();
      break;
    case urnw::WelcomeBackSheet::Outcome::Feedback:
      // Something else: the feedback form, for the rest of the answer
      self->SelectDestination(L"support");
      break;
    case urnw::WelcomeBackSheet::Outcome::None:
    case urnw::WelcomeBackSheet::Outcome::Dismissed:
      break;
  }
}

// ---- the offer to connect automatically (ReengageInApp.h) ------------------------

void MainWindow::OfferAutoConnect() {
  if (autoConnectAsked_ || previewUi_ || !Sdk().IsLoggedIn()) return;
  const auto content = Content();
  // something else holds the window: the next stats push asks
  if (sheetOpen_ || (onboarding_ && onboarding_->Visible()) ||
      (proCelebration_ && proCelebration_->Active()) || !content || !content.XamlRoot()) {
    return;
  }
  const std::shared_ptr<urnw::ReengageInApp> reengage = Sdk().Reengage();
  if (!reengage) return;
  autoConnectAsked_ = true;
  const bool alreadyOn = urnw::LaunchAtStartupEnabled() && urnw::pages::ConnectsOnLaunch();
  if (reengage->ShouldOfferAutoConnect(/*available=*/true, alreadyOn)) ShowAutoConnectOffer();
}

winrt::fire_and_forget MainWindow::ShowAutoConnectOffer() {
  if (sheetOpen_) co_return;  // only one ContentDialog can show at a time
  auto self = get_strong();
  self->sheetOpen_ = true;
  const std::shared_ptr<urnw::ReengageInApp> reengage = Sdk().Reengage();
  bool opened = false;
  bool turnOn = false;
  try {
    ContentDialog dialog =
        urnw::rows::MakeSheet(Content().XamlRoot(), Loc("reengage_auto_connect_title"));
    TextBlock body;
    // the text of the platforms whose Turn on is these two switches
    body.Text(Loc("reengage_auto_connect_linux"));
    body.TextWrapping(TextWrapping::Wrap);
    body.MaxWidth(440);
    dialog.Content(body);
    dialog.PrimaryButtonText(Loc("reengage_auto_connect_turn_on"));
    dialog.CloseButtonText(Loc("not_now"));
    // Accented as the dialog's one step, but not what Enter presses: it comes up
    // by itself, over whatever the user was typing or pressing.
    if (auto style = Application::Current()
                         .Resources()
                         .TryLookup(winrt::box_value(L"AccentButtonStyle"))
                         .try_as<winrt::Microsoft::UI::Xaml::Style>()) {
      dialog.PrimaryButtonStyle(style);
    }
    winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
        dialog, L"acceptance.reengage.auto-connect");
    dialog.Opened([&opened, reengage](auto const&, auto const&) {
      if (opened) return;
      opened = true;
      if (reengage) reengage->AutoConnectOfferShown();
    });
    turnOn = co_await dialog.ShowAsync() == ContentDialogResult::Primary;
  } catch (...) {
  }
  self->sheetOpen_ = false;
  if (!opened) co_return;  // it never showed: a later connection asks again
  if (!turnOn) {
    if (reengage) reengage->AutoConnectOfferDismissed();
    co_return;
  }
  if (reengage) reengage->AutoConnectOfferAccepted();
  if (self->settings_) self->settings_->TurnOnAutoConnect();
}

// ---- the product-updates email opt-in's prompt (ProductUpdatesPromptSheet.h) ----

void MainWindow::OfferProductUpdatesPrompt() {
  // the shell with no session: there is no account to point to
  if (previewUi_ || !Sdk().IsLoggedIn()) return;
  // One re-engagement sheet per start, never over another sheet, one read at
  // a time. Nothing is recorded, so a later start or return asks again.
  if (welcomeBackShown_ || sheetOpen_ || productUpdatesPromptAsking_) return;
  const std::shared_ptr<urnw::ReengageInApp> reengage = Sdk().Reengage();
  // from this device alone: the preferences are read only when it may be due
  if (!reengage || !reengage->ProductUpdatesPromptDue()) return;
  productUpdatesPromptAsking_ = true;
  auto queue = DispatcherQueue();
  Sdk().api().accountPreferencesGet(
      [queue, weak = get_weak()](std::optional<urnet::AccountPreferencesGetResult> result,
                                 std::optional<std::string> err) {
        // a read that failed shows nothing: a later start asks again
        std::optional<urnet::ProductUpdatesView> view;
        if (result && !err) {
          try {
            view = urnet::newProductUpdatesView(result);
          } catch (const std::exception& e) {
            urnw::LogWarn("product updates: the prompt's preferences did not read: {}", e.what());
          }
        } else {
          urnw::LogWarn("product updates: the prompt's preferences read failed: {}",
                        err ? *err : std::string("no result"));
        }
        queue.TryEnqueue([weak, view] {
          auto self = weak.get();
          if (!self) return;
          self->productUpdatesPromptAsking_ = false;
          if (!view || !Sdk().IsLoggedIn()) return;
          const std::shared_ptr<urnw::ReengageInApp> reengage = Sdk().Reengage();
          // A network that signs in with an email, or has an address on file,
          // is settled by the sdk for good.
          if (!reengage || !reengage->ShouldShowProductUpdatesPrompt(view->PromptEligible)) return;
          if (self->sheetOpen_ || self->welcomeBackShown_) {
            urnw::LogInfo("product updates: another sheet is open: no prompt now");
            return;
          }
          self->ShowProductUpdatesPrompt();
        });
      });
}

winrt::fire_and_forget MainWindow::ShowProductUpdatesPrompt() {
  if (sheetOpen_) co_return;  // only one ContentDialog can show at a time
  auto self = get_strong();
  self->sheetOpen_ = true;
  auto outcome = urnw::ProductUpdatesPromptSheet::Outcome::None;
  try {
    self->productUpdatesPromptSheet_ =
        urnw::ProductUpdatesPromptSheet::Create(Content().XamlRoot(), Sdk().Reengage());
    const ContentDialogResult result =
        co_await self->productUpdatesPromptSheet_->Dialog().ShowAsync();
    outcome = self->productUpdatesPromptSheet_->Settle(result);
  } catch (...) {
  }
  self->productUpdatesPromptSheet_.reset();
  self->sheetOpen_ = false;
  if (outcome == urnw::ProductUpdatesPromptSheet::Outcome::OpenSettings) {
    self->OpenProductUpdatesSettings();
  }
}

void MainWindow::OpenProductUpdatesSettings() {
  // a tick turned on during this visit is the prompt's, and the row comes
  // into view once the preferences are read
  settings_->BeginProductUpdatesPromptVisit();
  if (currentTag_ != L"settings") {
    SelectDestination(L"settings");  // the SelectionChanged relay shows and loads it
    return;
  }
  // already on Settings: no selection change to show it or read the row
  if (LicensesView().Visibility() == Visibility::Visible) CloseLicenses();
  settings_->RefreshProductUpdates();
}

// ---- state relay ---------------------------------------------------------

void MainWindow::OnAuthStateChanged(urnw::AuthState state, std::string const& error) {
  ApplyAuthState(state, error);
}

void MainWindow::ApplyAuthState(urnw::AuthState state, std::string const& error) {
  const bool loggedIn = (state == urnw::AuthState::LoggedIn);
  // the account's sign-in page stands in its place while the device stays signed in
  const bool wasVisible = HomeNav().Visibility() == Visibility::Visible || accountSignInOpen_;
  if (!loggedIn) CloseAccountSignIn(false);
  // --preview-ui pins the home view; every other branch below still keys off
  // the real auth state, because preview never logs in.
  const bool showHome = loggedIn || previewUi_;
  HomeNav().Visibility(showHome && !accountSignInOpen_ ? Visibility::Visible : Visibility::Collapsed);
  ApplyDeletedNetwork(!showHome);
  ApplyLoginRoot();
  if (!error.empty()) {
    // surface the error on the sign-in step the user is looking at (raw: the
    // page maps the machine tokens it knows to their friendly copy)
    login_->ShowErrorOnCurrentStep(error);
    // and a sign-in the client limit refused offers its device list
    OfferSignInManageDevices(error);
  }
  // The device list's account is gone: the sign-in it was opened for went
  // through, or the account it lists signed out.
  if (manageDevicesSheet_ &&
      (manageDevicesSheet_->ForSignIn() ? loggedIn : state == urnw::AuthState::LoggedOut)) {
    manageDevicesSheet_->Dismiss();
  }
  // a sign-in landed: URnetwork was reached, so its can't-reach prompt is over
  if (loggedIn && !identityLoggedIn_) RegionPromptBar().IsOpen(false);
  // The network name behind the idle "{name} is ready to connect" copy. Read
  // from the stored jwt once per auth change (ParsedJwt re-parses on every
  // call, and the status line is rewritten on every stats push).
  identityLoggedIn_ = loggedIn;
  identityShown_ = showHome;
  identityNetworkName_.clear();
  identityJwtGuest_ = false;
  identityPro_ = false;
  if (loggedIn) {
    if (auto jwt = Sdk().ParsedJwt()) {
      // The jwt's name is an external string (measured live: mark-stack zalgo
      // the chrome font cannot shape), so it is filtered HERE, at the one
      // read - ApplyNetworkIdentity feeds SetNetworkIdentity, the status strip
      // and the avatar menu from these members, so every surface gets the
      // filtered text.
      identityNetworkName_ = urnw::kit::SanitizeExternalDisplayText(jwt->NetworkName);
      identityJwtGuest_ = jwt->GuestMode;
      identityPro_ = jwt->Pro;
    }
  }
  ApplyNetworkIdentity();
  if (loggedIn && !wasVisible) {
    // the drawer just appeared: refresh its state and play the entrance
    connect_->ResyncDrawer();
    if (ConnectView().Visibility() == Visibility::Visible) connect_->AnimateDrawerIn();
    // Whatever destination is still selected from the PREVIOUS session is now
    // showing that session's data against this one's token. Re-read it.
    LoadCurrentDestination();
    // a network this sign-in just created gets the onboarding flow; an
    // existing account signing in never does
    if (login_->ConsumeNewNetwork()) ShowOnboarding();
  }
  if (!loggedIn) guestUpgrade_.Clear();  // a purchase does not outlive its session
  // nor a Pro celebration held for its refund code, nor its success sheet
  // still to open
  if (!loggedIn) {
    proCelebrationHold_.Drop();
    pendingPaidRefundCode_.clear();
    pendingPaidInvoice_ = urnw::cryptopay::CryptoInvoiceView{};
  }
  // nor what it had typed into a dialog
  if (!loggedIn) urnw::dismiss::ForgetDrafts();
  // nor what was said of its password
  if (!loggedIn) SetSignUpPasswordRetired(false);
  if (!loggedIn && wasVisible) {
    // signed out: the flow starts over
    HideOnboarding();
    login_->ResetToInitialStep();
    // ...and every page drops the account it was describing. Without this the
    // next sign-in inherits the previous network's name, auth and referral
    // state - which for delete-account and password-reset are acts on the
    // WRONG account, not merely stale text.
    settings_->ResetForSignOut();
    account_->ResetForSignOut();
    referrals_->ResetForSignOut();
    wallet_->ResetForSignOut();
    if (referralsOpen_) CloseReferrals();
    // the departed account's sessions and their controller go
    sessions_->ResetForSignOut();
    if (sessionsOpen_) CloseSessions();
    // ...and its API keys, with a create sheet still up and the key on it
    apiKeys_->ResetForSignOut();
    if (apiKeysOpen_) CloseApiKeys();
  }
  // The sign-in page, after a sign-out that the person didn't ask for here, says why once
  // (AuthLogoutNotice.h), whenever the page shows, after the reset above, so a window shown
  // or opened later still says it. Signed in, the page's notice goes.
  if (showHome) {
    login_->HideSignedOutNotice();
  } else {
    settings_->CloseDeleteSheet();
    ApplySignedOutNotice();
  }
  // a new account whose recovery phrase was never confirmed: Show recovery
  // phrase while it is the one signed in (owner decision 10)
  ApplyPhraseUnconfirmedNotice();
}

// ---- a recovery phrase never confirmed as saved (NewAccountSignIn.h) ----------

void MainWindow::ApplyPhraseUnconfirmedNotice() {
  auto bar = PhraseUnconfirmedNotice();
  if (!Sdk().RecoveryPhraseUnconfirmed()) {
    phraseNoticeLine_ = hstring();
    bar.IsOpen(false);
    // a closed InfoBar still measures its margin: no gap in the connect column
    bar.Visibility(Visibility::Collapsed);
    return;
  }
  bar.Message(phraseNoticeLine_.empty() ? Loc(urnw::newaccount::kPhraseUnconfirmedKey)
                                        : phraseNoticeLine_);
  phraseShowButton_.Content(winrt::box_value(Loc(urnw::newaccount::kShowPhraseKey)));
  phraseShowButton_.IsEnabled(!regeneratingPhrase_ && !phraseRereading_);
  bar.Visibility(Visibility::Visible);
  bar.IsOpen(true);
}

winrt::fire_and_forget MainWindow::ShowRecoveryPhrase() {
  if (sheetOpen_) co_return;  // only one ContentDialog can show at a time
  if (regeneratingPhrase_) co_return;
  auto strong = get_strong();
  auto weak = get_weak();
  // The warning first, in ConfirmResetExtenders' shape: a new phrase ends the
  // old one, and Cancel is the default so Enter makes nothing.
  sheetOpen_ = true;
  bool confirmed = false;
  try {
    auto dialog = urnw::rows::MakeSheet(Content().XamlRoot(), Loc(urnw::newaccount::kShowPhraseKey));
    dialog.PrimaryButtonText(Loc(urnw::newaccount::kShowPhraseKey));
    dialog.CloseButtonText(Loc("cancel"));
    dialog.DefaultButton(ContentDialogButton::Close);
    TextBlock body;
    body.Text(Loc(urnw::newaccount::kShowPhraseWarningKey));
    body.FontSize(14);
    body.TextWrapping(TextWrapping::Wrap);
    body.MinWidth(320);
    dialog.Content(body);
    confirmed = co_await dialog.ShowAsync() == ContentDialogResult::Primary;
  } catch (...) {
  }
  sheetOpen_ = false;
  if (!confirmed) co_return;
  regeneratingPhrase_ = true;
  phraseNoticeLine_ = hstring();
  ApplyPhraseUnconfirmedNotice();
  auto queue = DispatcherQueue();
  // a keyed call: no app timer cuts it, and leaving the screen does not
  // cancel it (owner decision 8)
  Sdk().RegenerateSeedphrase([queue, weak, asked = Sdk().SignedInNetworkId()](
                                 std::string phrase, urnw::apierror::ApiFailure failure) {
    // `mutable`: the phrase is wiped where it is not handed on
    queue.TryEnqueue([weak, asked, phrase = std::move(phrase), failure]() mutable {
      auto self = weak.get();
      if (!self) {
        phrase.assign(phrase.size(), '\0');
        return;
      }
      if (phrase.empty()) {
        self->regeneratingPhrase_ = false;
        // by the sdk's kind, never the call's text: an unknown outcome may
        // have ended the old phrase, so a new one is offered again, once the
        // account was read again (NewAccountSignIn.h)
        self->phraseNoticeLine_ = Loc(urnw::newaccount::RegenerateLineKey(failure.kind));
        if (urnw::newaccount::RereadBeforeOfferingAgain(failure.kind)) self->RereadAccountForPhrase();
        self->ApplyPhraseUnconfirmedNotice();
        return;
      }
      self->newPhrase_ = std::move(phrase);
      self->newPhraseNetworkId_ = asked;
      self->ShowPendingNewPhrase();
    });
  });
}

void MainWindow::RereadAccountForPhrase() {
  if (!Sdk().apiReady()) return;
  phraseRereading_ = true;
  auto queue = DispatcherQueue();
  auto weak = get_weak();
  Sdk().api().getNetworkUser([queue, weak](std::optional<urnet::GetNetworkUserResult>,
                                           std::optional<std::string>) {
    queue.TryEnqueue([weak] {
      auto self = weak.get();
      if (!self) return;
      // Show recovery phrase again, whatever the read found: the account
      // as it stands, and the settings page's sign-in methods, are read
      self->phraseRereading_ = false;
      self->ApplyPhraseUnconfirmedNotice();
    });
  });
}

void MainWindow::ShowPendingNewPhrase() {
  if (newPhrase_.empty()) return;
  if (!urnw::newaccount::ShowsNewPhrase(newPhraseNetworkId_, Sdk().LastSignInNetworkId())) {
    EndNewPhrase();
    return;
  }
  const auto content = Content();
  if (sheetOpen_ || !content || !content.XamlRoot()) {
    RetryNewPhrase();
    return;
  }
  ShowRegeneratedPhrase();
}

void MainWindow::RetryNewPhrase() {
  if (!newPhraseRetry_) {
    newPhraseRetry_ = DispatcherQueue().CreateTimer();
    newPhraseRetry_.Interval(std::chrono::seconds(1));
    newPhraseRetry_.IsRepeating(false);
    newPhraseRetry_.Tick([weak = get_weak()](auto const&, auto const&) {
      if (auto self = weak.get()) self->ShowPendingNewPhrase();
    });
  }
  newPhraseRetry_.Stop();
  newPhraseRetry_.Start();
}

void MainWindow::EndNewPhrase() {
  newPhrase_.assign(newPhrase_.size(), '\0');
  newPhrase_.clear();
  newPhraseNetworkId_.clear();
  regeneratingPhrase_ = false;
  ApplyPhraseUnconfirmedNotice();
}

winrt::fire_and_forget MainWindow::ShowRegeneratedPhrase() {
  if (sheetOpen_) co_return;  // ShowPendingNewPhrase waits for the window
  auto strong = get_strong();
  sheetOpen_ = true;
  // shared, not a captured local: the confirm runs while this frame waits in
  // ShowAsync (LoginPage::ShowSeedphraseSheet)
  auto confirmed = std::make_shared<bool>(false);
  try {
    auto sheet = urnw::SeedphraseDisplaySheet::Create(
        Content().XamlRoot(), newPhrase_, [] {},
        [confirmed] {
          *confirmed = true;
          // saved: its mark goes (owner decision 10)
          Sdk().ConfirmRegeneratedPhrase();
        });
    co_await sheet->Dialog().ShowAsync();
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("recovery phrase sheet: {} (0x{:08x})", urnw::Narrow(std::wstring{e.message()}),
                   static_cast<uint32_t>(e.code()));
  } catch (std::exception const& e) {
    urnw::LogError("recovery phrase sheet: {}", e.what());
  }
  sheetOpen_ = false;
  // a sheet that didn't open, or went away unconfirmed: its phrase is the live
  // one, unsaved
  if (*confirmed) {
    EndNewPhrase();
  } else {
    RetryNewPhrase();
  }
}

// The identity ApplyAuthState read, onto Connect, the status strip, the
// account menu and the Account plan pane. Guest is the claim OR the balance's
// guest (the server's: no login method), the same rule as the balance store and
// the purchase gates; a refreshed guest has lost the claim and would otherwise
// show its network name.
void MainWindow::ApplyNetworkIdentity() {
  const bool guest =
      identityLoggedIn_ && urnw::IsGuestNetwork(identityJwtGuest_, balance_.guest);
  connect_->SetNetworkIdentity(identityNetworkName_, guest);  // re-renders the status
  // ...and the same identity onto the status strip, which states it on every
  // destination rather than only on Connect.
  if (!statusSamplePinned_) {
    statusSignedIn_ = identityLoggedIn_;
    statusNetworkName_ = identityNetworkName_;
    statusGuest_ = guest;
    if (!identityLoggedIn_) {
      // a signed-out shell describes no provider and carries no traffic; leave
      // nothing of the previous session's session behind it
      statusLocationName_.clear();
      statusConnected_ = false;
      statusDownBps_ = statusUpBps_ = 0;
    }
    ApplyStatusStrip();
  }
  // The title-bar avatar + its menu (iOS AccountMenu): same jwt, one more
  // reader. `identityShown_` (showHome), NOT `identityLoggedIn_` — EnterPreviewUi
  // used to reveal the avatar itself and the very next auth push hid it again,
  // so the one surface that is signed-in-only was the one surface preview could
  // not show. The identity stays whatever the jwt says (empty in preview); only
  // the visibility follows the pinned view.
  login_->ApplyAccountIdentity(identityNetworkName_, guest, identityPro_, identityShown_);
  // The account the plan is on, under the plan value, so a customer with
  // several accounts sees which one holds the plan, Free or Pro (the sdk's
  // rule: nothing for a guest or without a name). Here rather than in
  // ApplyBalance: the name and the guest change only where this runs.
  const std::string planAccount = urnet::planAccountName(identityNetworkName_, guest);
  AccountPlanAccountText().Text(
      planAccount.empty() ? hstring{}
                          : hstring{urnw::Format("plan_account_name", urnw::Widen(planAccount))});
  AccountPlanAccountRow().Visibility(planAccount.empty() ? Visibility::Collapsed
                                                         : Visibility::Visible);
}

void MainWindow::OnTunnelStateChanged(urnw::proto::TunnelStatus const& status) {
  // D5: the status-strip facts that come off the SERVICE rather than the SDK.
  // Cached unconditionally, not only while Advanced Mode is on, so turning the
  // mode on mid-session shows the current values instead of blanks waiting for
  // a push that a settled session will never send.
  //
  // CACHED BEFORE SetConnectedUi, not after. That call re-renders the connect
  // page, and the page's disclosure line reads statusWfpState/statusStopReason/
  // statusFailsafeArmed — so writing them afterwards would render every tunnel
  // transition against the PREVIOUS one's firewall and reason. It never showed
  // because wfp_state changes lag by a push anyway; a failsafe teardown makes it
  // visible, because it is the one transition with no stats feed behind it to
  // redraw a moment later.
  statusRpcHostPort_ = status.rpc_listen_hostport;
  statusSessionMode_ = status.mode;
  statusRoutesInstalled_ = status.routes_installed;
  statusHeldForReconnect_ = status.held_for_reconnect;
  statusDnsApplied_ = status.dns_applied;
  statusWfpState_ = status.wfp_state;
  statusStopReason_ = status.stop_reason;
  statusFailsafeArmed_ = status.failsafe_armed;
  connect_->SetConnectedUi(status.state == urnw::proto::TunnelState::Up);
  if (advancedMode_) ApplyStatusStrip();
}

// Every sheet in this app is a ContentDialog built in code, and a dialog built
// in code shows as the child of an open popup on its XamlRoot. One sweep of the
// window's open popups therefore finds whichever sheet is up, wherever it was
// opened from - a page, this window, or a sheet added later - with no list of
// sheets to keep in step.
//
// Hide() is the dismissal Esc is: the dialog raises Closing and Closed, its
// ShowAsync returns None, and the coroutine awaiting it drops the sheet and
// clears the sheetOpen gate without acting. A sheet that refuses a close without
// its own button refuses this one too and comes back with the window: the
// seedphrase sheet, which holds the only copy of a new network's credential.
void MainWindow::CloseSheetsForHide() {
  // nobody answered the crash question: it comes again with the window
  if (crashQuestion_) crashQuestionWithdrawn_ = true;
  // the Key screen closes whatever its step, a phrase only in memory with it
  wallet_->CloseKeyScreenForHide();
  // nor is the password from a sign-up held behind a closed window
  Sdk().DropSignUpPassword();
  const auto content = Content();
  if (!content) return;
  const auto root = content.XamlRoot();
  if (!root) return;
  // collected first, then hidden, so no close runs inside the enumeration
  std::vector<ContentDialog> openDialogs;
  for (auto const& popup :
       Microsoft::UI::Xaml::Media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root)) {
    if (auto dialog = popup.Child().try_as<ContentDialog>()) openDialogs.push_back(dialog);
  }
  for (auto const& dialog : openDialogs) dialog.Hide();
}

void MainWindow::OnStartWaitChanged(urnw::StartWaitChange change) {
  connect_->OnStartWaitChanged(change);
}

void MainWindow::SetSigningOut(bool signingOut) {
  if (settings_) settings_->SetSigningOut(signingOut);
}

void MainWindow::SignOut(urnw::sidecar::SignOutStart start) {
  if (sidecarShell_) {
    sidecarShell_->SignOut(std::move(start));
  } else if (start.signedOut) {
    start.signedOut();
  }
}

void MainWindow::SwitchNetwork(std::string const& byJwt, std::function<void(bool in)> done) {
  // never straight to the sign-in: it signs this network out, and they are asked first
  SignOut({.confirmed = true,
           .signedOut =
               [weak = get_weak(), byJwt, done] {
                 if (auto self = weak.get()) self->login_->SwitchNetwork(byJwt, done);
               },
           .stayed =
               [done] {
                 if (done) done(false);
               }});
}

void MainWindow::ShowDevices() { ShowManageDevicesSheet(/*forSignIn=*/false); }

void MainWindow::OnTapRecorded(std::uint64_t gesture, urnw::taphold::Kind kind) {
  connect_->OnTapRecorded(gesture, kind);
}

void MainWindow::OnTransportDelayChanged(std::optional<urnw::slow::Reading> const& reading) {
  connect_->ApplyTransportDelay(reading);
}

void MainWindow::OnStatsChanged(urnw::LiveStats const& stats) {
  connect_->ApplyStats(stats);
  if (wallet_) wallet_->ApplyProvideState(stats);  // the Earnings provide row + gate
  // The status strip's three page-independent facts. The connection half is
  // pushed by ConnectPage out of the SAME ApplyConnectStatus that draws the
  // hero, so the strip and the connect screen cannot disagree about the state.
  //
  // `connected` here is the CLAMPED field: in an rpc-only session it is false
  // and the counters are zero, and the strip says "No traffic yet" rather than
  // printing two honest-looking zero rates under the word Connected.
  if (statusSamplePinned_) return;
  if (stats.connected) {
    NoteConnected();
    OfferAutoConnect();
  } else {
    autoConnectAsked_ = false;
  }
  statusConnected_ = stats.connected;
  // the provider name is an external string, like the jwt's network name
  // above: filtered where it enters the strip (ConnectPage filters its own
  // copy out of the same stats push)
  statusLocationName_ = urnw::kit::SanitizeExternalDisplayText(stats.locationName);
  statusDownBps_ = stats.downBitsPerSecond;
  statusUpBps_ = stats.upBitsPerSecond;
  // D5: the pre-clamp reading, for the strip's advanced Raw field. rpcOnly is
  // the ONLY session in which rawConnectionStatus is populated (it exists to see
  // through that one clamp); in every other session the clamped value is the raw
  // one, so this is not a fallback, it is the same fact by a shorter route.
  statusRawConnection_ =
      stats.rpcOnly ? stats.rawConnectionStatus : stats.connectionStatus;
  ApplyStatusStrip();
}

// ---- XAML event handlers ---------------------------------------------------
// The markup binds to these by name; each forwards to the page that owns the
// surface. Keep them one-liners — the behaviour belongs in the page unit.

void MainWindow::OnGetStarted(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnGetStarted(s, e);
}
void MainWindow::OnSignIn(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnSignIn(s, e);
}
void MainWindow::OnPasswordKeyDown(IInspectable const& s,
                                   Input::KeyRoutedEventArgs const& e) {
  login_->OnPasswordKeyDown(s, e);
}
void MainWindow::OnLoginBack(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnLoginBack(s, e);
}
void MainWindow::OnForgotPassword(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnForgotPassword(s, e);
}
void MainWindow::OnSendResetLink(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnSendResetLink(s, e);
}
void MainWindow::OnCreateNameChanged(IInspectable const& s, TextChangedEventArgs const& e) {
  login_->OnCreateNameChanged(s, e);
}
void MainWindow::OnCreatePasswordChanged(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnCreatePasswordChanged(s, e);
}
void MainWindow::OnTermsChanged(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnTermsChanged(s, e);
}
void MainWindow::OnBonusCodeChanged(IInspectable const& s, TextChangedEventArgs const& e) {
  login_->OnBonusCodeChanged(s, e);
}
void MainWindow::OnBonusCodeKeyDown(IInspectable const& s,
                                    Input::KeyRoutedEventArgs const& e) {
  login_->OnBonusCodeKeyDown(s, e);
}
void MainWindow::OnCreateNetwork(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnCreateNetwork(s, e);
}
void MainWindow::OnVerifyCodeChanged(IInspectable const& s, TextChangedEventArgs const& e) {
  login_->OnVerifyCodeChanged(s, e);
}
void MainWindow::OnVerifySubmit(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnVerifySubmit(s, e);
}
void MainWindow::OnResendCode(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnResendCode(s, e);
}
void MainWindow::OnUseCode(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnUseCode(s, e);
}
void MainWindow::OnSignInWithBittensor(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnSignInWithBittensor(s, e);
}
void MainWindow::OnSignInWithSolana(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnSignInWithSolana(s, e);
}
void MainWindow::OnUserAuthChanged(IInspectable const& s, TextChangedEventArgs const& e) {
  login_->OnUserAuthChanged(s, e);
}
void MainWindow::OnSignInWithSeedphrase(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnSignInWithSeedphrase(s, e);
}
void MainWindow::OnSeedphraseChanged(IInspectable const& s, TextChangedEventArgs const& e) {
  login_->OnSeedphraseChanged(s, e);
}
void MainWindow::OnSeedphraseSubmit(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnSeedphraseSubmit(s, e);
}
void MainWindow::OnCreateInstantAccount(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnCreateInstantAccount(s, e);
}
void MainWindow::OnInstantTermsChanged(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnInstantTermsChanged(s, e);
}
void MainWindow::OnCreateInstantSubmit(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnCreateInstantSubmit(s, e);
}
void MainWindow::OnFinishSignIn(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnFinishSignIn(s, e);
}
void MainWindow::OnChangeNetworkServer(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnChangeNetworkServer(s, e);
}
void MainWindow::OnSignInWithBrowser(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnSignInWithBrowser(s, e);
}
void MainWindow::OnConnectingFrom(IInspectable const&, RoutedEventArgs const&) {
  OpenConnectionRegion();
}

void MainWindow::OnEraseLeftData(IInspectable const&, RoutedEventArgs const&) {
  if (leftData_) leftData_->Ask();
}

// ---- the connection region (ConnectionRegionSheet.h) ------------------------

winrt::fire_and_forget MainWindow::OpenConnectionRegion() {
  if (sheetOpen_) co_return;  // only one ContentDialog can show at a time
  auto self = get_strong();
  self->sheetOpen_ = true;
  RegionPromptBar().IsOpen(false);
  try {
    auto weak = get_weak();
    self->connectionRegionSheet_ = urnw::ConnectionRegionSheet::Create(
        Content().XamlRoot(), Sdk(), [weak](std::string const& stored) {
          if (auto window = weak.get()) window->login().ShowConnectingFrom(stored);
        });
    co_await self->connectionRegionSheet_->Dialog().ShowAsync();
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("connection region sheet: {} (0x{:08x})",
                   urnw::Narrow(std::wstring{e.message()}), static_cast<uint32_t>(e.code()));
  } catch (std::exception const& e) {
    urnw::LogError("connection region sheet: {}", e.what());
  }
  self->connectionRegionSheet_.reset();
  self->sheetOpen_ = false;
}

void MainWindow::NoteReachFailure(std::string const& error) {
  // the sdk's one rule for every app (sdk cant_reach.go)
  if (urnet::isCantReachError(error)) ShowCantReachPrompt();
}

void MainWindow::ShowCantReachPrompt(bool byDiagnosis) {
  auto bar = RegionPromptBar();
  // the device clock message holds the prompt in this one's place
  // (NoteDeviceClock): the clock is what to fix, and no region helps it
  if (regionPromptShowsClock_ && bar.IsOpen()) return;
  if (regionPromptShowsClock_) {
    regionPromptShowsClock_ = false;
    bar.IsTabStop(false);
  }
  regionPromptEnd_.NoteRaised(byDiagnosis, bar.IsOpen());
  if (!regionPromptWired_) {
    regionPromptWired_ = true;
    Button action;
    action.Click([weak = get_weak()](IInspectable const&, RoutedEventArgs const&) {
      if (auto self = weak.get()) self->OpenConnectionRegion();
    });
    bar.ActionButton(action);
    // the person's own close alone: failed calls don't raise it again until
    // URnetwork answers, or a sign-in fails (sdk cant_reach.go)
    bar.CloseButtonClick([](Microsoft::UI::Xaml::Controls::InfoBar const&, IInspectable const&) {
      urnet::noteCantReachClosed();
    });
  }
  bar.ActionButton().as<Button>().Content(
      winrt::box_value(Loc(urnw::connection_region::kTitleKey)));
  bar.ActionButton().Visibility(Visibility::Visible);
  bar.Message(Loc(urnw::connection_region::kCantReachKey));
  bar.IsOpen(true);
}

void MainWindow::NoteConnection(bool connected, bool platformUnreachable) {
  if (regionPromptEnd_.NoteConnection(connected, platformUnreachable) && !regionPromptShowsClock_) {
    RegionPromptBar().IsOpen(false);
  }
}

// ---- the device clock message (Common/DeviceClock.h) -------------------------

void MainWindow::NoteDeviceClock(urnw::device_clock::Snapshot const& snapshot) {
  const urnw::device_clock::Shown shown = deviceClockNotice_.Note(snapshot);
  WireDeviceClockTaps();
  // the prompt: the can't-reach prompt's bar, its action hidden
  auto bar = RegionPromptBar();
  if (shown.prompt) {
    const winrt::hstring text{DeviceClockText(shown.skewMillis)};
    regionPromptShowsClock_ = true;
    if (auto action = bar.ActionButton()) action.Visibility(Visibility::Collapsed);
    bar.IsTabStop(true);
    if (bar.Message() != text) bar.Message(text);
    bar.IsOpen(true);
  } else if (regionPromptShowsClock_) {
    regionPromptShowsClock_ = false;
    bar.IsTabStop(false);
    bar.IsOpen(false);
  }
  // the banner on the connect page
  auto banner = DeviceClockNotice();
  if (shown.banner) {
    const winrt::hstring text{DeviceClockText(shown.skewMillis)};
    if (banner.Message() != text) banner.Message(text);
    banner.Visibility(Visibility::Visible);
    banner.IsOpen(true);
  } else if (banner.IsOpen() || banner.Visibility() == Visibility::Visible) {
    banner.IsOpen(false);
    banner.Visibility(Visibility::Collapsed);
  }
}

std::wstring const& MainWindow::DeviceClockText(int64_t skewMillis) {
  if (deviceClockText_.empty() || deviceClockTextSkew_ != skewMillis) {
    deviceClockTextSkew_ = skewMillis;
    // how far off in Windows' own words, in the UI language (MRT's, as the
    // catalog's words are)
    const std::string language = urnw::PrimaryLanguage();
    const std::wstring duration = urnw::device_clock::FormatSkew(skewMillis, language);
    deviceClockText_ = urnw::device_clock::MessageFor(
        skewMillis, duration, [](const char* key) { return urnw::Localized(key); });
  }
  return deviceClockText_;
}

void MainWindow::OpenDateTimeSettings() {
  winrt::Windows::System::Launcher::LaunchUriAsync(
      winrt::Windows::Foundation::Uri(urnw::device_clock::kSettingsUri));
}

void MainWindow::WireDeviceClockTaps() {
  if (deviceClockTapsWired_) return;
  deviceClockTapsWired_ = true;
  // Tapping the message opens the date and time settings, and so do Enter and
  // Space while the bar itself has the focus (it is a tab stop while it shows
  // the message). A tap on a button in the bar is that button's: the close
  // button, and the can't-reach prompt's action, which is hidden meanwhile.
  const auto onBar = [](InfoBar const& bar, IInspectable const& source) {
    auto element = source.try_as<DependencyObject>();
    while (element && element != bar) {
      if (element.try_as<winrt::Microsoft::UI::Xaml::Controls::Primitives::ButtonBase>()) {
        return false;
      }
      element = winrt::Microsoft::UI::Xaml::Media::VisualTreeHelper::GetParent(element);
    }
    return static_cast<bool>(element);
  };
  const auto wire = [weak = get_weak(), onBar](InfoBar const& bar, bool prompt) {
    const auto showsClock = [prompt](MainWindow& self) {
      return !prompt || self.regionPromptShowsClock_;
    };
    bar.Tapped([weak, onBar, showsClock](IInspectable const& sender,
                                         Input::TappedRoutedEventArgs const& e) {
      auto self = weak.get();
      if (!self || !showsClock(*self) || !onBar(sender.as<InfoBar>(), e.OriginalSource())) return;
      e.Handled(true);
      self->OpenDateTimeSettings();
    });
    bar.KeyDown([weak, showsClock](IInspectable const& sender, Input::KeyRoutedEventArgs const& e) {
      auto self = weak.get();
      if (!self || !showsClock(*self) || e.OriginalSource() != sender) return;
      if (e.Key() != winrt::Windows::System::VirtualKey::Enter &&
          e.Key() != winrt::Windows::System::VirtualKey::Space) {
        return;
      }
      e.Handled(true);
      self->OpenDateTimeSettings();
    });
    bar.UseSystemFocusVisuals(true);
  };
  wire(RegionPromptBar(), /*prompt=*/true);
  wire(DeviceClockNotice(), /*prompt=*/false);
  DeviceClockNotice().IsTabStop(true);
  // closed by the user (its close button, not this window's own closes): it
  // stays closed until the diagnosis turns again
  RegionPromptBar().Closed([weak = get_weak()](
      InfoBar const&, Microsoft::UI::Xaml::Controls::InfoBarClosedEventArgs const& args) {
    if (args.Reason() != Microsoft::UI::Xaml::Controls::InfoBarCloseReason::CloseButton) return;
    if (auto self = weak.get(); self && self->regionPromptShowsClock_) {
      self->deviceClockNotice_.Closed();
    }
  });
}
void MainWindow::OnAccountMenu(IInspectable const& s, RoutedEventArgs const& e) {
  login_->OnAccountMenu(s, e);
}

void MainWindow::OnConnectToggle(IInspectable const& s, RoutedEventArgs const& e) {
  connect_->OnConnectToggle(s, e);
}
void MainWindow::OnConnectFailedDisconnect(IInspectable const& s, RoutedEventArgs const& e) {
  connect_->OnConnectFailedDisconnect(s, e);
}
void MainWindow::OnConnectionModeChanged(SelectorBar const& s,
                                         SelectorBarSelectionChangedEventArgs const& e) {
  connect_->OnConnectionModeChanged(s, e);
}
void MainWindow::OnProvideModeChanged(SelectorBar const& s,
                                      SelectorBarSelectionChangedEventArgs const& e) {
  connect_->OnProvideModeChanged(s, e);
}
void MainWindow::OnExtenderToggled(IInspectable const& s, RoutedEventArgs const& e) {
  connect_->OnExtenderToggled(s, e);
}
void MainWindow::OnSpeedTestsToggled(IInspectable const& s, RoutedEventArgs const& e) {
  connect_->OnSpeedTestsToggled(s, e);
}
void MainWindow::OnPortMappingToggled(IInspectable const& s, RoutedEventArgs const& e) {
  connect_->OnPortMappingToggled(s, e);
}
void MainWindow::OnFixedIpToggled(IInspectable const& s, RoutedEventArgs const& e) {
  connect_->OnFixedIpToggled(s, e);
}
void MainWindow::OnStrongAnonToggled(IInspectable const& s, RoutedEventArgs const& e) {
  connect_->OnStrongAnonToggled(s, e);
}
void MainWindow::OnBlockerToggled(IInspectable const& s, RoutedEventArgs const& e) {
  connect_->OnBlockerToggled(s, e);
}
void MainWindow::OnClientStatsCardClick(IInspectable const& s,
                                         RoutedEventArgs const& e) {
  connect_->OnClientStatsCardClick(s, e);
}
void MainWindow::OnLocalStatsCardClick(IInspectable const& s,
                                        RoutedEventArgs const& e) {
  connect_->OnLocalStatsCardClick(s, e);
}
void MainWindow::OnDnsCardClick(IInspectable const& s,
                                 RoutedEventArgs const& e) {
  connect_->OnDnsCardClick(s, e);
}
void MainWindow::OnLocationRowClick(IInspectable const& s,
                                     RoutedEventArgs const& e) {
  connect_->OnLocationRowClick(s, e);
}
void MainWindow::OnPostQuantumNoticePickLocation(IInspectable const& s,
                                                  RoutedEventArgs const& e) {
  connect_->OnPostQuantumNoticePickLocation(s, e);
}
void MainWindow::OnPostQuantumNoticeTurnOff(IInspectable const& s,
                                             RoutedEventArgs const& e) {
  connect_->OnPostQuantumNoticeTurnOff(s, e);
}
void MainWindow::OnInspectorClear(IInspectable const& s, RoutedEventArgs const& e) {
  connect_->OnInspectorClear(s, e);
}
void MainWindow::OnPeersLineClick(IInspectable const& s,
                                   RoutedEventArgs const& e) {
  connect_->OnPeersLineClick(s, e);
}
void MainWindow::OnAdvancedRowClick(IInspectable const& s, RoutedEventArgs const& e) {
  connect_->OnAdvancedRowClick(s, e);
}
void MainWindow::OnAdvancedGetPro(IInspectable const& s, RoutedEventArgs const& e) {
  connect_->OnAdvancedGetPro(s, e);
}
void MainWindow::OnProviderCountClick(IInspectable const& s,
                                       RoutedEventArgs const& e) {
  connect_->OnProviderCountClick(s, e);
}

void MainWindow::OnEditNetworkName(IInspectable const& s, RoutedEventArgs const& e) {
  account_->OnEditNetworkName(s, e);
}

void MainWindow::OnCancelNetworkName(IInspectable const& s, RoutedEventArgs const& e) {
  account_->OnCancelNetworkName(s, e);
}

void MainWindow::OnSaveNetworkName(IInspectable const& s, RoutedEventArgs const& e) {
  account_->OnSaveNetworkName(s, e);
}

void MainWindow::OnWalletAddressChanged(IInspectable const& s,
                                        TextChangedEventArgs const& e) {
  wallet_->OnWalletAddressChanged(s, e);
}
void MainWindow::OnConnectWallet(IInspectable const& s, RoutedEventArgs const& e) {
  wallet_->OnConnectWallet(s, e);
}
void MainWindow::OnEnterAddressManually(IInspectable const& s, RoutedEventArgs const& e) {
  wallet_->OnEnterAddressManually(s, e);
}
void MainWindow::OnConnectWalletAddress(IInspectable const& s, RoutedEventArgs const& e) {
  wallet_->OnConnectWalletAddress(s, e);
}
void MainWindow::OnChangeWallet(IInspectable const& s, RoutedEventArgs const& e) {
  wallet_->OnChangeWallet(s, e);
}
void MainWindow::OnDisconnectWallet(IInspectable const& s, RoutedEventArgs const& e) {
  wallet_->OnDisconnectWallet(s, e);
}
void MainWindow::OnClaimAlpha(IInspectable const& s, RoutedEventArgs const& e) {
  wallet_->OnClaimAlpha(s, e);
}
void MainWindow::OnClaimV2(IInspectable const& s, RoutedEventArgs const& e) {
  wallet_->OnClaimV2(s, e);
}
void MainWindow::OnSignConsent(IInspectable const& s, RoutedEventArgs const& e) {
  wallet_->OnSignConsent(s, e);
}
void MainWindow::OnClaimTop200(IInspectable const& s, RoutedEventArgs const& e) {
  wallet_->OnClaimTop200(s, e);
}
void MainWindow::OnSignTop200(IInspectable const& s, RoutedEventArgs const& e) {
  wallet_->OnSignTop200(s, e);
}
void MainWindow::OnWalletLearnMore(
    winrt::Microsoft::UI::Xaml::Documents::Hyperlink const&,
    winrt::Microsoft::UI::Xaml::Documents::HyperlinkClickEventArgs const&) {
  wallet_->OpenProtocolSite();
}

// The provide mode is changed on the Connect page (its provide group); the
// Earnings row is a shortcut there.
void MainWindow::OnWalletProvideMode(IInspectable const&, RoutedEventArgs const&) {
  SelectDestination(L"connect");
}
// The extender switch lives in the same provide group; the Earnings extender row
// is the same shortcut (EXTENDER.md N7).
void MainWindow::OnWalletExtender(IInspectable const&, RoutedEventArgs const&) {
  SelectDestination(L"connect");
}
void MainWindow::OnEarningsTableChanged(SelectorBar const& s,
                                        SelectorBarSelectionChangedEventArgs const& e) {
  wallet_->OnEarningsTableChanged(s, e);
}

void MainWindow::OnLeaderboardPublicToggled(IInspectable const& s, RoutedEventArgs const& e) {
  wallet_->OnLeaderboardPublicToggled(s, e);
}

// The "Earnings actions" overflow in the ledger pane's header, shown exactly
// while pane A is folded: pane A's actions are all doors to sheets or menus, so
// the fold-doors note duplicates the DOOR (one menu calling the same member
// handlers), never the single-instance surface. The page builds the menu
// because the items' states (claim enabled, connect vs change) are its members.
void MainWindow::OnEarningsActions(IInspectable const& s, RoutedEventArgs const&) {
  if (auto anchor = s.try_as<FrameworkElement>()) wallet_->ShowEarningsActionsMenu(anchor);
}

void MainWindow::OnManageAppSplitTunnel(IInspectable const& s, RoutedEventArgs const& e) {
  settings_->OnManageAppSplitTunnel(s, e);
}
void MainWindow::OnSignOut(IInspectable const& s, RoutedEventArgs const& e) {
  settings_->OnSignOut(s, e);
}
void MainWindow::OnSendFeedback(IInspectable const& s, RoutedEventArgs const& e) {
  settings_->OnSendFeedback(s, e);
}

}  // namespace winrt::URnetwork::implementation
