// SPDX-License-Identifier: MPL-2.0
#pragma once

// The cppwinrt projection base. It transitively includes the markup MainWindow.xaml.g.h,
// which references MainWindow_base defined HERE - so this is the correct include (do NOT
// swap it for MainWindow.xaml.g.h, which then can't find MainWindow_base). The generated
// InitializeComponent/Connect impls are compiled from the XamlTypeInfo*.g.cpp units that
// App.vcxproj's UrnCompileGeneratedXamlImpl adds to the build, not from this header.
#include "MainWindow.g.h"

#include <memory>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <string>
#include <vector>

#include "AccountPage.h"
#include "ApiKeysPage.h"
#include "AuthLogoutNotice.h"
#include "BalanceGate.h"
#include "BalanceSheets.h"
#include "BittensorKeyPlatform.h"
#include "ClientLimitNotice.h"
#include "ConnectPage.h"
#include "ManageDevicesSheet.h"
#include "ConnectionRegionSheet.h"
#include "DeviceClock.h"
#include "DeveloperPage.h"
#include "GuestConversion.h"
#include "LicensesPage.h"
#include "LocationSheets.h"
#include "LoginPage.h"
#include "Onboarding.h"
#include "ProCelebration.h"
#include "ProFeaturesNotice.h"
#include "PlanChangeSheet.h"
#include "ProductUpdatesPromptSheet.h"
#include "Protocol.h"
#include "ReferralsPage.h"
#include "SdkHost.h"
#include "ServiceSetup.h"
#include "SessionsPage.h"
#include "SettingsPage.h"
#include "Sidecar/Areas/Account/DeletedNetworkPane.h"
#include "Sidecar/Areas/Account/LeftDataPane.h"
#include "Sidecar/Areas/Compute/ComputeBar.h"
#include "Sidecar/Shell/LonePage.h"
#include "Sidecar/Shell/SidecarShell.h"
#include "SubscriptionBalance.h"
#include "Theme.h"
#include "UpdateChecker.h"
#include "UrColors.h"
#include "UrComponents.h"
#include "UsageBar.h"
#include "WalletPage.h"
#include "WelcomeBackSheet.h"

namespace winrt::URnetwork::implementation {

// The window itself: navigation between the six destinations, the auth and
// subscription-balance relays that write across more than one of them, the
// shared one-dialog-at-a-time guard, and the login/home root swap.
//
// Every per-destination surface lives in its own unit (LoginPage, ConnectPage,
// AccountPage, WalletPage, SettingsPage). The XAML event handlers stay here
// because the markup binds to them by name; each is a one-line forwarder.
struct MainWindow : MainWindowT<MainWindow> {
  MainWindow();
  ~MainWindow();
  void SetPresentationActive(bool active);
  // How the window stands, for the sidecar's pages: only the tray stops them, in a
  // minimized window they draw nothing new, and behind another one they show no secret
  // (Sidecar/Core/InSight.h).
  void SetSidecarSight(urnw::sidecar::Sight const& sight);
  // Windows locked the session, or it was unlocked.
  void SetSidecarLocked(bool locked);

  // ---- page units ----
  // Public because the pages' own UI-thread callbacks resolve the window's weak
  // reference and then reach back for their page.
  urnw::LoginPage& login() { return *login_; }
  // The notice that the password from the sign-up ended with its code
  // (AuthResult::passwordRetired): its one writer. Shown from the sign-in on,
  // and taken off by its close or a sign-out.
  void SetSignUpPasswordRetired(bool retired);
  // The sign-in page for the account of a device that stays signed in; `then` runs once the
  // person signed in.
  void OpenAccountSignIn(std::function<void()> then);
  // Where an Owner repairs the sign-in of a Team whose own provider keeps them out, over
  // everything; `returned` runs once it was closed.
  void OpenTeamRepair(std::function<void()> returned);
  urnw::ConnectPage& connect() { return *connect_; }
  urnw::NetworkPage& network() { return *network_; }
  // The blocked-locations sheet, opened from the Network destination's detail
  // pane as well as from Settings. Two doors, one sheet: blocked countries
  // constrain the location list, so the list is where you look for them.
  void ShowBlockedLocationsFromNetwork();
  urnw::AccountPage& account() { return *account_; }
  urnw::WalletPage& wallet() { return *wallet_; }
  urnw::SettingsPage& settings() { return *settings_; }
  urnw::ReferralsPage& referrals() { return *referrals_; }
  urnw::SessionsPage& sessions() { return *sessions_; }
  urnw::ApiKeysPage& apiKeys() { return *apiKeys_; }
  urnw::LicensesPage& licenses() { return *licenses_; }
  urnw::DeveloperPage& developer() { return *developer_; }

