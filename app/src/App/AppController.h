// Owns the app's runtime: the SdkHost (DeviceRemote/session), the tray icon, and
// the main window. Subscribes to SDK auth/tunnel state and fans it out to the
// tray and window, marshaling onto the UI thread via the DispatcherQueue.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.Windows.AppLifecycle.h>

#include "AppLifetime.h"
#include "AuthLogoutNotice.h"
#include "BalanceGate.h"
#include "CryptoInvoice.h"
#include "FailsafeNotice.h"
#include "InstanceHandover.h"
#include "ProFeaturesNotice.h"
#include "ReengageReminders.h"
#include "SdkHost.h"
#include "Sidecar/Areas/Bot/LeftOpenNotice.h"
#include "Sidecar/Areas/Burner/BrowserWatch.h"
#include "Sidecar/Areas/Bot/ProviderNotices.h"
#include "Sidecar/Areas/Programs/ProgramNotices.h"
#include "Sidecar/Host/SidecarHost.h"
#include "SlowInternet.h"
#include "StatsReadOrder.h"
#include "TapHold.h"
#include "TeamSignIn.h"
#include "SubscriptionBalance.h"
#include "Top200ClaimPresentation.h"
#include "TrayConnectionState.h"
#include "TrayIcon.h"
#include "UpdateChecker.h"

namespace winrt::URnetwork::implementation {
struct MainWindow;
}

namespace urnw {

class AppController {
 public:
  // Constructed on the UI thread (captures its DispatcherQueue).
  AppController();
  ~AppController();

  void Start();
  // End the app, once: the first call wins and every later one returns at
  // once. Every ending stops the app's own work and exits; the tray menu's
  // Quit also stops the tunnel and the provider in the service, after the
  // window and the tray are gone (AppLifetime.h, SdkHost::Quit). UI thread.
  void Shutdown(lifetime::Ending ending);

  SdkHost& sdk() { return sdk_; }
  // The app's sidecar and the gate over its screens, closed as the app ships
  // (Sidecar/Host/SidecarHost.h).
  sidecar::SidecarHost& sidecarHost() { return sidecar_; }
  // The web browsers that ask to use Burner (Sidecar/Areas/Burner/BrowserWatch.h).
  const std::shared_ptr<sidecar::burner::BrowserWatch>& browserWatch() const { return browserWatch_; }
  // The sign-in through a Team's own identity provider, of the sign-in screen.
  TeamSignIn& teamSignIn() { return teamSignIn_; }
  // The subscription balance / plan store (fetch + polling; Phase 1 keystone).
  SubscriptionBalanceStore& balance() { return balance_; }
  // The session's crypto invoice (CryptoInvoice.h): opened at sign-in,
  // resumed at launch, run only while an invoice is on screen.
  CryptoInvoiceStore& cryptoInvoice() { return cryptoInvoice_; }
  // The update checker (beta spec §5). Owned here, not by the window: checks
  // run on launch and every 6 hours whether or not the tray was ever clicked,
  // and the window that renders the banner may not exist yet.
  UpdateChecker& updates() { return updates_; }

  // Route a urnetwork:// URI: the wallet-connect callback and the Google and
  // Apple returns into the SdkHost, the campaign emails' links into the window.
  // Every link brings the app forward so the result is visible. UI thread only.
  void HandleDeepLink(const std::string& url);

  // Act on a launch, this instance's own or one redirected to it: route its
  // deep link, open the window for the user's launch, or leave an autostart in
  // the tray (instance::ActionFor). UI thread only.
  void ServeLaunch(const instance::LaunchRequest& request);

  // Show/position the main window; anchor != nullptr positions it near the tray
  // (left-click flyout behavior), otherwise it centers. Reached from the tray's
  // window procedure, so this is the catching wrapper around ShowWindowImpl —
  // an exception must not unwind out of a WndProc.
  void ShowWindow(const POINT* anchor = nullptr);
  void HideWindow();

  // The banner's Cancel (and every gesture that takes the connect into the
  // user's own hands): a connect waiting on the balance is not run by itself
  // any more (BalanceGate.h, BalanceRecovery). UI thread.
  void ClearBalanceRecovery();

  // The client limit notice's Retry (ClientLimitNotice.h): the session device
  // dials the platform again now instead of at the end of its hold
  // (SdkHost::RetryClientLimit, which the sdk paces). UI thread.
  void RetryClientLimit();

  // ---- the network's Pro features in use (ProFeaturesNotice.h) ----
  // The main window's notice's Close: the sdk withdraws it while its prompt
  // stays the same (ProFeaturesViewController.dismissMainNotice). UI thread.
  void DismissProFeaturesNotice();
  // The network's proxies read again (ProFeaturesViewController.refresh), as
  // after the device list closed. Nothing while signed out. UI thread.
  void RefreshProFeatures();
  // What the server reports of hosted proxies (ProFeaturesNotice.h), as the last
  // snapshot said. UI thread.
  const profeatures::HostedProxies& HostedProxies() const { return hostedProxies_; }