  // ---- shared window-level state the pages need ----
  // only one ContentDialog can show at a time
  bool sheetOpen() const { return sheetOpen_; }
  void SetSheetOpen(bool open) { sheetOpen_ = open; }
  // ---- the connection region (ConnectionRegionSheet.h) ----
  // The picker in a sheet: the login screen's "Connecting from" control and
  // the can't-reach prompt open it. Window level because the prompt is raised
  // on the login screen and signed in alike.
  winrt::fire_and_forget OpenConnectionRegion();
  // A platform call failed: raises the can't-reach prompt when it failed to
  // reach URnetwork at all (the sdk's urnet::isCantReachError), not for an
  // answer the server gave. Never changes the region.
  void NoteReachFailure(std::string const& error);
  // `byDiagnosis`: raised by the connect window's diagnosis, not a failed call.
  void ShowCantReachPrompt(bool byDiagnosis = false);
  // A stats snapshot's connection: closes the prompt when it is over
  // (connection_region::PromptEnd). A prompt that shows the device clock
  // message is the clock's to close (NoteDeviceClock).
  void NoteConnection(bool connected, bool platformUnreachable);
  // A stats snapshot's device clock (Common/DeviceClock.h): the clock message
  // in the can't-reach prompt's place (RegionPromptBar) once each time the
  // window's diagnosis turns to device-clock-wrong, until it turns to anything
  // else or the user closes it, and on the connect page's banner
  // (DeviceClockNotice) while a connection is up on a device whose clock is
  // wrong. Tapping either opens Windows' date and time settings.
  void NoteDeviceClock(urnw::device_clock::Snapshot const& snapshot);
  // the Pro celebration flight (ProCelebration.h): the free -> Pro flip, the
  // Account plan label while Pro, and the connect page's easter egg play it
  void LaunchProCelebration();
  // the login flow over the home view, and back
  void ShowLoginRoot();
  void ShowHomeRoot();
  // The sidecar's gate, daemon or shell changed (AppController): opens the
  // five-section shell, tells it, or puts the shipped window back.
  void OnSidecarChanged();
  // --preview-ui (see Startup.h): show the signed-in shell at `destination`
  // with no session, so a screen behind sign-in can actually be looked at.
  // Pins the home view — a later auth push must not yank it away.
  void EnterPreviewUi(std::string const& destination);
  // True while --preview-ui is showing the shell with no session. Read by the
  // navigation relay, which must not fire the per-destination API loads: there
  // is no token, so every one of them would be an unauthenticated request to
  // the production API from whatever machine this is running on.
  bool previewUi() const { return previewUi_; }
  // the SubscriptionBalanceStore relay: it paints the account panel AND the
  // connect drawer from one snapshot, so it stays at window level
  void ApplyBalance();
  // The app keeps no sign-in to the account on this computer, so what changes the account
  // asks for one first, once until the app ends. True where it asks: the sign-in page opens
  // in the window's place, and `then` runs once it is kept.
  bool AsksAccountSignIn(std::function<void()> then);
  // The "Refer and earn" page: shown in place of the Account panes (it has no
  // rail item), opened from Account's Referrals row and closed from its own
  // "‹ Account"; any rail navigation closes it too.
  void OpenReferrals();
  void CloseReferrals();
  // The Sessions page (server session/REVOKE-UI-FINAL.md): shown in place of
  // the Account panes the same way, opened from Account's Sessions row and
  // closed from its own "‹ Account", by any rail navigation and by a sign-out;
  // its session controller lives exactly as long as it is open.
  void OpenSessions();
  void CloseSessions();
  // The API keys page (owner decision 2026-10-29): shown in place of the
  // Account panes the same way, opened from Account's API keys row and closed
  // from its own "‹ Account", by any rail navigation and by a sign-out, which
  // also closes a create sheet still up and wipes its key.
  void OpenApiKeys();
  void CloseApiKeys();
  // The network's own domains, from Account's Custom domain row: a screen of the sidecar's
  // shell over Account, and Back leads to the row.
  void OpenOwnDomains();
  // The page of the network's name. False where the sidecar's shell, whose page it is, isn't
  // there.
  bool OpenNamePage();
  // "Report this name", for another network's name on a leaderboard.
  void OpenNameReport(std::string const& networkName);
  // The feedback page, from Settings' Rate URnetwork.
  void OpenSurvey();
  // Looks for a newer release, on Settings at the row that says what it finds.
  void CheckForUpdate();
  // Settings' sidecar rows: opens the page of one, over Settings.
  void OpenSidecarSetting(std::string const& screen);
  // One of the Bot's programs, over their list; nothing without the sidecar's shell.
  void OpenSidecarProgram(std::string const& programId);
  // One of the model providers, over the compute balance.
  void OpenSidecarProvider(std::string const& provider);
  // The same for the weekly digest: the Bot's "Left open" (DESIGN-UI.md T35).
  void OpenSidecarLeftOpen();
  // A Team of the person's: its people, where the app is signed in to it, else the question
  // whether to switch to it.
  void OpenSidecarTeam(std::string const& networkId, bool current);
  // The page that takes everything out as files, over Storage. It starts nothing.
  void OpenSidecarTakeout();
  // The sidecar's gate is open, so its pages can be led to.
  bool HasSidecarPages() const { return sidecarShell_ != nullptr; }
  // The Licenses page: shown in place of the Settings panes the same way (no
  // rail item), opened from Settings' Licenses row and closed from its own
  // "‹ Settings"; any rail navigation closes it too.
  void OpenLicenses();
  void CloseLicenses();
  // last ContractStatus push (ConnectPage::ApplyStats) -> the warning InfoBar
  void SetInsufficientBalance(bool insufficient);
  // the sdk start gate's word that the last balance read has nothing left
  // (AppController::FeedStartGate): the connect control's upgrade with nothing
  // connected
  void SetBalanceExhausted(bool exhausted);
  // the balance recovery's state (AppController, BalanceGate.h) -> the warning
  // InfoBar: "You'll be reconnected when data is available again." and, for a
  // refused start, Cancel; a waiting start keeps the banner open on its own
  void SetBalanceRecovery(urnw::balance::RecoveryState state);
  // A paying account refused at a data limit (BalanceGate.h DataLimitGate): the
  // banner reads as the limit, with nothing to buy on it.
  void SetDataLimit(bool dataLimit);
  // Whether the balance banner offers its Disconnect
  // (ConnectPage::ApplyBalanceWarningMessage, BalanceGate.h BannerOffersDisconnect).
  void ApplyBalanceDisconnect(bool offered);
  // The client limit notice (AppController, ClientLimitNotice.h) -> the
  // ClientLimitNotice InfoBar: the platform holds the device off for its
  // network's concurrent client limit while a connection is requested. Title,
  // what to do for the plan, Get Pro when UR Pro lifts the limit, Manage
  // devices when only a free slot does, and Retry. nullopt closes it.
  // Re-renders only on a change.
  void SetClientLimitNotice(std::optional<urnw::clientlimit::Notice> notice);
  // The Pro features notice (AppController, ProFeaturesNotice.h) -> the
  // ProFeaturesNotice InfoBar: the network's hosted proxies hold SOCKS or
  // WireGuard without Pro, or hosted proxies as a whole need Pro, now or from a
  // date. `notice` is the sdk's MainPrompt, "" for none (or dismissed), and that
  // date: its words, the special needs line, Get Pro, Manage devices and Close.
  // Re-renders only on a change.
  void SetProFeaturesNotice(urnw::profeatures::Notice const& notice);
  // What the server reports of hosted proxies (AppController) -> the Settings
  // row that leads to them.
  void SetHostedProxies(urnw::profeatures::HostedProxies const& hostedProxies);
  // The low-data warning (AppController, the sdk's LowDataWarningForBalance)
  // -> the LowDataWarningNotice InfoBar: how little data is left, Get Pro on a
  // plan that is not Pro, and its close button. "" closes it. Re-renders only
  // on a change.
  void SetLowDataWarning(std::wstring const& message);
  // The device list (ManageDevicesSheet), in the single-sheet gate: from the
  // notices' Manage devices and Settings, or, `forSignIn`, for the sign-in the
  // client limit refused, with `message` above the list. Its Pro features
  // notice's Get Pro opens OpenNoticeUpgrade once the sheet has closed.
  winrt::fire_and_forget ShowManageDevicesSheet(bool forSignIn, winrt::hstring message = {});
  // ---- the persistent status strip (D4) ----
  // ProtonVPN's bottom line, at window level: it is true whichever destination
  // is on screen, so it cannot live on a page.
  //
  // The CONNECTION half is pushed in by ConnectPage::ApplyConnectStatus rather
  // than recomputed here, on the same principle that already keeps the hero and
  // the balance InfoBar in step: one function derives the state, colour and
  // wording, and every surface that shows them reads that one derivation. A
  // second switch over LiveStats.connectionStatus in this file would be a
  // second place for the strip and the connect screen to disagree.
  void ApplyStatusStripConnection(winrt::hstring const& text,
                                  urnw::colors::ThemeColor dot);
  // The hero canvas's two non-connection states (iOS ConnectButtonView parity).
  // Deliberately the SAME two expressions UpdateBalanceWarning gates the InfoBar
  // on, read from here rather than recomputed in ConnectPage, so the hero and
  // the InfoBar cannot end up disagreeing about the account's state.
  bool balanceConfirming() const { return balancePoll_.confirming; }
  // whether the network is Pro, as the balance relay last read it: the
  // Advanced editor's exit type is
  bool isPro() const { return balance_.isPro; }
  // the existing upgrade flow for a Pro feature (URNET_PAYWALL_FEATURE_*, or
  // ""), a guest's conversion first, as the notices' Get Pro opens it
  void OpenProFeatureUpgrade(std::string feature) {
    OpenNoticeUpgrade(URNET_PAYWALL_ENTRY_POINT_FEATURE_GATE, std::move(feature));
  }
  // The insufficient-balance gate (BalanceGate.h): out of balance, not Pro,
  // and no confirmation poll running.
  bool outOfBalance() const {
    return urnw::balance::OutOfBalance(insufficientBalance_, balance_.isPro,
                                       balancePoll_.confirming);
  }
  bool balanceExhausted() const { return balanceExhausted_; }
  // The banner's recovery state (SetBalanceRecovery), and whether the missing
  // data is reserved or used up, with the reserved amount, from the same
  // balance the banner reads.
  urnw::balance::RecoveryState balanceRecovery() const { return balanceRecovery_; }
  bool dataLimit() const { return dataLimit_; }
  urnw::balance::OutOfBalanceKind outOfBalanceKind() const {
    urnw::balance::AccountBalance b;
    b.known = balance_.loaded;
    b.pro = balance_.isPro;
    b.availableBytes = balance_.availableByteCount;
    b.openTransferBytes = balance_.pendingByteCount;
    b.fetchedAtMs = balance_.fetchedAtMillis;
    return urnw::balance::OutOfBalanceKindFor(b);
  }
  int64_t reservedByteCount() const { return balance_.pendingByteCount; }
  // #27: the last firewall state the SERVICE reported ("off" | "armed" |
  // "connecting" | "connected"), for the connect page's blocked-traffic line.
  // Read from here rather than re-cached on the page for the balance reason
  // above: one cache, one truth, written unconditionally by OnTunnelStateChanged.
  std::string const& statusWfpState() const { return statusWfpState_; }
  // #41: why the last teardown happened ("" | "user" | "failsafe_*") and whether
  // a dead-tunnel countdown is running right now. Same one-cache rule as
  // statusWfpState above; the connect page turns them into the two sentences
  // that keep an automatic teardown from being a surprise and then from being a
  // mystery.
  std::string const& statusStopReason() const { return statusStopReason_; }
  bool statusFailsafeArmed() const { return statusFailsafeArmed_; }
  // "Routes and DNS are installed on this machine right now", straight from the
  // service. This has been cached here since D5 and READ BY NOTHING, which is
  // exactly how the connect page could print "Disconnected" over a machine with
  // no internet: the health derivation is a pure function of what the SDK is
  // carrying, and the service fact sitting one field away was never consulted.
  // The connect page's status line, its button label and the tray all read it
  // now, through the one shared rule in Common/ConnectAction.h.
  bool statusRoutesInstalled() const { return statusRoutesInstalled_; }
  // TunnelStatus::held_for_reconnect: the floor a self-initiated teardown
  // holds while the session reconnects
  bool statusHeldForReconnect() const { return statusHeldForReconnect_; }
  urnw::proto::StartMode statusSessionMode() const { return statusSessionMode_; }
  // Whether the URnetwork service keeps stopping as it starts, the window's
  // copy of SdkHost's standing value (SdkHost::CurrentServiceKeepsStopping),
  // written only by ApplyServiceKeepsStopping, for the connect page's line.
  bool serviceKeepsStopping() const { return serviceKeepsStopping_; }
  // The handler's landing: keep the value and redraw the connect page's status.
  // UI thread.
  void ApplyServiceKeepsStopping(bool keepsStopping);

  // ---- the in-app service manager (beta spec §3) ----
  // The elevated `urnetworkd uninstall`, reached from Settings' confirm dialog.
  // Public for the same reason ApplyBalance is: the page owns the dialog, the
  // window owns the state machine every service-setup surface reads from.
  winrt::fire_and_forget BeginServiceUninstall();

  // ---- Advanced Mode (D5) ----
  // The window's copy of SdkHost's standing value, kept so a page can ask
  // synchronously while it is BUILDING a row rather than having to have been
  // listening. SdkHost stays the authority (SdkHost::CurrentAdvancedMode); this
  // is seeded from it and then written only by the handler that fans the mode
  // out to the pages, so the two cannot drift.
  bool advancedMode() const { return advancedMode_; }
  // Fan the mode out across the whole app. Not a page — a reading every surface
  // has two of — so this is the ApplyStrings() of Advanced Mode: one function,
  // called once per change, after which every surface has re-read itself.
  void ApplyAdvancedMode(bool on);
  // The Settings toggle's write path. Persists through SdkHost, which publishes
  // back through the handler, which lands in ApplyAdvancedMode — so the toggle
  // never applies the mode itself and there is exactly one apply path.
  void SetAdvancedMode(bool on);

  // XAML event handlers — sign-in flow (initial → password / create / verify /
  // reset; macOS Authenticate/** parity). Forwarded to LoginPage.
  void OnGetStarted(winrt::Windows::Foundation::IInspectable const&,
                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnSignIn(winrt::Windows::Foundation::IInspectable const&,
                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnPasswordKeyDown(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
  // one handler for every back affordance; the button Tag names the step
  void OnLoginBack(winrt::Windows::Foundation::IInspectable const&,
                   winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnForgotPassword(winrt::Windows::Foundation::IInspectable const&,
                        winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnSendResetLink(winrt::Windows::Foundation::IInspectable const&,
                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnCreateNameChanged(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
  void OnCreatePasswordChanged(winrt::Windows::Foundation::IInspectable const&,
                               winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnTermsChanged(winrt::Windows::Foundation::IInspectable const&,
                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnBonusCodeChanged(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
  void OnBonusCodeKeyDown(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
  void OnCreateNetwork(winrt::Windows::Foundation::IInspectable const&,
                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnVerifyCodeChanged(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
  void OnVerifySubmit(winrt::Windows::Foundation::IInspectable const&,
                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnResendCode(winrt::Windows::Foundation::IInspectable const&,
                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // opens android's AuthCodeLoginSheet as a dialog
  void OnUseCode(winrt::Windows::Foundation::IInspectable const&,
                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnSignInWithBittensor(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // one Solana button, as android has; the wallet is chosen in a dialog because
  // the browser bridge needs the provider before it can build its deeplink
  void OnSignInWithSolana(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // gates Get started on a non-empty field
  void OnUserAuthChanged(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
  // seedphrase sign-in, and the instant (seedphrase-only) account
  void OnSignInWithSeedphrase(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnSeedphraseChanged(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
  void OnSeedphraseSubmit(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnCreateInstantAccount(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnInstantTermsChanged(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnCreateInstantSubmit(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the sign-in page's Finish signing in (owner decision 10)
  void OnFinishSignIn(winrt::Windows::Foundation::IInspectable const&,
                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the bottom-left "Change Network API" text affordance
  void OnChangeNetworkServer(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the login screen's optional "Connecting from" control: the region picker
  void OnConnectingFrom(winrt::Windows::Foundation::IInspectable const&,
                        winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the login screen's last control, where an earlier sign-in left something here: the
  // question whose yes erases it
  void OnEraseLeftData(winrt::Windows::Foundation::IInspectable const&,
                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the bottom-left "Sign in with browser" text affordance: the bridge sheet
  void OnSignInWithBrowser(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the title-bar avatar's menu (identity, create account, share, sign out)
  void OnAccountMenu(winrt::Windows::Foundation::IInspectable const&,
                     winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

  // XAML event handlers — home
  void OnConnectToggle(winrt::Windows::Foundation::IInspectable const&,
                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnConnectFailedDisconnect(winrt::Windows::Foundation::IInspectable const&,
                                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnNavSelectionChanged(
      winrt::Microsoft::UI::Xaml::Controls::NavigationView const&,
      winrt::Microsoft::UI::Xaml::Controls::NavigationViewSelectionChangedEventArgs const&);
  // The destination-swap entrance: the same 180ms opacity fade ConnectPage's
  // AnimateDrawerIn uses for the drawer, applied to the incoming destination's
  // view. No-op when AnimationsEnabled() is false.
  void FadeDestinationIn(winrt::Microsoft::UI::Xaml::FrameworkElement const& view);
  // The exit half of the swap: the outgoing view fades 1 -> 0 over 120ms
  // (exit faster than entrance) and is collapsed only in the storyboard's
  // Completed handler - it stays Visible until then so the swap reads as a
  // crossfade instead of a blink to the background. viewTag is the view's nav
  // tag, so Completed can refuse to collapse a view the user navigated BACK
  // to before the exit finished. No-op when AnimationsEnabled() is false.
  void FadeDestinationOut(winrt::Microsoft::UI::Xaml::FrameworkElement const& view,
                          winrt::hstring const& viewTag);
  void OnManageAppSplitTunnel(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnSignOut(winrt::Windows::Foundation::IInspectable const&,
                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // R4: the profile name's explicit edit mode. Enter, cancel, save.
  void OnEditNetworkName(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnCancelNetworkName(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnSaveNetworkName(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // upgrade (hosted checkout) + redeem, as ContentDialogs
  void OnOpenUpgrade(winrt::Windows::Foundation::IInspectable const&,
                     winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the quiet button beside the plan of someone with Pro: one more year, or a
  // monthly plan changed to yearly (SubscriptionState.h BuyProActionFor)
  void OnBuyMorePro(winrt::Windows::Foundation::IInspectable const&,
                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // a guest's "Create an account": the in-place conversion alone
  void OnCreateAccount(winrt::Windows::Foundation::IInspectable const&,
                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnOpenRedeem(winrt::Windows::Foundation::IInspectable const&,
                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // "About your data" (DataInfoSheet), from the Account usage card's info button
  void OnOpenDataInfo(winrt::Windows::Foundation::IInspectable const&,
                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // The upgrade path of a start connect refused for the balance
  // (AppController::ShowUpgradeForBlockedConnect): OnOpenUpgrade, with the
  // sheet it opens saying when the free data refreshes.
  void OpenUpgradeForBlockedConnect();
  // the account pane's referral rows after a failed read
  void OnRetryReferralTotals(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the plan value after a failed balance read with no answer since
  // (PlanView.h): read the balance again
  void OnRetryPlan(winrt::Windows::Foundation::IInspectable const&,
                   winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnSendFeedback(winrt::Windows::Foundation::IInspectable const&,
                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnWalletAddressChanged(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
  void OnConnectWallet(winrt::Windows::Foundation::IInspectable const&,
                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // Earnings: the manual-address fallback, the connected wallet's change and
  // disconnect actions, the claim dialogs (v1 and settlement v2), the Top 200
  // route and the ur.xyz link.
  void OnEnterAddressManually(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnConnectWalletAddress(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnChangeWallet(winrt::Windows::Foundation::IInspectable const&,
                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnDisconnectWallet(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnClaimAlpha(winrt::Windows::Foundation::IInspectable const&,
                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnClaimV2(winrt::Windows::Foundation::IInspectable const&,
                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // Earnings: the payout consent's button (Sign with wallet, Change wallet)
  void OnSignConsent(winrt::Windows::Foundation::IInspectable const&,
                     winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnClaimTop200(winrt::Windows::Foundation::IInspectable const&,
                     winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnSignTop200(winrt::Windows::Foundation::IInspectable const&,
                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnWalletLearnMore(winrt::Microsoft::UI::Xaml::Documents::Hyperlink const&,
                         winrt::Microsoft::UI::Xaml::Documents::HyperlinkClickEventArgs const&);
  void OnWalletProvideMode(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // Earnings: the read-only extender row (EXTENDER.md N7) opens the Connect page,
  // where its switch lives, as the provide mode row does.
  void OnWalletExtender(winrt::Windows::Foundation::IInspectable const&,
                        winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // R4: the ledger pane's History / Leaderboard switch (Earnings).
  void OnEarningsTableChanged(
      winrt::Microsoft::UI::Xaml::Controls::SelectorBar const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectorBarSelectionChangedEventArgs const&);
  // leaderboard: the public/private switch.
  void OnLeaderboardPublicToggled(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // The ledger header's "Earnings actions" overflow: pane A's command door while
  // the rail is folded (the fold-doors design note's COMMAND-DOOR DUPLICATION).
  void OnEarningsActions(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

  // Connect drawer handlers (forwarded to ConnectPage)
  void OnConnectionModeChanged(
      winrt::Microsoft::UI::Xaml::Controls::SelectorBar const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectorBarSelectionChangedEventArgs const&);
  void OnProvideModeChanged(
      winrt::Microsoft::UI::Xaml::Controls::SelectorBar const&,
      winrt::Microsoft::UI::Xaml::Controls::SelectorBarSelectionChangedEventArgs const&);
  // the provider extender switch under the provide group (EXTENDER.md N7)
  void OnExtenderToggled(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the lag.dev speed tests switch under it (lag.dev/PLAN.md C4)
  void OnSpeedTestsToggled(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the router port mapping switch under that (connect EXTENDER.md S8)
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
  void OnLocationRowClick(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the two choices of the no-post-quantum-exits notice (owner, 2026-11-24)
  void OnPostQuantumNoticePickLocation(winrt::Windows::Foundation::IInspectable const&,
                                       winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnPostQuantumNoticeTurnOff(winrt::Windows::Foundation::IInspectable const&,
                                  winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // D5: the connection inspector's "clear the selection" action.
  void OnInspectorClear(winrt::Windows::Foundation::IInspectable const&,
                        winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnPeersLineClick(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the Advanced row -> its editor, and the Get Pro under its status line
  void OnAdvancedRowClick(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnAdvancedGetPro(winrt::Windows::Foundation::IInspectable const&,
                        winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // "Connected to N providers" -> the globe sheet.
  void OnProviderCountClick(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

  // Called by AppController (already marshaled onto the UI thread).
  void OnAuthStateChanged(urnw::AuthState state, std::string const& error);
  void OnTunnelStateChanged(urnw::proto::TunnelStatus const& status);
  void OnStatsChanged(urnw::LiveStats const& stats);
  // The device's transport delay (SlowInternet.h), for the connect page's pill.
  void OnTransportDelayChanged(std::optional<urnw::slow::Reading> const& reading);
  // A start waiting on its balance (StartConnectWait.h), for the connect page.
  void OnStartWaitChanged(urnw::StartWaitChange change);
  // A sign-out's tail is running (SdkHost::Logout): its controls are disabled.
  void SetSigningOut(bool signingOut);
  // The person signs out, by any of the app's ways. With the sidecar's gate open they are
  // asked first about what this computer would lose (Sidecar/Shell/SignOutAsk.h); without
  // it `signedOut` runs at once. A sign-in that ended by itself doesn't come here.
  void SignOut(urnw::sidecar::SignOutStart start);
  // Whether SignOut would ask.
  bool AsksToSignOut() const { return sidecarShell_ != nullptr; }
  // What the sidecar's Team pages ask of the window: another of the person's networks,
  // by its token, and the list of the network's devices. The first signs out of this one,
  // so they are asked first; `done` hears whether they are in, and false too where they
  // stayed.
  void SwitchNetwork(std::string const& byJwt, std::function<void(bool in)> done);
  void ShowDevices();
  // A tap the session slot recorded (TapHold.h), for the connect page.
  void OnTapRecorded(std::uint64_t gesture, urnw::taphold::Kind kind);
  // The window is hiding to the tray (AppController::HideWindow): close whatever
  // sheet is open, so none comes back on a draft or a status read before the
  // hide (the rule EXTENDER.md O8 set for the Earnings provider transport
  // sheet), in one sweep of the open ContentDialogs on the window's XamlRoot. A
  // minimize does not call this and keeps its sheet, as it keeps the window.
  void CloseSheetsForHide();
  void OnBalanceChanged(urnw::BalanceSnapshot const& snapshot,
                        urnw::BalancePollState const& poll);
  // The session's crypto invoice changed (CryptoInvoiceStore, through
  // AppController, UI thread): the Account rows and the open upgrade sheet
  // follow it, and a paid invoice no sheet shows reads the balance once.
  void OnCryptoInvoiceChanged(urnw::cryptopay::CryptoInvoiceView const& view);
  // A batch of newly observed referrals: the first ever shows the full-window
  // gold crowning overlay, later ones the gold toast.
  void OnReferralCelebration(urnw::ReferralCelebration const& celebration);
  // urnetwork://onboarding/<connect|widgets|offer|feedback> (the campaign
  // emails' buttons): Connect, Account (the closest page to Widgets), the
  // offer page on its own (the upgrade sheet when no offer is active), the
  // feedback form pre-filled from the link's token. UI thread.
  void HandleOnboardingLink(std::string const& url);
  // urnetwork://top200/sign?binding=<base64url> (the ur.io Top 200 page's
  // "Open in the app"): Earnings, with the sign sheet's box pre-filled. Never
  // signs. Dropped while signed out. Public: AppController invokes it.
  void HandleTop200SignLink(std::string const& url);
  // Earnings with the one-tap Bittensor key's Key screen: Back up first, from
  // Sign out and Delete account, and the key reminder's notification. Dropped
  // while signed out. Public: AppController invokes it.
  void OpenEarningsKeyScreen();
  // Earnings with the Top 200 screen: the claim's notification. Dropped while
  // signed out. Public: AppController invokes it.
  void OpenTop200Claim();
  // The claim changed (Top200Claim.h). Public: AppController invokes it.
  void OnTop200ClaimChanged();
  // Account's plan pane, with no page up in its place: the trial reminder's
  // notification. Dropped while signed out. Public: AppController invokes it.
  void OpenAccountPlan();
  // Settings with the Hotspot proxy sheet shown, on a hotspot proxy devices
  // link's device: the join notification's click and a protocol activation
  // (sdk PROXY-DEVICES.md). A window the link made opens the sheet once its
  // content has loaded, since a ContentDialog needs its XamlRoot. Dropped while
  // signed out. Public: AppController invokes it.
  void OpenHotspotProxySheet(std::string const& link);
  // The payment failed notice's Pay with crypto: the upgrade sheet's products
  // on the yearly plan with a coin selected (UpgradeSheet::CreateForCrypto),
  // nothing started until its button. Public: SettingsPage, which builds the
  // notice, invokes it.
  winrt::fire_and_forget ShowCryptoPayment(
      std::string entryPoint = URNET_PAYWALL_ENTRY_POINT_PAYMENT_FAILED);
  // Before a sign-out the user asks for: true when it may go on, which it may
  // at once unless it would lose what a guest paid for
  // (SubscriptionBalanceStore::AsksBeforeSignOut). That guest is asked, and
  // signs out only by "Sign out anyway"; the first button adds a sign-in, and
  // closing the question leaves them signed in. An account that was deleted, or
  // a session another device ended, asks nothing.
  // Public: the Sessions page and btkeysheets::RequestSignOut ask it.
  winrt::Windows::Foundation::IAsyncOperation<bool> MaySignOut();
  // ---- the crash reports' question (CrashReports.h) ----
  // The app closed unexpectedly before: whether to send the report, while the
  // sdk's controller asks. It waits for a sheet already open, and goes when the
  // controller no longer asks. UI thread; AppController calls it at each change.
  void OfferCrashQuestion();
  // ---- the in-app re-engagement's welcome back (WelcomeBackSheet.h) ----
  // The welcome back at this start: the sdk is asked (GetWelcomeBack) and its
  // sheet shown when it has one. False when it could not ask yet (signed out,
  // or the window not laid out), so the controller asks at its next chance;
  // true once this run's chance is spent, including when another sheet was up.
  // UI thread; AppController invokes it once per run.
  bool OfferWelcomeBack();
  // ---- the product-updates email opt-in's prompt (ProductUpdatesPromptSheet.h) ----
  // At a start the welcome back did not take (OfferWelcomeBack) and at each
  // later return to the foreground (AppController): when the sdk says it may
  // be due, the preferences are read and the sheet shown when the sdk says so
  // for the network. Never in a start the welcome back showed in, never over
  // another sheet; a failed read does nothing, and a later start asks again.
  // A start is a presentation of the window: a launch, or a return from the
  // tray or a minimize. UI thread.
  void OfferProductUpdatesPrompt();

 private:
  // ---- referral crowning overlay ----
  void ShowReferralCelebration(urnw::ReferralCelebration const& celebration);
  void HideReferralCelebration();

  // the post-sign-up onboarding flow, over the home view
  void ShowOnboarding();
  // the flow built (not shown): its offer page can open alone
  void EnsureOnboarding();
  void HideOnboarding();
  winrt::fire_and_forget ShowUpgradeCheckout(bool yearly, bool skipTrial = false);
  // An onboarding page's coin (crypto-pay §6.3): the upgrade sheet opened on
  // that coin's invoice instead of the card checkout.
  winrt::fire_and_forget ShowCryptoCheckout(std::string method);
  // The Account page's "Payment in progress": the upgrade sheet opened on the
  // saved invoice.
  winrt::fire_and_forget ShowCryptoInvoice();
  // A coin's invoice credited with no upgrade sheet on it, with its refund
  // code: the upgrade sheet on its success page with the code
  // (UpgradeSheet::CreateForPaidInvoice), as soon as no other sheet holds the
  // window. Dropped at a sign-out.
  void ShowPendingCryptoPaidSuccess();
  // Whether the Pro celebration waits now: the open upgrade sheet shows a
  // refund code, or a paid invoice's success sheet with its code is still to
  // open (cryptopay::HoldsProCelebration).
  bool ProCelebrationWaits() const;
  // An upgrade sheet closed: the celebration held while it showed a refund
  // code plays now (cryptopay::ProCelebrationHold::PlayOnClose).
  void ReleaseProCelebration();
  winrt::fire_and_forget ShowCryptoPaidSuccess(urnw::cryptopay::CryptoInvoiceView paid,
                                               std::string refundCode);
  // connect.first, once per network (remembered in the app prefs)
  void NoteConnected();
  // every label in the window: the window's own chrome and nav, then each page's
  void ApplyStrings();
  // The selected destination's API loads. Called by the navigation relay AND by
  // the auth relay - the selection survives a sign-out, so a new session must
  // re-read whatever page is already on screen (see the definition).
  void LoadCurrentDestination();
  // Shows one destination in HomeContentRoot in place of the one before, or none
  // for an empty tag (see the definition).
  void ShowDestination(winrt::hstring const& tag);
  // Opens a destination as a press on its item does, in the shipped navigation or
  // the sidecar shell's.
  void SelectDestination(winrt::hstring const& tag);
  void OpenSidecarShell();
  void TellSidecarBalance();
  // Keeps the window out of screenshots, recordings and shared screens, or no more.
  void LeaveOutOfCapture(bool leave);
  // Developer in the shipped navigation's footer, or not
  void ApplyDeveloperNavItem(bool on);
  void ApplyAuthState(urnw::AuthState state, std::string const& error);
  // Pushes the network identity (name, guest, pro) to Connect, the status strip
  // and the account menu. Guest is IsGuestNetwork(the jwt claim, the balance's
  // guest): a refresh drops the claim, so the claim alone labels a refreshed
  // guest by its network name. Re-run when the balance's guest changes.
  void ApplyNetworkIdentity();

  // ---- the one responsive switch (D4) ----
  // Every destination declares a Narrow and a Wide visual state in markup; this
  // is the only thing that changes between them, and it runs on one SizeChanged
  // at window level rather than seven per-page handlers. AdaptiveTrigger would
  // have been the native mechanism and does not work here - see
  // kit::kWideBreakpointDip for what was measured.
  void ApplyBreakpoint();

  // ---- the persistent status strip ----
  // Built once, from kit::MakeStatusField, so the fields Advanced Mode adds
  // later (egress interface, rpc port, session mode, the raw pre-clamp
  // connection status) cost one more call each and no layout change.
  void BuildStatusStrip();
  // The Advanced-Mode flip's entrance and exit, pointed at a GROUP of surfaces
  // (the inspector group + the strip's advanced fields): the destination
  // crossfade's two halves (FadeDestinationIn / FadeDestinationOut) applied to
  // everything the flip reveals or hides at once, on ONE storyboard so the
  // group settles on the same frame. No-op when AnimationsEnabled() is false.
  void FadeAdvancedSurfaces(
      std::vector<winrt::Microsoft::UI::Xaml::UIElement> const& surfaces, bool fadeIn);
  // The fade-out's deferred half of a mode-OFF flip: the strip rebuild and the
  // connect page's Normal re-read run only once the exit completes (a surface
  // already removed cannot fade). Guarded on the mode STILL being off - a flip
  // back on inside the 120ms already rebuilt both.
  void CompleteAdvancedModeOff();
  // Writes the state field unconditionally. The three callers each decide
  // whether they are ALLOWED to write it (ApplyStatusStripConnection refuses a
  // signed-out push; the preview sample refuses nothing); this just renders.
  void RenderStatusState(winrt::hstring const& text,
                         urnw::colors::ThemeColor dot);
  // Re-renders the fields the strip owns itself (network, provider, traffic)
  // and gates the whole strip on there being a session to describe.
  void ApplyStatusStrip();
  // --preview-ui + URNETWORK_PREVIEW_SAMPLE only: one obviously synthetic
  // snapshot through the SAME apply path, so a POPULATED strip can be looked
  // at from a build with no account. Same two gates and the same log warning
  // as WalletPage's sample rows; touches no network and no stored state.
  void PreviewSampleStatusStrip();
  // --preview-ui AND URNETWORK_PREVIEW_SAMPLE, the two gates every synthetic
  // path in this window shares. Read in one place so they cannot drift.
  bool PreviewSampleRequested() const;


  // ---- referral crowning state ----
  // click handlers attach on first show, not per show, so they never stack
  bool referralCelebrationWired_ = false;
  winrt::Microsoft::UI::Xaml::Media::Animation::Storyboard referralAuraStoryboard_{nullptr};
  std::unique_ptr<urnw::kit::Snackbar> referralSnackbar_;
  std::shared_ptr<urnw::Onboarding> onboarding_;

  // ---- balance / plan (SubscriptionBalanceStore relay) ----
  void UpdateBalanceWarning();  // insufficient-balance InfoBar gating
  // The client limit notice's one writer (SetClientLimitNotice): title,
  // message, which buttons, open.
  void ApplyClientLimitNotice();
  std::optional<urnw::clientlimit::Notice> clientLimitNotice_;
  // its Get Pro (the upgrade flow, as the balance banner's), Manage devices
  // and Retry
  winrt::Microsoft::UI::Xaml::Controls::Button clientLimitUpgrade_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button clientLimitManage_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button clientLimitRetry_{nullptr};
  // The Pro features notice's one writer (SetProFeaturesNotice): title,
  // message, the special needs line, open. The sdk's MainPrompt it shows, with
  // the date it names.
  void ApplyProFeaturesNotice();
  urnw::profeatures::Notice proFeaturesNotice_;
  winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton proFeaturesProxyNeeds_{nullptr};
  // what the server reports of hosted proxies, applied again to the Settings
  // rows ApplyStrings builds
  urnw::profeatures::HostedProxies hostedProxies_;
  // The account sign-in notice's one writer, from the shared host's id (AuthLogoutNotice.h):
  // the account's own sign-in was refused while this device stays signed in and connected.
  // Open and shown, or closed and collapsed. Renders only a change.
  void ApplyAccountSignInNotice();
  std::string accountNoticeId_;
  // What the sign-in page says of the last sign-out, once.
  void ApplySignedOutNotice();
  // The low-data warning's one writer (SetLowDataWarning): its words and Get
  // Pro, open and shown, or closed and collapsed.
  void ApplyLowDataWarning();
  std::wstring lowDataWarningMessage_;
  // ---- a recovery phrase never confirmed as saved (owner decision 10) ----
  // The PhraseUnconfirmedNotice InfoBar's one writer: shown while signed in to
  // the account whose phrase is unconfirmed (SdkHost::RecoveryPhraseUnconfirmed),
  // with the line of Show recovery phrase's last failure in place of the
  // notice's own.
  void ApplyPhraseUnconfirmedNotice();
  // Show recovery phrase: the warning (seedphrase_show_warning), then the sdk's
  // regenerate. The server ends the old phrase as it makes the new one, so its
  // answer is the only copy: it waits in newPhrase_ while another sheet holds
  // the window, until the person says that it is saved. It is never written,
  // and each copy is wiped when it is done.
  winrt::fire_and_forget ShowRecoveryPhrase();
  void ShowPendingNewPhrase();
  winrt::fire_and_forget ShowRegeneratedPhrase();
  void RetryNewPhrase();
  void EndNewPhrase();
  winrt::Microsoft::UI::Xaml::Controls::Button phraseShowButton_{nullptr};
  // Show recovery phrase's call runs, or its phrase isn't saved yet: one at a
  // time
  bool regeneratingPhrase_ = false;
  std::string newPhrase_;
  // the network that newPhrase_ signs in to
  std::string newPhraseNetworkId_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer newPhraseRetry_{nullptr};
  // the account read again after a regenerate whose outcome was unknown,
  // before Show recovery phrase is offered again
  bool phraseRereading_ = false;
  void RereadAccountForPhrase();
  // the line its last failure left; "" for the notice's own
  winrt::hstring phraseNoticeLine_;
  winrt::Microsoft::UI::Xaml::Controls::Button lowDataWarningUpgrade_{nullptr};
  // A notice's Get Pro: the client limit notice's, the Pro features notice's
  // and the device list's. The upgrade sheet, after the in-place conversion
  // for a guest: the balance banner's upgrade path, which changes the plan and
  // never the provide mode. entryPoint and feature are the sheet's
  // paywall.shown (ShowUpgradeSheet).
  void OpenNoticeUpgrade(std::string entryPoint, std::string feature);
  // ---- the out-of-data upsell (DataPlanAlerts.h, D2 and D3) ----
  // A free network's way to Pro when its data is out (the out-of-balance
  // banner's Get Pro, the connect button's upgrade action) or low (the low
  // data notice's Get Pro): the welcome offer's page while the offer can be
  // redeemed, the regular trial (the upgrade sheet) otherwise; a guest converts
  // first. A network that never had the offer has it issued from out_of_data
  // meanwhile, and its price lands on the open plans: the tap never waits.
  // `blockedConnect`: a start connect the balance refused, whose trial
  // sheet says when the free data refreshes. `upsellTap`: the out-of-data
  // notice's own action, sent as upsell.out_of_data.tapped.
  void OpenOutOfDataUpsell(bool blockedConnect, bool upsellTap);
  // the upgrade sheet for the upsell's trial, with the blocked connect's mark
  // for this opening
  void ShowOutOfDataTrial(bool blockedConnect);
  // POST /onboarding/offer/issue from out_of_data, once a session, answered or
  // not; then the banner's shown event
  void IssueOutOfDataOffer();
  // the upsell's trial for an opening: its tapped event, then the sheet
  void OpenOutOfDataTrial(bool blockedConnect, bool upsellTap);
  // the welcome offer can be redeemed now (planalerts::OfferEligible)
  bool OutOfDataOfferEligible() const;
  // upsell.out_of_data.shown, once while the out-of-data banner is open, with
  // the plan and what it offers; a free network never issued the welcome
  // offer is issued it at this moment (D2), and the event waits for the answer
  void ObserveOutOfDataUpsell();
  // Buy data (D1, D3): https://ur.io/buy-data in the browser
  winrt::fire_and_forget OpenBuyData();
  // The banner's Buy data (the D3 addendum, planalerts::BuyDataDisconnectsFirst):
  // with nothing up it opens the page at once; with a tunnel up it disconnects
  // first, says so in BuyDataNotice, and opens the page once nothing is up or
  // at the cap (planalerts::BuyDataOpensNow, polled by buyDataTimer_).
  void BuyData();
  bool outOfDataUpsellShown_ = false;
  bool outOfDataIssuing_ = false;
  // ---- the data and plan alerts' notices (DataPlanAlerts.h, D4) ----
  // The DataLowNotice and ProEndingNotice InfoBars' one writer: their words,
  // open and shown, or closed and collapsed, from the balance and each one's
  // close for the UTC day (AppController); their alert.*.shown once a UTC day
  // per kind (P14).
  void ApplyDataPlanNotices();
  winrt::Microsoft::UI::Xaml::Controls::Button dataLowUpgrade_{nullptr};
  // A sign-in the client limit refused (ApplyAuthState): its device list, or,
  // with that list open, what a retry of the sign-in answered.
  void OfferSignInManageDevices(std::string const& error);
  // the open device list, or none
  std::shared_ptr<urnw::ManageDevicesSheet> manageDevicesSheet_;
  // The upgrade sheet, opened from entryPoint (URNET_PAYWALL_ENTRY_POINT_*)
  // and, for a Pro feature gate, about feature (URNET_PAYWALL_FEATURE_*,
  // else ""): its paywall.shown, once per opening.
  winrt::fire_and_forget ShowUpgradeSheet(std::string entryPoint, std::string feature);
  // A guest's purchase entry: the in-place conversion first, then `checkout`
  // once it is done and the network no longer reads as a guest
  // (GuestUpgradeContinuation).
  void DivertGuestToConversion(std::function<void()> checkout);
  urnw::GuestUpgradeContinuation guestUpgrade_;
  // This network adds a sign-in before it pays: a guest whose payment the
  // server refuses (GuestConversion.h). Every other guest pays first.
  bool SignsInFirst() const {
    return urnw::GuestSignsInFirst(balance_.guest, balance_.guestCanPay);
  }
  // Change to yearly (PlanChangeSheet.h), in the single-sheet gate. The
  // balance is read again once it has closed.
  winrt::fire_and_forget ShowPlanChange();
  std::shared_ptr<urnw::PlanChangeSheet> planChangeSheet_;
  // A guest that has paid is asked to add a sign-in: right after the payment
  // and at every start until one is added (the sdk's request, in
  // subscriptionState.asksGuestSignIn). As soon as no other sheet, no
  // onboarding and no celebration holds the window.
  void OfferGuestSignIn();
  winrt::fire_and_forget ShowGuestSignIn();
  // Its button: the conversion, on the code of an email or phone added before
  // whose code was never entered.
  void OpenGuestSignIn();
  // tries the request again while something else holds the window
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer guestSignInRetry_{nullptr};
  winrt::fire_and_forget ShowRedeemSheet();
  winrt::fire_and_forget ShowDataInfoSheet();
  // ---- the crash reports' question (CrashReports.h) ----
  // In the single-sheet gate. Send sends; every other way the user closes it is
  // Don't send.
  winrt::fire_and_forget ShowCrashQuestion();
  // while it is on screen
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog crashQuestion_{nullptr};
  // the app took it away unanswered (OfferCrashQuestion, CloseSheetsForHide)
  bool crashQuestionWithdrawn_ = false;
  // asks again while something else holds the window
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer crashQuestionRetry_{nullptr};
  // ---- the in-app re-engagement's welcome back (WelcomeBackSheet.h) ----
  // The sheet, in the single-sheet gate; once it has closed, its Connect is
  // the app's one-tap connect and its Something else the feedback page.
  winrt::fire_and_forget ShowWelcomeBackSheet(urnet::ReengageWelcomeBack welcomeBack);
  std::shared_ptr<urnw::WelcomeBackSheet> welcomeBackSheet_;
  // the welcome back opened in this presentation of the window: the
  // product-updates prompt waits for the next (SetPresentationActive resets it)
  bool welcomeBackShown_ = false;
  // ---- the offer to connect automatically (ReengageInApp.h) ----
  // After a connection, once in the life of the installation: the sdk says
  // whether to make it. Asked once a connection, on its first stats push with
  // nothing else over the window.
  void OfferAutoConnect();
  // In the single-sheet gate. Only its Turn on turns anything on.
  winrt::fire_and_forget ShowAutoConnectOffer();
  // the sdk was asked for the connection that is up
  bool autoConnectAsked_ = false;
  // ---- the product-updates prompt (ProductUpdatesPromptSheet.h) ----
  // The sheet, in the single-sheet gate; once it has closed, its Open Settings
  // is Settings at the product-updates row (OpenProductUpdatesSettings).
  winrt::fire_and_forget ShowProductUpdatesPrompt();
  // Settings, with the prompt's visit begun (SettingsPage::BeginProductUpdatesPromptVisit).
  void OpenProductUpdatesSettings();
  std::shared_ptr<urnw::ProductUpdatesPromptSheet> productUpdatesPromptSheet_;
  // the prompt's preferences read is out
  bool productUpdatesPromptAsking_ = false;

  // ---- the in-app service manager (beta spec §3) ----
  // The window owns the ONE snapshot every service-setup surface reads —
  // the Connect banner and the Settings uninstall row — on the same
  // one-derivation principle as UpdateBalanceWarning: two surfaces reading
  // two classifications would eventually disagree about the same SCM.
  //
  // Classify runs off-thread (SCM + file-version reads) and lands back here
  // through the dispatcher; the elevated verbs end with their OWN
  // re-classification, so refreshes started while one is in flight are
  // dropped rather than raced against it.
  void ApplyServiceSetup();  // fan the snapshot out to the pages
  winrt::fire_and_forget RefreshServiceSetup();
  winrt::fire_and_forget BeginServiceSetupAction();  // the banner's one click

  // ---- the update checker (beta spec §5) ----
  // Same one-snapshot shape as the service manager above, but the AUTHORITY
  // lives in AppController's UpdateChecker (checks run with the window closed —
  // this window does not even exist until the first tray click). The ctor
  // binds the checker's handler, then REPLAYS Current(), the standing-value
  // contract SdkHost::CurrentAdvancedMode documents; this member is only the
  // UI-thread copy the render reads.
  void ApplyUpdateChecker();  // fan the snapshot out to the pages
  void OnUpdateBannerAction();  // Update / retry, or re-reveal the manual zip

  // The window's surfaces that bake a color where no live brush reaches (the
  // peers list's fade, a gradient), drawn again at each change of theme
  // (Theme.h) through themeSurfaces_.
  void ApplyThemeSurfaces();
  urnw::theme::Subscription themeSurfaces_;

  std::unique_ptr<urnw::LoginPage> login_;
  std::unique_ptr<urnw::ConnectPage> connect_;
  std::unique_ptr<urnw::NetworkPage> network_;
  std::unique_ptr<urnw::AccountPage> account_;
  std::unique_ptr<urnw::WalletPage> wallet_;
  std::unique_ptr<urnw::SettingsPage> settings_;
  std::unique_ptr<urnw::ReferralsPage> referrals_;
  bool referralsOpen_ = false;  // the Refer and earn page is up in Account's place
  std::unique_ptr<urnw::SessionsPage> sessions_;
  bool sessionsOpen_ = false;  // the Sessions page is up in Account's place
  std::unique_ptr<urnw::ApiKeysPage> apiKeys_;
  bool apiKeysOpen_ = false;  // the API keys page is up in Account's place
  std::unique_ptr<urnw::LicensesPage> licenses_;
  std::unique_ptr<urnw::DeveloperPage> developer_;
  // The last nav tag OnNavSelectionChanged applied; the destination-swap fade
  // plays only when this actually changes (a SameItem re-selection plays none).
  winrt::hstring currentTag_{L""};
  urnw::sidecar::Sight sidecarSight_;  // SetSidecarSight's last word
  // while a sidecar page shows a secret, and a moment after (LeaveOutOfCapture)
  std::unique_ptr<urnw::btkeyplatform::CaptureExclusion> sidecarCapture_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer sidecarCaptureEnds_{nullptr};
  // The five-section shell while the sidecar's gate is open, else null
  // (OnSidecarChanged). `sidecarShown_` is set before it is made: the navigation is
  // the shell's from then on.
  std::shared_ptr<urnw::sidecar::SidecarShell> sidecarShell_;
  // ---- the compute balance (Sidecar/Areas/Compute/ComputeBar.h) ----
  // Its page, from a bar of it: over the destination in the shell, or by itself where the
  // introduction covers that. Without a shell there is neither. `returned` runs once Back
  // has closed it.
  void OpenComputeBalance(std::function<void()> returned);
  void OpenComputePage(urnw::sidecar::Areas::Factory const& make, std::function<void()> returned);
  void CloseComputePage(bool returns);
  std::shared_ptr<urnw::sidecar::compute::ComputeBar> accountComputeBar_;
  std::shared_ptr<urnw::sidecar::LonePage> computePage_;
  std::function<void()> computeReturned_;
  std::shared_ptr<urnw::sidecar::LonePage> teamRepairPage_;
  std::function<void()> teamRepairReturned_;
  void CloseTeamRepair();
  bool sidecarShown_ = false;
  // Over the sign-in page while nobody is signed in: what this computer still keeps of an
  // account or a team that was deleted (Areas/Account/DeletedNetworkPane.h). The sign-in
  // page goes from sight while that has something to say.
  std::unique_ptr<urnw::sidecar::account::DeletedNetworkPane> deletedNetwork_;
  // What earlier sign-ins left on this computer, and its erase, on the sign-in page
  // (Areas/Account/LeftDataPane.h).
  std::unique_ptr<urnw::sidecar::account::LeftDataPane> leftData_;
  bool signedOut_ = false;
  void ApplyLeftData();
  void ApplyDeletedNetwork(bool signedOut);
  // This computer is being cleared of a network that was just deleted: over the whole
  // window, with nothing to press.
  void ApplyErasing();
  winrt::Microsoft::UI::Xaml::FrameworkElement erasing_{nullptr};
  std::shared_ptr<urnw::sidecar::kit::Column> erasingWords_;
  void ApplyLoginRoot();
  // `closed` runs on Back too, and as the device is signed out. False, with nothing shown and
  // `closed` dropped, where one is open already or a sheet is.
  bool OpenAccountSignIn(const char* whyKey, std::function<void(bool kept)> closed);
  void CloseAccountSignIn(bool kept);
  // What stands over the sign-in's page: the introduction, and the compute balance's page over
  // it. Shown again they are as they were.
  void ShowOverSignIn(bool shown);
  // the sign-in page is open for the account of a device that stays signed in
  bool accountSignInOpen_ = false;
  std::function<void(bool kept)> accountSignInClosed_;

  // balance / plan state (UI thread only; pushed by the store via AppController)
  urnw::BalanceSnapshot balance_;
  urnw::BalancePollState balancePoll_;
  std::unique_ptr<urnw::UsageBar> accountUsageBar_;
  bool insufficientBalance_ = false;  // last ContractStatus push
  bool balanceExhausted_ = false;     // SetBalanceExhausted
  urnw::balance::RecoveryState balanceRecovery_;  // SetBalanceRecovery
  bool dataLimit_ = false;                        // SetDataLimit
  // the warning InfoBar's Cancel, shown while a refused start waits
  winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton balanceRecoveryCancel_{nullptr};
  // the banner's Get Pro and Why?, which a data limit has no use for
  winrt::Microsoft::UI::Xaml::Controls::Button balanceUpgrade_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton balanceWhy_{nullptr};
  // the banner's Buy data and Redeem a data code (D3): a Pro plan's at its
  // data limit, in place of Get Pro and Why?
  winrt::Microsoft::UI::Xaml::Controls::Button balanceBuyData_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton balanceRedeem_{nullptr};
  // Buy data's wait for its disconnect (BuyData): the poll, and how long it
  // has waited
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer buyDataTimer_{nullptr};
  int64_t buyDataWaitedMillis_ = 0;
  // the banner's Disconnect, shown while it has a session to end
  winrt::Microsoft::UI::Xaml::Controls::Button balanceDisconnect_{nullptr};
  std::shared_ptr<urnw::UpgradeSheet> upgradeSheet_;
  std::shared_ptr<urnw::RedeemCodeSheet> redeemSheet_;
  std::shared_ptr<urnw::DataInfoSheet> dataInfoSheet_;
  // the crypto rows of the Account plan pane (CryptoPayViews.h): does not
  // renew, the term notice, payment in progress
  std::unique_ptr<urnw::CryptoAccountRows> cryptoAccount_;
  // The refund code of the invoice the store holds, kept for it from every
  // state the store publishes, before anything dismisses the invoice
  // (OnCryptoInvoiceChanged; cryptopay::KeptRefundCode). Never logged.
  urnw::cryptopay::KeptRefundCode cryptoRefundKept_;
  // A coin's invoice credited with no upgrade sheet on it, with its refund
  // code (cryptopay::PaidAwayAction::ShowSuccess): the success sheet still to
  // open, while another sheet holds the window (ShowPendingCryptoPaidSuccess).
  // An empty code: none pending.
  urnw::cryptopay::CryptoInvoiceView pendingPaidInvoice_;
  std::string pendingPaidRefundCode_;
  // tries the pending success sheet again while another sheet holds the window
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer paidSuccessRetry_{nullptr};
  // the Pro celebration held while a refund code shows (OnBalance,
  // ReleaseProCelebration; cryptopay::ProCelebrationHold)
  urnw::cryptopay::ProCelebrationHold proCelebrationHold_;
  // set only while OpenUpgradeForBlockedConnect runs: ShowUpgradeSheet reads it
  // before its first suspension
  bool upgradeForBlockedConnect_ = false;

  // The Pro celebration (ProCelebration.h): the confetti canvas and the
  // mosaic host at the bottom of MainWindow.xaml. Plays once at the free -> Pro flip, and
  // on a tap of the Account plan label while Pro.
  std::unique_ptr<urnw::ProCelebrationFlight> proCelebration_;
  bool proPlanTapWired_ = false;

  bool sheetOpen_ = false;  // only one ContentDialog can show at a time
  std::shared_ptr<urnw::ConnectionRegionSheet> connectionRegionSheet_;
  urnw::connection_region::PromptEnd regionPromptEnd_;
  bool regionPromptWired_ = false;
  // ---- the device clock message (NoteDeviceClock) ----
  urnw::device_clock::Notice deviceClockNotice_;
  // RegionPromptBar shows the device clock message, in place of the
  // can't-reach prompt; its action is hidden and tapping it opens the date and
  // time settings
  bool regionPromptShowsClock_ = false;
  bool deviceClockTapsWired_ = false;
  // the message, worded for this skew
  std::wstring deviceClockText_;
  int64_t deviceClockTextSkew_ = 0;
  void WireDeviceClockTaps();
  std::wstring const& DeviceClockText(int64_t skewMillis);
  void OpenDateTimeSettings();
  // --preview-ui: the home view is pinned regardless of auth state
  bool previewUi_ = false;

  // ---- service manager state (UI thread only) ----
  urnw::ServiceSetup::Snapshot serviceSetup_;
  // a Classify is already on a worker; window activation fires refreshes on
  // every focus change, and one truth-teller at a time is plenty
  bool serviceProbeInFlight_ = false;

  // ---- update checker state (UI thread only; see ApplyUpdateChecker) ----
  urnw::UpdateChecker::Snapshot updateSnapshot_;

  // ---- status strip state (UI thread only) ----
  urnw::kit::StatusField statusState_;     // dot + the connection wording
  urnw::kit::StatusField statusNetwork_;
  urnw::kit::StatusField statusProvider_;
  urnw::kit::StatusField statusTraffic_;
  // ---- the strip's ADVANCED density (D5) ----
  // Four more fields, four more MakeStatusField calls and no layout change,
  // which is exactly what the strip was built as a horizontal panel of fields
  // for. Present only while Advanced Mode is on; BuildStatusStrip rebuilds.
  urnw::kit::StatusField statusMode_;      // session mode: tunnel / rpc-only
  urnw::kit::StatusField statusRoutes_;    // are routes+DNS actually installed
  urnw::kit::StatusField statusRpcPort_;   // the service rpc endpoint
  urnw::kit::StatusField statusRaw_;       // the PRE-CLAMP connection status
  // The standing "Advanced" tag at the end of the strip while the mode is on,
  // in the action blue (kToggleAccent #638BFC) - NOT the lime kAccent, which is
  // the earnings/premium colour. In statusAdvancedParts_, so the breakpoint
  // drops it with the four above before the strip can overflow.
  urnw::kit::StatusField statusAdvancedPill_;
  // The last TunnelStatus, for the three advanced fields that read it. Cached
  // because the strip is rebuilt on a mode change, which is not a tunnel event:
  // without this a rebuild would show three blanks until the service next
  // happened to push, and on a settled session that is never.
  std::string statusRpcHostPort_;
  urnw::proto::StartMode statusSessionMode_ = urnw::proto::StartMode::Tunnel;
  bool statusRoutesInstalled_ = false;
  bool statusHeldForReconnect_ = false;
  // Routes installed and DNS applied are SEPARATE facts: the tunnel can carry
  // traffic while its resolvers never took, in which case queries either leave
  // in the clear or fail closed depending on whether the firewall is up. The
  // Routes field says which, instead of a bare "on" over a half-applied tunnel.
  bool statusDnsApplied_ = false;
  // "off" | "armed" | "connected" — whether leak prevention is actually in
  // force. Off while connected is what a failed or unelevated install looks
  // like, and it is not the same as protected.
  std::string statusWfpState_ = "off";
  // #41: the last teardown's reason and whether another one is being counted
  // down to. Empty and false are the pre-#41 readings, which render exactly as
  // this app always has — absent means unchanged.
  std::string statusStopReason_;
  bool statusFailsafeArmed_ = false;
  // serviceKeepsStopping() above
  bool serviceKeepsStopping_ = false;
  // LiveStats' pre-clamp reading, likewise cached across a rebuild.
  std::string statusRawConnection_;
  // What RenderStatusState last drew. The state field is written by callers that
  // are ALLOWED to write it (and the preview sample pins itself), so a rebuild
  // that did not replay it would blank the one field the strip is named after
  // until the next push — which under a pinned preview sample never comes. Same
  // lesson as sessionFailure_, one layer up.
  winrt::hstring statusStateText_;
  urnw::colors::ThemeColor statusStateDot_{};
  // Everything after the state field, hidden as a group when there is no
  // session: three captions over three blanks says less than one honest line.
  std::vector<winrt::Microsoft::UI::Xaml::UIElement> statusSessionParts_;
  // D5: the Advanced four and their separators, tracked separately so the
  // breakpoint can drop exactly those. They are in statusSessionParts_ as well
  // (they are session facts, so signing out must hide them too); this is the
  // narrower handle for the width rule.
  std::vector<winrt::Microsoft::UI::Xaml::UIElement> statusAdvancedParts_;
  // The strip floor's handle (kStatusStripTrafficFloorDip): the traffic field
  // and its separator, tracked separately exactly like the advanced four above
  // - and likewise ALSO in statusSessionParts_, so a sign-out still hides them.
  // The field that silently clips at a narrow window is always the rightmost
  // one, and a status line must never silently clip.
  std::vector<winrt::Microsoft::UI::Xaml::UIElement> statusTrafficParts_;
  std::string statusNetworkName_;
  bool statusGuest_ = false;
  // the identity ApplyAuthState read from the jwt, for ApplyNetworkIdentity
  bool identityLoggedIn_ = false;
  bool identityShown_ = false;
  std::string identityNetworkName_;
  bool identityJwtGuest_ = false;
  bool identityPro_ = false;
  bool statusSignedIn_ = false;
  bool statusConnected_ = false;
  // the connect.first memory key NoteConnected last asked about: every stats
  // push while connected comes there, and one ask a network is enough
  std::string firstConnectAsked_;
  std::string statusLocationName_;
  int64_t statusDownBps_ = 0;
  int64_t statusUpBps_ = 0;
  // the sample above owns the strip's values: the real relays keep running
  // (there is no session, so they push emptiness) and must not overwrite it
  bool statusSamplePinned_ = false;
  // last state ApplyBreakpoint drove, so a resize that does not cross the
  // breakpoint costs nothing (SizeChanged fires on every pixel of a drag)
  // ---- Advanced Mode (D5) ----
  // Seeded from SdkHost::CurrentAdvancedMode() in the ctor and written only by
  // ApplyAdvancedMode. See the accessor above.
  bool advancedMode_ = false;

  bool wideLayout_ = false;
  // The second breakpoint (kUltraWideDip). It gates nothing of its own - the
  // log line names it - but it is an APPLIED state, so the early-out still has
  // to test it or a drag across 1800 would leave the log one state stale.
  bool ultraLayout_ = false;
  // Home's third-pane gate (kConnectThreePaneContentDip), which is NOT `wide`
  // any more: it is wider, so a drag across it with `wide` and `ultra` both
  // unchanged must still re-run the layout. Same early-out rule as ultraLayout_.
  bool connectThreeLayout_ = false;
  // The rest of ApplyBreakpoint's gates, one stored state each under the same
  // early-out rule as ultraLayout_: Home's 640 fold and the window-read
  // 900/1500/1900 gates of Earnings, Account and Settings. They went untracked
  // and the gap was visible live: a drag that crossed only one of them left
  // that destination's panes in whatever layout an older size had decided.
  bool twoPanesLayout_ = false;
  bool earningsThreeLayout_ = false;
  bool earningsTwoLayout_ = false;
  bool accountFourLayout_ = false;
  bool accountThreeLayout_ = false;
  bool accountTwoLayout_ = false;
  // Settings' About-pane gate (1400dip of window) came in with the upstream
  // merge; it joins the same tracked set rather than reintroducing the gap.
  bool settingsThreeLayout_ = false;
  bool settingsTwoLayout_ = false;
  // The status strip's floor gate (kStatusStripTrafficFloorDip), one applied
  // state under the same early-out rule as the rest: a drag that crosses only
  // the floor must still re-run the layout, or the traffic field keeps
  // whichever visibility an older size decided.
  bool stripTrafficLayout_ = false;
  bool breakpointApplied_ = false;

  // ---- the fold doors (docs/superpowers/2026-09-29-fold-doors-design.md) ----
  // A foldable pane must not own content with no second door, and no builder in
  // scope is build-twice-safe (every one keeps handler/render state in members),
  // so the fold REPARENTS the pane's existing rows into a fold host in the pane
  // that survives the gate - a named element keeps every member-field reference
  // and handler across the move. FoldHome is where one such element sits while
  // its pane is open: the parent (a Panel - index into its Children - or, for
  // the extender host, the ScrollViewer whose Content it is) recorded before the
  // first fold, so a widening restore puts every row back EXACTLY, not near.
  struct FoldHome {
    winrt::Microsoft::UI::Xaml::DependencyObject parent{nullptr};
    uint32_t index = 0;
  };
  bool foldHomesRecorded_ = false;
  FoldHome protocolNetworkHome_;
  FoldHome pointsNetworkHome_;
  FoldHome dataRankingHome_;
  FoldHome walletTransportHome_;
  FoldHome walletPaneCFoldHome_;
  FoldHome accountUpgradeHome_;
  FoldHome redeemRowHome_;
  FoldHome accountPlanExtraHome_;
  FoldHome accountExtenderHome_;
  void RecordFoldHomes();
  // The earnings fold: pane C's rows <-> WalletPaneCFold (earningsThree), and the
  // host itself <-> the ledger's foot strip (earningsTwo, the note's option i).
  void ApplyWalletFold(bool earningsThree, bool earningsTwo);
  // The account folds: the plan pane's action rows (accountTwo) and the whole
  // extender section (accountThree) <-> their fold hosts in pane B.
  void ApplyAccountFold(bool accountThree, bool accountTwo);
};

}  // namespace winrt::URnetwork::implementation

namespace winrt::URnetwork::factory_implementation {
struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow> {};
}  // namespace winrt::URnetwork::factory_implementation