  // Settings > General: "Notify me when my internet is slow", whether the tray
  // posts its one balloon per slow episode (SlowInternet.h). A preference of
  // this installation, in app_prefs.json beside Advanced Mode, default on:
  // read once at Start and kept here, its one reader. UI thread.
  bool SlowInternetNotify() const { return slowNotify_; }
  void SetSlowInternetNotify(bool on);
  // Settings > General: "Trial reminder", whether the app posts the free
  // trial's reminder (SubscriptionState.h). A preference of this installation,
  // in app_prefs.json beside Advanced Mode, default on: read once at Start and
  // kept here. A change applies the sdk's plan for the reminder at once. UI
  // thread.
  bool TrialReminderOn() const { return trialReminderOn_; }
  void SetTrialReminderOn(bool on);
  // Settings > General: "Data and plan alerts", whether the tray posts the low
  // data and Pro ending notifications (DataPlanAlerts.h). A preference of this
  // installation, in app_prefs.json beside Advanced Mode, default on: read once
  // at Start and kept here. The notices in the window show either way. UI
  // thread.
  bool DataPlanAlertsOn() const { return dataPlanAlertsOn_; }
  void SetDataPlanAlertsOn(bool on);
  // The low data notice (DataPlanAlerts.h DataLowNoticeShows): whether it was
  // closed today, and its close button, which puts it away for the rest of the
  // UTC day. The Pro ending notice's the same (ProEndingShows): the UTC day it
  // was closed, kept across restarts. UI thread.
  bool DataLowNoticeClosedToday() const;
  void CloseDataLowNotice();
  std::optional<int64_t> ProEndingNoticeClosedDay() const { return proEndingClosedDay_; }
  void CloseProEndingNotice();
  // A notice in sight counts its alert.*.shown event: true the first time each
  // UTC day for each kind, which it records (DataPlanAlerts.h AlertShownCounts,
  // P14). The caller sends the event only then. UI thread.
  bool CountDataLowShown();
  bool CountProEndingShown();
  // Settings > General's "Connection reminders": the in-app re-engagement's
  // switch (ReengageInApp.h), the sdk's, kept per network space and on unless
  // the user turned it off; a change reschedules the reminders. UI thread.
  bool ConnectionRemindersEnabled();
  void SetConnectionRemindersEnabled(bool on);
  // The one-tap Bittensor key's one reminder (the sdk's Reminder, posted by
  // Earnings): the tray's notification, which Windows shows as a toast. Its
  // click opens Earnings with the Key screen. True once it went out.
  bool PostBittensorKeyReminder();
  // Earnings with the Key screen: the reminder's click, and Back up first.
  void OpenEarningsKeyScreen();
  // Earnings with the Top 200 screen: its notification's click.
  void OpenTop200Screen();

  // What the sign-in page says about the sign-out the server made, once
  // (AuthLogoutNotice.h): the window takes it whenever it shows that page,
  // so a window opened after the sign-out still says it. UI thread.
  authlogout::Notice TakeSignedOutNotice() { return signedOutNotice_.Take(); }
  // The Team that Notice::LeftTeam speaks of.
  const std::string& leftTeam() const { return signedOutNotice_.team(); }
  // The person's account or team was deleted from here, and the server said so: the
  // sidecar erases what this computer kept of it, while the sign-in is still there to
  // ask with, and then the app signs out. `done` runs right before that, at once where there
  // is no sidecar. A page that waits for it may be gone by then. `signIn` is what
  // DeletionSent gave: where somebody else signed in since, nothing is erased and only
  // `done` runs. The network may be another than that sign-in's: somebody signed in to a
  // Team deletes their account with their personal network. UI thread.
  void SignOutOfDeletedNetwork(std::optional<std::uint64_t> signIn, const std::string& networkId,
                               std::function<void()> done);
  // That deletion's request goes out now: the server's report that it ended the sign-in
  // waits for the answer. Gives the sign-in that sends it. UI thread.
  std::optional<std::uint64_t> DeletionSent() {
    deletion_.Sent();
    return sidecar_.signIn();
  }
  // The person confirmed here that the Team they are signed in to is deleted. What comes
  // back hears, on any thread and whether or not the page still stands, that the server
  // did it: this computer erases what it has of the Team and signs out, unless somebody
  // else signed in meanwhile. The server's report that it ended the sign-in counts as that
  // answer too. UI thread.
  std::function<void(std::string networkId)> DeletingTeam(const std::string& networkId);
  // The server refused it. UI thread.
  void TeamNotDeleted() { deletingTeam_.clear(); }
  // The person confirmed on the Team page that they leave the Team `networkId`, called
  // `name`. The answer is for the sdk, on any thread, once they are out: this sign-in ends,
  // and what this computer keeps of the Team stays as at any other sign-out.
  std::function<void(std::string networkId)> LeavingTeam(const std::string& networkId, const std::string& name);
  // It was refused, or nobody answered. True where the report that waited says the account
  // is gone all the same; any other report signs out now, as it would have. UI thread.
  bool DeletionFailed();
  // The Sessions page is signing this app's own session out (a confirmed
  // sign-out of the current session): the app's sign-out follows however the
  // sdk reports the rejection (OnAccountSignInRequired), with no notice. UI
  // thread; a sign-in or a sign-out forgets it.
  void NoteOwnSessionSignOut() { ownSessionSignOut_ = true; }
  // The main window's account sign-in notice was closed (its close button):
  // it does not come back on the next show, only for the next refusal. UI
  // thread.
  void DismissAccountSignInNotice();
  // The main window's low-data warning was closed (its close button): it does
  // not come back on the next show, only with the sdk's next warning. UI
  // thread.
  void DismissLowDataWarning();

 private:
  void ShowWindowImpl(const POINT* anchor);
  // AppWindow.Changed relay: notices a move or resize the user made.
  void OnWindowPlacementChanged();
  void SavePlacement();
  // Record the rect we just applied ourselves, so the relay can ignore it.
  void NoteAppliedPlacement();
  // Re-read IsIconic into windowMinimized_. Called from Window.VisibilityChanged
  // (minimize and restore both raise it) and before the reconcile on show.
  void SyncWindowMinimized();
  void OnAuthState(AuthState state, const std::string& error);
  // The server rejected the stored sign-in (SdkHost's auth-invalid handler,
  // marshalled here with the cause its listener read): the app signs out,
  // once for the Api's and the device's reports of one rejection, and none
  // for a report behind a sign-out already done (AuthLogoutNotice.h).
  void OnAuthInvalid(const std::string& cause);
  // The server refused the account's own sign-in while this device's client
  // stays signed in (SdkHost's account sign-in handler, marshalled here with
  // the cause its listener read): the main window's notice, in that cause's
  // words, and nothing signs out or disconnects; but the app signs out, with
  // no notice, for its own session signed out from Sessions
  // (AuthLogoutNotice.h AccountSignInStepFor, AccountSignInNoticeFor).
  void OnAccountSignInRequired(const std::string& cause);
  // The account sign-in notice's one writer: kept here and pushed to the
  // window while it presents, resynced on show (ReconcileWindowPresentation).
  void SetAccountSignInNotice(authlogout::AccountSignInNotice notice);
  void OnTunnelState(const proto::TunnelStatus& status);
  void OnStats(const LiveStats& stats);
  // The device's transport delay as SdkHost pushed it (nullopt: unavailable):
  // the tray's dwell observes it, and the window's pill follows it while the
  // window presents.
  void OnTransportDelay(std::optional<slow::Reading> reading);
  // The dwell's next presentation (SlowInternet.h), from the last reading and
  // the tray's facts: a reading counts only signed in with the tunnel up, and
  // anything else starts the dwell over. Arms the dwell's timer, and the
  // numbers' refresh while the tray says slow.
  void ObserveSlowInternet();
  // ---- the client limit hold (ClientLimitNotice.h) ----
  // The session device's client limit status as SdkHost pushed it (nullopt: no
  // session, or its remote is down).
  void OnClientLimit(std::optional<clientlimit::Reading> reading);
  // The notice the window shows, and the tray's notice as the sdk's tracker
  // decides it, from the last reading and whether a connection is requested.
  // After every push of either; never a disconnect.
  void ObserveClientLimit();
  // ---- the in-app re-engagement (ReengageInApp.h) ----
  // The welcome back, asked of the sdk once per run, at the first moment the
  // signed-in window is on screen and the service has said whether the tunnel
  // is up (a tunnel up at the start is recorded as a connection first, which
  // the sdk reads as no absence at all).
  void ObserveWelcomeBack();
  // The product-updates prompt at each return of the signed-in window to the
  // foreground. The run's first presentation asks through the welcome back,
  // which offers the prompt when it shows nothing (MainWindow::OfferWelcomeBack).
  void ObserveProductUpdatesPrompt();
  // What the tray does for one of the tracker's actions.
  void ApplyClientLimitTray(const std::string& action);
  // The window's copy of the notice (visible window only; resynced on show).
  void PublishClientLimit();
  // The user is not looking at the window: hidden to the tray, minimized, or
  // behind another app's.
  bool InBackground() const;
  // ---- the low-data warning (sdk LowDataWarningForBalance) ----
  // A warning the balance store reported: its words for the window's notice,
  // and the tray's notification while the window is in the background. It
  // only informs; never a disconnect.
  void OnLowDataWarning(urnet::LowDataWarning const& warning);
  // New data arrived since the warning showed: it is over, in the window and
  // in the tray.
  void OnLowDataWarningEnded();
  // ---- the data and plan alerts (DataPlanAlerts.h) ----
  // Each balance the store publishes: the tray's notification for low data
  // (a free plan, at most once a local day, while the window is out of sight)
  // and for a Pro that ends without renewing (once per end), with the switch
  // on and Windows letting the app's notifications show. The notices
  // themselves are the window's, from the same snapshot.
  void ObserveDataPlanAlerts(BalanceSnapshot const& snapshot);
  // The window's copy of the notice (visible window only; resynced on show).
  void PublishLowDataWarning();
  // ---- the hotspot proxy's join notification (sdk PROXY-DEVICES.md) ----
  // A join the sdk says to notify (Notify: the setting on, and not a rejoin):
  // the tray's notification, window or not, naming the device. Its click
  // routes the event's link as a protocol activation's is (HandleDeepLink):
  // Settings with the Hotspot proxy sheet, on the device.
  //
  // The tray's, as every notification of this app is. Windows shows one tray
  // notification at a time and gives it no id of its own, so the event's
  // NotificationTag cannot be applied: a device that joins again posts a new
  // one rather than replacing its last. A toast with a Tag and a Group (the
  // Windows App SDK's AppNotificationManager) would replace it, but in this
  // unpackaged, self-contained app that means registering a COM activator and
  // an app user model id at run time, a second sender beside the tray's in
  // Windows' notification settings with a switch of its own, and a click that
  // starts the app through the single-instance redirect as an AppNotification
  // activation; none of it can be verified off Windows, and the blocked line
  // reads the tray's switches (ReengageNotificationsPermitted).
  void OnProxyDeviceJoined(hotspotproxy::JoinNotice const& notice);
  // ---- the trial reminder (SubscriptionState.h) ----
  // One family of the app's local notifications: the sdk's plan
  // (SubscriptionBalanceStore::TrialReminderPlan) is kept pending by the
  // connection reminders' timer (reminders_), since Windows delivers no
  // notification later for this app (see SubscriptionState.h for why, and
  // what that costs).
  //
  // Apply the sdk's plan now: at a session's start, on each change of the
  // subscription state, when the switch changes and after the reminder's
  // moment. Schedules or cancels it in the timer, or posts the reminder whose
  // moment came while the plan keeps it for a trial the tracker knows.
  void ApplyTrialReminder();
  // The timer handed the reminder back at its moment: due, it reads the
  // balance (a hidden window reads none) and applies the plan once the read
  // settles, so the plan is the account's now.
  void OnTrialReminderDue();
  // Post the reminder as the tray's notification and keep it shown.
  void PostTrialReminder();
  // Keeps `kept`, and the id that outlives the run when it changes.
  void KeepTrialReminder(substate::TrialReminderKept const& kept);
  // The reminder's click: the window, at Account's plan pane.
  void OpenAccountPlan();
  // ---- the one-tap Top 200 claim (Top200Claim.h) ----
  // One controller for each sign-in, as the Pro features'; CloseTop200Claim keeps
  // the notification's moment, which only a sign-out drops.
  void OpenTop200Claim();
  void CloseTop200Claim();
  // The claim changed, on this thread: the notification follows it, and a
  // visible window draws it.
  void OnTop200Claim();
  // The one notification (top200claim::Reminder), kept across a restart: this app
  // has none that Windows delivers later, so it waits for the moment itself.
  void KeepTop200Reminder(top200claim::Reminder const& next);
  void ArmTop200Reminder();
  bool PostTop200Reminder();
  // A program's notification was clicked: the window, on the program.
  void OpenProgram(const std::string& programId);
  // A model provider's notification was clicked: the window, on the provider.
  void OpenProvider(const std::string& provider);
  // The weekly digest's notification was clicked: the window, on what is left open.
  void OpenLeftOpen();
  // A hotspot proxy devices link (sdk PROXY-DEVICES.md), the one route of a
  // protocol activation's (HandleDeepLink) and of the join notification's
  // click: when the sdk's parser takes it, the window on Settings with the
  // Hotspot proxy sheet shown on the link's device, and true; else nothing. A
  // link only opens the screen; it never acts on a device. UI thread.
  bool OpenHotspotProxyLink(const std::string& link);
  // The window, on Settings with the Hotspot proxy sheet and the link.
  void OpenHotspotProxySheet(const std::string& link);
  // ---- the network's Pro features in use (ProFeaturesNotice.h) ----
  // Opens the sdk's ProFeaturesViewController on the Api for this sign-in, its
  // listener first, then starts it (the first read of the proxies). One per
  // sign-in: a repeated sign-in push (a re-registration, another network
  // server's Api) closes the last one and opens a fresh one, whose notice
  // alerts again and holds no dismissal.
  void OpenProFeatures();
  // The sign-in ends (sign-out, quit): the listener goes, then the controller,
  // and its notice with it. A snapshot still queued for it is dropped.
  void CloseProFeatures();
  // A snapshot, on this thread: dropped unless `generation` is the open
  // controller's.
  void OnProFeatures(std::uint64_t generation, const urnet::ProFeaturesSnapshot& snapshot);
  // What the window's notice shows (the snapshot's MainPrompt and the date it
  // names), pushed to a visible window; resynced on show.
  void SetProFeaturesNotice(profeatures::Notice notice);
  // What the server reports of hosted proxies, for the window's Settings row;
  // the same push and resync.
  void SetHostedProxies(profeatures::HostedProxies hostedProxies);
  // The reaction to a stats or balance push in the insufficient-balance gate
  // (BalanceGate.h): a tray notice once per out-of-balance or data limit
  // episode, and never a disconnect.
  void ReactToBalance();
  // That notice, saying what the traffic is doing as the service reports it now.
  void ShowRefusalNotice(bool dataLimit);
  // The window's copy of the data limit (DataLimitGate), pushed like the recovery.
  void PublishDataLimit();
  // Tell the sdk's start gate (SdkHost::StartGate) the last stats push's
  // contract status and the current balance, plan and confirmation poll, and
  // read insufficientBalance_ back from its latch.
  void FeedStartGate();
  // The sdk's start gate for this instant: out of balance (latched past a
  // Disconnect), not Pro, and no confirmation poll bridging a purchase.
  bool OutOfBalance() const;
  // The subscription balance as the store last read it, for the balance
  // recovery (BalanceGate.h), and the monotonic clock it is stamped on.
  urnw::balance::AccountBalance CurrentAccountBalance() const;
  long long NowMs() const;
  // In place of a blocked connect: bring the window forward on its upgrade
  // path (the upgrade sheet, or guest conversion), the same one the in-app
  // banner's Get Pro opens.
  void ShowUpgradeForBlockedConnect();
  // A connect gesture the gate refused waits on the balance and runs again,
  // past the gate, once data is back (BalanceGate.h, BalanceRecovery).
  void WaitOnBalance(std::function<void()> refused);
  // Feed the balance recovery the gate, the connect request and the current
  // balance after a stats or balance push, and make the retry it decides on.
  void ObserveBalanceRecovery();
  // Push the recovery's state to the banner (visible window only; resynced on
  // show through OnStats).
  void PublishBalanceRecovery();
  void UpdateTray();
  // A tap the session slot recorded (SdkHost::SetGestureHandler): the tray and
  // the window hold its state until a snapshot read after it settled. UI
  // thread.
  void OnTapRecorded(std::uint64_t gesture, taphold::Kind kind);
  // THE LAST STATUS THE SERVICE PUSHED, in the vocabulary of the shared
  // decision table (Common/ConnectAction.h). The tray reads this rather than
  // any app-side belief for the reason its recovery items exist at all: they
  // have to be right when the app's own view of the world is the thing that has
  // gone wrong. The string_views point into lastTunnelStatus_, which outlives
  // every caller here.
  gesture::ServiceFacts CurrentServiceFacts() const;
  // The aggregate to judge the button label by. Falls back to the tunnel's own
  // claim when no stats have ever flowed (the feed is presentation-scoped, so a
  // window that has never been shown has no evidence either way).
  health::State TrayHealth() const;
  // What the tray decides its status, icon and Connect/Disconnect item on
  // (TrayConnectionState.h): the sign-in, the service's last status and the
  // last stats push's health. The wfp state points into lastTunnelStatus_.
  tray::Facts CurrentTrayFacts() const;
  // The held tap's health, while one is held and the app is signed in.
  std::optional<health::State> HeldTrayHealth() const;
  void ReconcileWindowPresentation();
  // Windows locked the session, or it was unlocked: for the sidecar's pages.
  void SetSidecarSight();
  void SetSidecarLocked(bool locked);
  template <class F>
  void OnUi(F&& f);  // marshal onto the UI thread

  SdkHost sdk_;
  SubscriptionBalanceStore balance_{sdk_};
  // after sdk_, so it closes its controller before the sdk host goes
  CryptoInvoiceStore cryptoInvoice_{sdk_};
  // after sdk_, which it attaches through
  sidecar::SidecarHost::Callbacks SidecarCallbacks();
  sidecar::SidecarHost sidecar_{sidecar::DefaultSidecarHostSettings(), SidecarCallbacks()};
  // after sidecar_, on whose threads it works
  TeamSignIn::Seams TeamSignInSeams();
  TeamSignIn teamSignIn_{sidecar_.MakeLoops(), TeamSignInSeams()};
  // after sidecar_, which it follows; the program whose notification was shown last
  std::unique_ptr<sidecar::bot::ProgramNotices> programNotices_;
  std::string noticedProgram_;
  // the same, for the model providers
  std::unique_ptr<sidecar::bot::ProviderNotices> providerNotices_;
  std::string noticedProvider_;
  std::unique_ptr<sidecar::bot::LeftOpenNotice> leftOpenNotice_;
  std::shared_ptr<sidecar::burner::BrowserWatch> browserWatch_;
  // The open sidecar if it is this sign-in's, else null.
  std::shared_ptr<const urnet::Sidecar> CurrentSidecar() const;
  UpdateChecker updates_;
  TrayIcon tray_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueue uiThread_{nullptr};
  winrt::Microsoft::UI::Xaml::Window window_{nullptr};
  // the window's HWND, held so the native shell can read and save its
  // placement without re-deriving it from the projection each time
  HWND windowHwnd_ = nullptr;
  // The window has a placement the USER chose - restored from a previous run,
  // saved during this one, or observed being dragged/resized right now. While
  // false the tray anchor places the window (the flyout-by-the-icon default);
  // once true the anchor stops overriding a position the user picked. See
  // ShowWindowImpl and OnWindowPlacementChanged.
  bool ownPlacement_ = false;
  // --preview-ui: the window shows written values and saves no placement
  bool previewUi_ = false;
  // AppWindow.Changed cannot say WHO moved the window, and our own moves raise
  // it too, so a programmatic move is told from a user one two ways:
  //   applyingPlacement_  set around our own moves. AppWindow.Changed is raised
  //                       SYNCHRONOUSLY from inside Move(), so this catches the
  //                       normal case - without it the tray anchor's own move
  //                       marked itself as "the user's placement" and the
  //                       anchor then never applied again.
  //   lastAppliedRect_    the backstop for anything raised later, out from
  //                       under the guard: the rect we last applied ourselves.
  bool applyingPlacement_ = false;
  RECT lastAppliedRect_{};
  // Saving on every frame of a drag would be a registry write per pixel; saving
  // only on hide/quit loses a first-ever placement if the process is killed.
  // This fires shortly after the user stops moving.
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer placementSaveTimer_{nullptr};

  AuthState authState_ = AuthState::LoggedOut;
  std::string authError_;
  // True while authError_ has not yet been shown in a PRESENTED window. The
  // window is told of a push only while it is presented, and replays the
  // standing state when it next is (ReconcileWindowPresentation) - but an error
  // that was already delivered must not come back on every later show: it would
  // put a sentence the user has moved past on whichever step they are on by
  // then (a sign-in failure inside the password step's bar), and force-scroll
  // the page to it.
  bool authErrorUndelivered_ = false;
  // the one sign-out a rejection takes, and the sign-in page's notice for it
  authlogout::SignedOutNotice signedOutNotice_;
  // Before that sign-out, while the sign-in may still name it: for the page that offers to
  // erase what this computer has of it (Sidecar/Host/DeletedNetworkKept.h).
  void KeepDeletedNetwork(const std::string& networkId);
  // from a deletion confirmed here until its sign-out, and its erase alone
  authlogout::DeletionHere deletion_;
  bool signingOutDeleted_ = false;
  void DeletedTeam(const std::string& networkId);
  // the Team whose deletion was confirmed here, "" for none
  std::string deletingTeam_;
  // what runs before that sign-out: the sheets that wait for it
  std::vector<std::function<void()>> deletedDone_;
  // NoteOwnSessionSignOut, until a sign-in or a sign-out
  bool ownSessionSignOut_ = false;
  // what the main window's account sign-in notice says, None for nothing:
  // until its close, or the next sign-in or sign-out
  authlogout::AccountSignInNotice accountSignInNotice_ = authlogout::AccountSignInNotice::None;
  // what the main window's low-data warning says, "" for nothing: until its
  // close, the next warning, or the next sign-in or sign-out
  std::wstring lowDataWarningMessage_;
  // The link of the last join notification the tray showed, which its click
  // opens: the tray tells a click with the tag it last showed and nothing of
  // which notification it was, so a click on an older one in the notification
  // centre opens the sheet on the latest join's device.
  std::string proxyJoinLink_;
  bool connected_ = false;
  // #27: the last aggregate connection health a stats push carried, so the
  // tray can say Evaluating/Degraded instead of a false Connected. nullopt is
  // "no evidence": stats only flow while the window presents, and with none
  // the tray falls back to the tunnel's own claim (exactly its old behaviour).
  // Held across a hide — stale under-claiming beats fresh over-claiming — and
  // cleared on any tunnel transition, because exit evidence is only valid
  // within the tunnel session that produced it (see OnTunnelState).
  std::optional<health::State> trayHealth_;
  // The SDK's notice that the selected location has no post-quantum exits
  // right now, off the same stats push as trayHealth_
  // (LiveStats::postQuantumUnavailable: the connect view controller's while
  // the window presents, the device's while it is hidden), and the location's
  // name, filtered for display as the connect page filters it. Held across a
  // hide and the live session's transitions, dropped when no session is live
  // (OnTunnelState). The tray says it in place of the attempt's words
  // (TrayConnectionState.h).
  bool trayPostQuantumUnavailable_ = false;
  std::string trayPostQuantumUnavailableLocation_;
  // The tap the tray holds (TapHold.h): its health stands in for the pushed
  // one until a snapshot read after the tap settled ends it. Signed out it
  // holds nothing.
  std::optional<taphold::Hold> trayTap_;
  // ---- slow internet (SlowInternet.h) ----
  // The last transport delay SdkHost pushed: nullopt while there is no
  // session or its remote is down.
  std::optional<slow::Reading> transportDelay_;
  // The tray's dwell over it, and this episode's balloon moment.
  slow::TrayEpisode slowTray_;
  // The computer's sleep between two observations, which is not slow time.
  slow::SleepMeter slowSleep_;
  // Settings > General's "Notify me when my internet is slow"
  // (SetSlowInternetNotify)
  bool slowNotify_ = true;
  // The dwell's next step with no new reading (one-shot), and while the tray
  // says slow, the numbers' refresh: the listener carries them only with a
  // change of level.
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer slowTimer_{nullptr};
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer slowRefreshTimer_{nullptr};
  // ---- the trial reminder (SubscriptionState.h) ----
  // Settings > General's "Trial reminder" (SetTrialReminderOn)
  bool trialReminderOn_ = true;
  // what the app keeps for the reminder: the sdk's scheduledReminderId and the
  // reminder pending in reminders_; the id of one that showed outlives the run
  // (app_prefs.json)
  substate::TrialReminderKept trialReminder_;
  // ---- the data and plan alerts (DataPlanAlerts.h) ----
  // Settings > General's "Data and plan alerts" (SetDataPlanAlertsOn)
  bool dataPlanAlertsOn_ = true;
  // the UTC days the low data notification went out, each notice was closed
  // and each notice's shown event last counted, and the Pro end the Pro ending
  // notification was for (app_prefs.json)
  std::optional<int64_t> dataLowNotifiedDay_;
  std::optional<int64_t> dataLowClosedDay_;
  std::optional<int64_t> dataLowShownDay_;
  std::optional<int64_t> proEndingNotifiedEnd_;
  std::optional<int64_t> proEndingClosedDay_;
  std::optional<int64_t> proEndingShownDay_;
  // ---- the in-app re-engagement (ReengageInApp.h) ----
  // The reminder after 14 and 30 days without a connection, kept pending while
  // the tray runs and posted as the tray's notification (ReengageReminders.h).
  ReengageReminders reminders_;
  // ObserveWelcomeBack asked the sdk in this run.
  bool welcomeBackAsked_ = false;
  // Set when the app ends (Shutdown: the tray "Quit", a close request, the
  // end of the Windows session), so the window's Closing handler lets it close instead
  // of hiding to tray (macOS parity: X/close hides, tray Quit exits). Atomic
  // since D3: OnUi reads it from SDK callback threads as the
  // "stop marshalling, the DispatcherQueue is tearing down" gate — a completion
  // that resumes on the queue after shutdown does not get to throw from inside
  // CoreMessaging, it simply is not queued.
  std::atomic<bool> quitting_{false};
  // Presentation controllers (the stats feed, chart ticks, canvas animation,
  // the balance poll) run whenever the window is actually on screen. Focus is
  // deliberately NOT part of that: the owner watches the graphs while another
  // app is foreground, and gating on activation reset all of it on every click
  // away. Only the states nobody can see tear it down — minimized, or hidden
  // to the tray — where the CPU save is real and the rebuild-on-return is fine.
  // The one exception is the purchase-confirmation poll, which also pauses on
  // focus loss (Window.Activated -> SubscriptionBalanceStore::SetFocused).
  bool windowShown_ = false;      // between ShowWindow and HideWindow (tray-level intent)
  bool windowMinimized_ = false;  // IsIconic, synced by SyncWindowMinimized
  bool windowVisible_ = false;    // the reconciled result: the presentation is running
  // which stats snapshots OnStats still applies: the newest read wins
  urnw::StatsReadOrder statsReadOrder_;
  std::optional<proto::TunnelStatus> lastTunnelStatus_;
  // whether the service's last failsafe stop has been said (OnTunnelState)
  FailsafeNotice failsafeNotice_;
  // the out-of-balance state as the sdk's start gate latches it (the contract
  // status is reset with the destination and the raw push alone forgets it on
  // Disconnect); the last raw push; and the once-per-episode notice
  bool insufficientBalance_ = false;
  bool rawInsufficientBalance_ = false;
  // the gate's word that the last balance read has nothing left
  // (getBalanceExhausted): with nothing connected, the connect control is the
  // upgrade on it too
  bool balanceExhausted_ = false;
  urnw::balance::GateNoticeTracker balanceNotice_;
  // a paying account refused at a data limit, read from the raw status
  urnw::balance::DataLimitGate dataLimitGate_;
  urnw::balance::GateNoticeTracker dataLimitNotice_;
  bool dataLimit_ = false;
  // The sdk's quiet time for both notices (BalanceGate.h ApplyNoticeStep): one
  // back within 10 minutes of the last one ending posts no new balloon. Built
  // at Start, driven from this thread only.
  urnet::InsufficientBalanceNoticeQuietTime refusalNoticeQuietTime_;
  // a connect the balance blocked, retried by itself once data is back: the
  // refused gesture, or the connection held out of balance (a destination is
  // set: LiveStats.connected from the last push)
  urnw::balance::BalanceRecovery<std::function<void()>> balanceRecovery_;
  bool connectRequested_ = false;
  // ---- the client limit hold (ClientLimitNotice.h) ----
  // The session device's last readout, as SdkHost pushed it.
  std::optional<clientlimit::Reading> clientLimit_;
  // What the window's notice shows (NoticeFor), nullopt for no notice.
  std::optional<clientlimit::Notice> clientLimitNotice_;
  // The sdk's notice policy for the tray (ClientLimitNoticeTracker): built at
  // Start, driven from this thread only, as the sdk requires.
  urnet::ClientLimitNoticeTracker clientLimitTracker_;
  // The plan as the last balance push read it, for the upgrade that ends a hold
  // (clientlimit::UpgradeEndsHold) and the one that reads the network's proxies
  // again (profeatures::PlanTurnedPro).
  bool clientLimitBalanceLoaded_ = false;
  bool clientLimitBalancePro_ = false;
  // The window has the focus (Window.Activated), for InBackground.
  bool windowFocused_ = false;
  // ---- the network's Pro features in use (ProFeaturesNotice.h) ----
  // This sign-in's controller (OpenProFeatures), and its listener's
  // subscription, unsubscribed before the controller closes. UI thread only.
  std::optional<urnet::ProFeaturesViewController> proFeatures_;
  std::optional<urnet::Sub> proFeaturesSub_;
  // Moved on by every close: a snapshot the listener queued for a controller
  // that is gone is dropped (OnProFeatures).
  std::uint64_t proFeaturesGeneration_ = 0;
  // What the window's notice shows: the last snapshot's MainPrompt, "" for none,
  // and the date it names.
  profeatures::Notice proFeaturesNotice_;
  profeatures::HostedProxies hostedProxies_;
  // The last read's failure, for the log's one line per change.
  std::string proFeaturesErrorId_;
  // ---- the one-tap Top 200 claim (Top200Claim.h) ----
  // The network it is open for, "" while closed, and when it was opened.
  std::string top200NetworkId_;
  int64_t top200OpenedAtMillis_ = 0;
  top200claim::Reminder top200Reminder_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer top200Timer_{nullptr};
};

// The single app controller instance (created in App::OnLaunched).
AppController& App();
void SetApp(std::unique_ptr<AppController> app);

// ---- urnetwork:// protocol activation --------------------------------------
// The MSI registers the scheme (installer/Package.wxs) as
// `"URnetwork.exe" "%1"`, so the shell hands the callback uri to the app as a
// launch argument. A portable copy or a development build has no such key; a
// per-user key with the same command that an earlier build wrote for the current
// user (ProtocolHandler.h, HKEY_CURRENT_USER only) is refreshed at each launch.
// Launches while the app is already running are redirected to
// it by AppInstance (see main.cpp), arrive on AppInstance::Activated and go
// through the activation gate (SingleInstance.h), which App::OnLaunched opens.
// Each is served as its LaunchRequest says (AppController::ServeLaunch).

// The urnetwork:// uri carried by an activation, or empty when it carries none.
// Handles both shapes: a typed Protocol activation (if the scheme is ever
// registered through ActivationRegistrationManager) and the plain Launch
// activation the MSI registration produces.
std::string DeepLinkFromActivation(
    winrt::Microsoft::Windows::AppLifecycle::AppActivationArguments const& args);

// The urnetwork:// uri this process was launched with, or empty. Cold-launch
// fallback for the Launch case, read straight from our own command line.
std::string LaunchDeepLink();

// What a launch redirected to this instance asks: its deep link, and whether
// its command line (the one the other process was started with) carries
// instance::kAutostartArgument.
instance::LaunchRequest LaunchRequestFromActivation(
    winrt::Microsoft::Windows::AppLifecycle::AppActivationArguments const& args);

// What this instance's own launch asks: its activation's deep link, or one on
// its command line, and whether an autostart started it.
instance::LaunchRequest OwnLaunchRequest();

}  // namespace urnw
