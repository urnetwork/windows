// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "AppController.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <string_view>

#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Interop.h>
#include <winrt/Windows.ApplicationModel.Activation.h>

#include "AuthLink.h"
#include "BittensorKeyStore.h"
#include "DataInfo.h"
#include "Ids.h"
#include "LaunchAtStartup.h"
#include "Localization.h"
#include "Log.h"
#include "MainWindow.xaml.h"
#include "PageContext.h"  // pages::AdvW — the tray tooltip's health words (#27)
#include "Paths.h"        // LoadAppPrefs / SaveAppPref — the slow-internet notice setting
#include "ProFeaturesNotice.h"
#include "ProtocolHandler.h"
#include "Sidecar/Host/DeletedNetworkKept.h"
#include "Sidecar/Host/QuitQuestion.h"
#include "Sidecar/Shell/Links.h"
#include "SingleInstance.h"
#include "SleepClock.h"  // the slow internet dwell's sleep
#include "Startup.h"
#include "StatsFormat.h"  // FormatByteCountCompact — the low-data warning's amount
#include "Strings.h"
#include "SubscriptionStateText.h"  // the trial reminder's title and body
#include "Theme.h"
#include "Top200Binding.h"
#include "Top200Claim.h"
#include "UrComponents.h"  // kit::SanitizeExternalDisplayText — the tray's post-quantum notice
#include "WindowShell.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;

namespace urnw {

// Appearance.h spells the sdk's appearance words so its spec needs no sdk
// header; they are the sdk's (LocalState.GetAppearance).
static_assert(std::string_view(urnet::AppearanceDark) == appearance::NameOf(appearance::Choice::Dark));
static_assert(std::string_view(urnet::AppearanceLight) == appearance::NameOf(appearance::Choice::Light));
static_assert(std::string_view(urnet::AppearanceAuto) == appearance::NameOf(appearance::Choice::Auto));

namespace {

// The tag of the one-tap Bittensor key's reminder among the tray's
// notifications (TrayIcon::ShowBalloon): its click opens the Key screen.
constexpr int kBalloonBittensorKey = 1;
// The client limit notice's (ClientLimitNotice.h): its click opens the window,
// whose connect screen says what to do.
constexpr int kBalloonClientLimit = 2;
// The low-data warning's (sdk LowDataWarningForBalance): its click opens the
// window, whose connect screen says it.
constexpr int kBalloonLowDataWarning = 3;
// The trial reminder's (SubscriptionState.h): its click opens Account's plan
// pane, where the trial's line is.
constexpr int kBalloonTrialReminder = 5;
// The connection reminder's (ReengageReminders.h): its click is recorded as
// the reminder opened, and opens the window, one tap from Connect.
constexpr int kBalloonReengageReminder = 4;
// A device joined the hotspot proxy (sdk PROXY-DEVICES.md): its click opens
// the window on Settings with the Hotspot proxy sheet shown.
constexpr int kBalloonHotspotProxyDeviceJoined = 6;
// Low data, a free plan's (DataPlanAlerts.h): its click opens the window,
// whose connect column has the notice with Get Pro.
constexpr int kBalloonDataLow = 7;
// A Pro that ends without renewing (DataPlanAlerts.h): its click opens
// Account's plan pane, where the plan and its Renew are.
constexpr int kBalloonProEnding = 8;
// The Top 200 claim can go on (Top200Claim.h): its click opens Earnings with
// the Top 200 screen.
constexpr int kBalloonTop200Claim = 9;
// A program of the Bot ended (Sidecar/Areas/Programs/ProgramNotices.h): its click opens
// the program.
constexpr int kBalloonProgram = 10;
// A model provider charged past a budget (Sidecar/Areas/Bot/ProviderNotices.h): its click
// opens the provider.
constexpr int kBalloonProvider = 11;
// The weekly digest of what is left open (Sidecar/Areas/Bot/LeftOpenNotice.h): its click
// opens the list.
constexpr int kBalloonLeftOpen = 12;

// a web browser asks to use Burner: its click brings the window, which has the question
constexpr int kBalloonBrowser = 13;
std::unique_ptr<AppController> g_app;

// The controller, and the SdkHost in it, outlive a thread still running inside
// them at exit: released, never destroyed, so the process exit ends that
// thread rather than a destructor freeing what it uses
// (exitdrain::HostDestroyableAtExit).
void LeaveAppToProcessExit() {
  LogWarn("app: a session pass or the quit is still running; the app is left to the "
          "process exit");
  (void)g_app.release();
}

// The presentation gate. `shown` is the tray-level intent (between ShowWindow
// and HideWindow); `minimized` is the taskbar state. Focus is deliberately
// absent: this used to be `shown && activated`, and stopping on mere
// deactivation meant clicking into any other app froze the graphs and reset
// them when the window was clicked back (the feeds rebuild from scratch on
// resume). The owner wants the window watchable while something else has
// focus; minimize and hide-to-tray still stop everything, which keeps the CPU
// save exactly where nobody is looking.
constexpr bool WindowPresentationShouldRun(bool shown, bool minimized) {
  return shown && !minimized;
}

static_assert(WindowPresentationShouldRun(true, /*minimized=*/false));
static_assert(!WindowPresentationShouldRun(true, /*minimized=*/true));
static_assert(!WindowPresentationShouldRun(false, /*minimized=*/false));
static_assert(!WindowPresentationShouldRun(false, /*minimized=*/true));

// Pull a urnetwork:// uri out of a command line. The shell appends it as an
// argument (possibly quoted); the uri itself never contains whitespace because
// the wallet-connect bridge percent-encodes the query. The scheme is matched
// without regard to case, so a link spelled URNETWORK://... is routed too. What
// it returns can carry a credential (a sign-in return), so it never reaches a
// log or the UI.
std::wstring DeepLinkFromCommandLine(std::wstring_view commandLine) {
  return std::wstring(authlink::LinkInCommandLine(commandLine));
}

// "Notify me when my internet is slow" in app_prefs.json (AppController::SlowInternetNotify).
constexpr char kSlowInternetNotifyPrefKey[] = "notify_slow_internet";
// "Trial reminder" in app_prefs.json (AppController::TrialReminderOn), and
// the id of the trial reminder that showed (substate::KeptIdAcrossRuns): the
// sdk's scheduledReminderId at the next start.
constexpr char kTrialReminderPrefKey[] = "trial_reminder";
constexpr char kTrialReminderShownIdPrefKey[] = "trial_reminder_shown_id";
// The service's last failsafe stop was said (FailsafeNotice.h), in
// app_prefs.json: a restart of the app does not say it again.
constexpr char kFailsafeAnnouncedPrefKey[] = "failsafe_announced";
// "Data and plan alerts" in app_prefs.json (AppController::DataPlanAlertsOn),
// and what keeps each alert to its once (DataPlanAlerts.h): the UTC day the
// low data notification went out, the UTC days each notice was closed and
// each notice's alert.*.shown event last counted, and the Pro end the Pro
// ending notification was for (unix seconds).
constexpr char kDataPlanAlertsPrefKey[] = "data_plan_alerts";
constexpr char kDataLowNotifiedDayPrefKey[] = "data_low_notified_day";
constexpr char kDataLowClosedDayPrefKey[] = "data_low_closed_day";
constexpr char kDataLowShownDayPrefKey[] = "data_low_shown_day";
constexpr char kProEndingNotifiedEndPrefKey[] = "pro_ending_notified_end";
constexpr char kProEndingClosedDayPrefKey[] = "pro_ending_closed_day";
constexpr char kProEndingShownDayPrefKey[] = "pro_ending_shown_day";

// The Top 200 claim's one notification (top200claim::Reminder): the network,
// the moment and whether it went out. No address and no key.
constexpr char kTop200ReminderPrefKey[] = "top200_reminder";
constexpr char kTop200ReminderNetworkKey[] = "network";
constexpr char kTop200ReminderAtKey[] = "at";
constexpr char kTop200ReminderPostedKey[] = "posted";

// An integer app preference, nullopt when absent or not one.
std::optional<int64_t> PrefInt(nlohmann::json const& prefs, const char* key) {
  const auto found = prefs.find(key);
  if (found == prefs.end() || !found->is_number_integer()) return std::nullopt;
  return found->get<int64_t>();
}

// The wall clock in unix seconds: the alerts' days and ends.
int64_t NowUnixSeconds() {
  return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// The dwell's clock (SlowInternet.h): monotonic, in milliseconds. It runs
// through a sleep (QueryPerformanceCounter).
int64_t SteadyMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// The Top 200 claim's notification as an earlier run kept it, none for a record
// this build cannot read.
top200claim::Reminder Top200ReminderFromPrefs(nlohmann::json const& prefs) {
  top200claim::Reminder kept;
  try {
    const auto record = prefs.find(kTop200ReminderPrefKey);
    if (record == prefs.end() || !record->is_object()) return {};
    kept.networkId = record->value(kTop200ReminderNetworkKey, std::string());
    kept.atMillis = record->value(kTop200ReminderAtKey, int64_t{0});
    kept.posted = record->value(kTop200ReminderPostedKey, false);
  } catch (std::exception const&) {
    return {};
  }
  return kept;
}

int64_t UnixMillisNow() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// What the app kept for the trial reminder from an earlier run: the id of the
// one that showed, "" when none did or it does not read.
substate::TrialReminderKept TrialReminderFromPrefs(nlohmann::json const& prefs) {
  try {
    return substate::TrialReminderKept{.scheduledId = prefs.value(kTrialReminderShownIdPrefKey, std::string())};
  } catch (std::exception const& e) {
    LogWarn("app: the trial reminder's id did not read: {}", e.what());
    return substate::TrialReminderKept{};
  }
}

// The tray's network rows' words (NetworkMenuPresentation.h).
networkmenu::Text NetworkMenuText() {
  networkmenu::Text text;
  text.loc = [](const char* key) { return Narrow(Localized(key)); };
  text.plural = [](const char* key, int64_t count) { return Narrow(Plural(key, count)); };
  return text;
}

}  // namespace

AppController& App() { return *g_app; }
void SetApp(std::unique_ptr<AppController> app) { g_app = std::move(app); }

AppController::AppController() {
  uiThread_ = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
}

AppController::~AppController() {
  if (placementSaveTimer_) placementSaveTimer_.Stop();
  if (slowTimer_) slowTimer_.Stop();
  if (slowRefreshTimer_) slowRefreshTimer_.Stop();
  if (top200Timer_) top200Timer_.Stop();
}

template <class F>
void AppController::OnUi(F&& f) {
  // D3: nothing is marshalled onto a queue that is tearing down. Every SDK
  // callback funnels through here, and a lambda that lands after Shutdown()
  // would run against a closed window during the DispatcherQueue's drain —
  // the class of late completion whose unobserved failure was the tray-quit
  // 0xc000027b. Dropping it is correct by definition: the process is exiting
  // and there is no UI left for the work to mean anything to.
  if (quitting_.load(std::memory_order_acquire)) return;
  if (uiThread_) {
    uiThread_.TryEnqueue([f = std::forward<F>(f)]() mutable { f(); });
  }
}

void AppController::Start() {
  // Tray icon (Win32) on the UI thread so its WndProc is pumped by the WinUI
  // message loop.
  TrayIcon::Callbacks cb;
  cb.onLeftClick = [this](POINT anchor) { ShowWindow(&anchor); };
  cb.onShowWindow = [this] { ShowWindow(nullptr); };
  // the one-tap key's reminder opens Earnings with the Key screen, the trial
  // reminder Account's plan pane, the Top 200 claim's its screen, and the client
  // limit notice and the low-data warning the window; the other notifications
  // open nothing, as before
  cb.onBalloonClick = [this](int tag) {
    if (tag == kBalloonBittensorKey) OpenEarningsKeyScreen();
    if (tag == kBalloonTrialReminder) OpenAccountPlan();
    if (tag == kBalloonClientLimit) ShowWindow(nullptr);
    if (tag == kBalloonLowDataWarning) ShowWindow(nullptr);
    if (tag == kBalloonDataLow) ShowWindow(nullptr);
    if (tag == kBalloonProEnding) OpenAccountPlan();
    if (tag == kBalloonTop200Claim) OpenTop200Screen();
    if (tag == kBalloonProgram) OpenProgram(noticedProgram_);
    if (tag == kBalloonProvider) OpenProvider(noticedProvider_);
    if (tag == kBalloonLeftOpen) OpenLeftOpen();
    if (tag == kBalloonBrowser) ShowWindow(nullptr);
    // the notification's link, by the route a protocol activation's takes
    if (tag == kBalloonHotspotProxyDeviceJoined) {
      OpenHotspotProxyLink(proxyJoinLink_.empty() ? std::string(urnet::HotspotProxyDevicesLink) : proxyJoinLink_);
    }
    if (tag == kBalloonReengageReminder) {
      reminders_.Opened();
      ShowWindow(nullptr);
    }
  };
  // ONE RULE, SHARED WITH THE WINDOW. The tray used to test `state == Up` while
  // the connect page tested the SDK's connect status, and in the state the owner
  // hit — SDK disconnected, tunnel still installed, machine blocked — the two
  // disagreed: the page offered "Disconnect" and the tray offered "Connect",
  // over a machine that needed exactly one of them. Both now ask the same
  // predicate, which says Disconnect whenever there is anything for a disconnect
  // to DO.
  //
  // Out of balance the tray's Connect starts nothing and opens the upgrade path:
  // ConnectBestAvailable asks the sdk's start gate (SdkHost::AdmitStartConnect),
  // and the refused Connect waits on the balance (SetStartConnectGate). Its
  // Disconnect always works. Neither is offered without a status to act on
  // (TrayConnectionState.h), and a click that finds none since the menu
  // opened does nothing.
  cb.onConnectToggle = [this] {
    const tray::Action action = tray::ActionFor(CurrentTrayFacts());
    if (action == tray::Action::None) return;
    if (action == tray::Action::Disconnect) {
      sdk_.Disconnect();
    } else {
      sdk_.ConnectBestAvailable();
    }
  };
  cb.connectAction = [this] { return tray::ActionFor(CurrentTrayFacts()); };
  // The two recovery items. Both read the LAST STATUS THE SERVICE PUSHED rather
  // than any app-side belief: the whole point is that they are reachable when
  // the app's own view of the world is the thing that has gone wrong (the window
  // is closed, the connect controller is stuck, the tunnel is up over nothing).
  //
  // NARROWED, now that Disconnect does this job on the happy path. Two items
  // promising "restore my internet" is a worse menu than one; this one is what
  // is left when the ordinary Disconnect is not the obvious answer — a machine
  // still captured while the app has no live session, or a bring-up wedged
  // before it ever reported Up. The armed kill switch is excluded because the
  // item below is the one that lifts it, with a label that says so.
  cb.canStopTunnel = [this] {
    const gesture::ServiceFacts f = CurrentServiceFacts();
    return gesture::MachineIsCaptured(f) && !gesture::BlockedByKillSwitch(f) &&
           !(connected_ && sdk_.HasSession());
  };
  cb.onStopTunnel = [this] {
    LogInfo("app: tray -> force the tunnel off (recovery)");
    OnTunnelState(sdk_.StopServiceTunnel());
  };
  // "The kill switch is holding this machine blocked, AND the service can lift
  // it if asked." The second half is the part that was missing: the old gate was
  // `wfp_state != "off"`, which offered "unblock this machine" over a CONNECTED
  // policy — where TunnelController::SetKillSwitch's lift arm does nothing and
  // returns true. That was a control that existed and provably could not do what
  // its label said, offered in exactly the state the owner was stuck in.
  cb.canLiftKillSwitch = [this] {
    return gesture::KillSwitchIsLiftable(CurrentServiceFacts());
  };
  cb.onLiftKillSwitch = [this] {
    LogInfo("app: tray -> turn the kill switch off");
    sdk_.SetKillSwitch(false);
  };
  // The network rows (owner, 2026-12-01): this device, the Devices and
  // Listeners submenus, from the sdk's NetworkMenuViewController, which reads
  // the devices only while the menu shows. Each returns at once and takes no
  // lock a session pass holds (SdkHost::NetworkMenuOpened).
  cb.networkMenu = [this] { return networkmenu::MenuOf(sdk_.NetworkMenu(), NetworkMenuText()); };
  cb.onMenuOpened = [this] { sdk_.NetworkMenuOpened(CurrentSidecar()); };
  cb.onMenuClosed = [this] { sdk_.NetworkMenuClosed(); };
  // The user's Quit stops the tunnel and the provider with the app; a close
  // from outside the app only ends the app (AppLifetime.h).
  cb.onQuit = [this] {
    LogInfo("app: tray -> quit");
    // the session's end may have come while it asked
    if (!sidecar::MayQuit(windowHwnd_) || quitting_) return;
    Shutdown(lifetime::Ending::Quit);
  };
  cb.onCloseRequest = [this] { Shutdown(lifetime::Ending::CloseRequest); };
  // Signing out of Windows, or a shutdown, stops them as Quit does (owner
  // decision, 2026-10-05).
  cb.onSessionEnd = [this] {
    LogInfo("app: tray -> the Windows session is ending");
    Shutdown(lifetime::Ending::SessionEnd);
  };
  cb.onSessionLock = [this](bool locked) { SetSidecarLocked(locked); };
  // The tray icon is the app's ONLY affordance on launch — no icon means no way
  // in, and from outside that is indistinguishable from a process that died. Say
  // so on screen. The app keeps running: TrayIcon re-adds itself on
  // TaskbarCreated, so an Explorer that is still starting up recovers by itself.
  if (!tray_.Create(::GetModuleHandleW(nullptr), std::move(cb))) {
    FailVisible(
        L"URnetwork is running, but it could not put its icon in the "
        L"notification area — so there is no way to open it.\n\n"
        L"It will appear if Windows Explorer restarts. Until then you can end "
        L"URnetwork.exe from Task Manager.",
        L"See the log for the failing Shell_NotifyIcon call.");
  }
  programNotices_ = std::make_unique<sidecar::bot::ProgramNotices>(
      sidecar_, sidecar::bot::ProgramNotices::Callbacks{
                    .show =
                        [this](const std::wstring& title, const std::wstring& text, const std::string& programId) {
                          // what its click opens (the tray's click names no notification of its own)
                          noticedProgram_ = programId;
                          return tray_.ShowBalloon(title, text, kBalloonProgram);
                        },
                    .isPermitted = [] { return ReengageNotificationsPermitted(); }});
  providerNotices_ = std::make_unique<sidecar::bot::ProviderNotices>(
      sidecar_, sidecar::bot::ProviderNotices::Callbacks{
                    .show =
                        [this](const std::wstring& title, const std::wstring& text, const std::string& provider) {
                          noticedProvider_ = provider;
                          return tray_.ShowBalloon(title, text, kBalloonProvider);
                        },
                    .withdraw = [this] { tray_.HideBalloon(kBalloonProvider); },
                    .isPermitted = [] { return ReengageNotificationsPermitted(); }});
  leftOpenNotice_ = std::make_unique<sidecar::bot::LeftOpenNotice>(
      sidecar_, sidecar::bot::LeftOpenNotice::Callbacks{
                    .show =
                        [this](const std::wstring& title, const std::wstring& text) {
                          return tray_.ShowBalloon(title, text, kBalloonLeftOpen);
                        },
                    .isPermitted = [] { return ReengageNotificationsPermitted(); }});
  browserWatch_ = std::make_shared<sidecar::burner::BrowserWatch>(
      sidecar_, sidecar::burner::BrowserWatch::Callbacks{
                    .show = [this](const std::wstring& title) { tray_.ShowBalloon(Localized("app_name"), title, kBalloonBrowser); },
                    .withdraw = [this] { tray_.HideBalloon(kBalloonBrowser); },
                    .inFront = [this] { return windowShown_ && !windowMinimized_ && windowFocused_; }});

  // Every connect entry point (button, hero, tray, location and peer rows)
  // asks the sdk's start gate before it starts anything (SdkHost::
  // AdmitStartConnect): a refused gesture waits on the balance behind the
  // upgrade path, and the gate's answer to one that waited on a stale balance
  // comes back on the UI thread.
  sdk_.SetStartConnectGate(
      [this](std::function<void()> refused) {
        WaitOnBalance(std::move(refused));
        ShowUpgradeForBlockedConnect();
      },
      [this](std::function<void()> answered) { OnUi(std::move(answered)); });
  // another connect, or the user's Disconnect, ends any wait on the balance
  sdk_.SetConnectGestureObserver([this] { ClearBalanceRecovery(); },
                                 [this] { ClearBalanceRecovery(); });
  // A start waiting on its balance shows as connecting (StartConnectWait.h).
  // Through the queue, so a refused start's way back renders before the
  // upgrade path it opens (ShowUpgradeForBlockedConnect queues after it).
  // A sign-out's tail runs off this thread (SdkHost::Logout): the window shows
  // it running, and the tray offers no action meanwhile.
  sdk_.SetSignOutProgressHandler([this](bool) {
    OnUi([this] {
      UpdateTray();
      if (!windowVisible_ || !window_) return;  // resynced on show
      if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
        self->SetSigningOut(sdk_.SigningOut());
    });
  });
  // A connect or disconnect tap shows its state at once and holds it until the
  // pass that ran it has published (TapHold.h). Inside the gesture, on this
  // thread, so no push queued before the tap renders over it; marshalled only
  // if a gesture ever comes from another thread.
  sdk_.SetGestureHandler([this](std::uint64_t gesture, taphold::Kind kind) {
    if (uiThread_ && uiThread_.HasThreadAccess()) {
      OnTapRecorded(gesture, kind);
    } else {
      OnUi([this, gesture, kind] { OnTapRecorded(gesture, kind); });
    }
  });
  sdk_.SetStartWaitHandler([this](StartWaitChange change) {
    OnUi([this, change] {
      if (!windowVisible_ || !window_) return;  // resynced on show
      if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
        self->OnStartWaitChanged(change);
    });
  });

  // SDK state -> tray + window (marshaled onto the UI thread).
  sdk_.SetAuthStateHandler([this](AuthState s, const std::string& e, std::uint64_t epoch) {
    OnUi([this, s, e, epoch] {
      if (!sdk_.AuthEventIsCurrent(epoch)) return;
      // first, so nothing drawn for this sign-in finds the last one's sidecar
      if (s == AuthState::LoggedIn) {
        sidecar_.SetSignIn(epoch);
      } else if (s == AuthState::LoggedOut) {
        sidecar_.SetSignIn(std::nullopt);
        // the person signed out themselves while the deletion was on its way
        if (!signingOutDeleted_) deletion_.Over();
      }
      // the sign-in screen is there exactly while nobody is signed in. What an error
      // leaves is there still
      if (s == AuthState::LoggedIn || s == AuthState::LoggedOut) teamSignIn_.SetScreen(!sdk_.IsLoggedIn());
      OnAuthState(s, e);
    });
  });
  sdk_.SetOwnSignInLink([this](const std::string& byJwt, std::uint64_t epoch, const std::function<void(AuthResult)>& done) {
    return teamSignIn_.TakesOwn(byJwt, epoch, done);
  });
  sdk_.SetTeamRepairHandler([this] {
    OnUi([this] {
      if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) self->OpenTeamRepair({});
    });
  });
  sdk_.SetSidecarDeviceHandler([this] {
    OnUi([this] { sidecar_.OnDevice(); });
  });
  // The server rejected the stored auth (e.g. the client was removed, or
  // another device signed this session out): log out and return to the login
  // panel, which says why when the server said so. Logout() fires the
  // auth-state handler.
  sdk_.SetAuthInvalidHandler([this](std::string cause) {
    OnUi([this, cause] { OnAuthInvalid(cause); });
  });
  // The server refused the account's own sign-in while this device's client
  // stays signed in (the sdk kept the client and signed nothing out): the main
  // window says the account needs a sign-in again, in the words the cause its
  // listener read calls for, and nothing signs out or disconnects; the app
  // signs out only when that was its own session, signed out from Sessions.
  sdk_.SetAccountSignInRequiredHandler([this](std::string cause) {
    OnUi([this, cause] { OnAccountSignInRequired(cause); });
  });
  sdk_.SetJwtRefreshedHandler([this] {
    OnUi([this] { balance_.OnJwtRefreshed(); });
  });
  sdk_.SetTunnelStateHandler([this](const proto::TunnelStatus& st) {
    OnUi([this, st] { OnTunnelState(st); });
  });
  // The sdk's quiet time for the refusal notices (ReactToBalance), driven from
  // this thread only, built before the first stats push.
  refusalNoticeQuietTime_ = urnet::newInsufficientBalanceNoticeQuietTime();
  sdk_.SetStatsHandler([this](const LiveStats& s) {
    OnUi([this, s] { OnStats(s); });
  });
  // The device's transport delay (SlowInternet.h): session-scoped, so the
  // tray follows it while the window is hidden.
  sdk_.SetTransportDelayHandler([this](std::optional<slow::Reading> reading) {
    OnUi([this, reading] { OnTransportDelay(reading); });
  });
  // The session device's client limit hold (ClientLimitNotice.h): session-
  // scoped too, so the tray's notice follows it while the window is hidden.
  // The tracker is the sdk's notice policy, driven from this thread only.
  clientLimitTracker_ = urnet::newClientLimitNoticeTracker();
  sdk_.SetClientLimitHandler([this](std::optional<clientlimit::Reading> reading) {
    OnUi([this, reading] { OnClientLimit(reading); });
  });
  // A device joined the hotspot proxy with Notify when a device joins on
  // (sdk PROXY-DEVICES.md): session-scoped too, so the tray posts it while
  // the window is hidden. Windows has no screen in the service, so the app
  // posts it; SdkHost tells each join once.
  sdk_.SetProxyDeviceJoinedHandler([this](hotspotproxy::JoinNotice notice) {
    OnUi([this, notice = std::move(notice)] { OnProxyDeviceJoined(notice); });
  });
  slowNotify_ = LoadAppPrefs().value(kSlowInternetNotifyPrefKey, true);
  failsafeNotice_ = FailsafeNotice(LoadAppPrefs().value(kFailsafeAnnouncedPrefKey, false));
  // The trial reminder's switch (on by default) and the id of the one that
  // showed (SubscriptionState.h). Its plan is applied with each session
  // (OnAuthState) and kept by the connection reminders' timer (reminders_).
  {
    const nlohmann::json prefs = LoadAppPrefs();
    trialReminderOn_ = prefs.value(kTrialReminderPrefKey, true);
    trialReminder_ = TrialReminderFromPrefs(prefs);
    top200Reminder_ = Top200ReminderFromPrefs(prefs);
    // The data and plan alerts' switch (on by default) and their once-keys
    // (DataPlanAlerts.h), applied with each balance (ObserveDataPlanAlerts).
    dataPlanAlertsOn_ = prefs.value(kDataPlanAlertsPrefKey, true);
    dataLowNotifiedDay_ = PrefInt(prefs, kDataLowNotifiedDayPrefKey);
    dataLowClosedDay_ = PrefInt(prefs, kDataLowClosedDayPrefKey);
    dataLowShownDay_ = PrefInt(prefs, kDataLowShownDayPrefKey);
    proEndingNotifiedEnd_ = PrefInt(prefs, kProEndingNotifiedEndPrefKey);
    proEndingClosedDay_ = PrefInt(prefs, kProEndingClosedDayPrefKey);
    proEndingShownDay_ = PrefInt(prefs, kProEndingShownDayPrefKey);
  }

  // Subscription balance / plan store (Api::subscriptionBalance + polling).
  // Its timers live on this (UI) thread; its change handler already runs here.
  balance_.Initialize(uiThread_);
  balance_.SetChangeHandler([this](const BalanceSnapshot& snapshot,
                                   const BalancePollState& poll) {
    // a plan flip or a confirmation poll changes the gate, and a balance that
    // rose ends a latched out-of-balance state (the sdk's start gate)
    FeedStartGate();
    ReactToBalance();
    // and a balance that is back runs a connect the balance blocked
    ObserveBalanceRecovery();
    // The plan turned Pro in this run, as after a purchase from the client
    // limit notice: a device the limit holds dials again now instead of at the
    // end of its hold (clientlimit::UpgradeEndsHold; never on a launch's first
    // read, and the sdk ends nothing with no hold in force). The purchase is a
    // change the server confirmed, so this is the sdk's change retry, past the
    // backoff of any retries refused before it.
    if (clientlimit::UpgradeEndsHold(clientLimitBalanceLoaded_, clientLimitBalancePro_,
                                     snapshot.loaded, snapshot.isPro,
                                     clientlimit::Held(clientLimit_))) {
      LogInfo("app: the plan is Pro now: the client limit hold ends so the device dials again");
      sdk_.RetryClientLimitAfterChange();
    }
    // The same purchase ends the Pro features notice: the network's proxies
    // are read again, and the server reads the plan as Pro (ProFeaturesNotice.h)
    // rather than at the controller's next hourly read.
    if (profeatures::PlanTurnedPro(clientLimitBalanceLoaded_, clientLimitBalancePro_,
                                   snapshot.loaded, snapshot.isPro)) {
      LogInfo("app: the plan is Pro now: the Pro features notice reads the proxies again");
      RefreshProFeatures();
    }
    if (snapshot.loaded) {
      clientLimitBalanceLoaded_ = true;
      clientLimitBalancePro_ = snapshot.isPro;
    }
    // the tray's low data and Pro ending notifications (DataPlanAlerts.h)
    ObserveDataPlanAlerts(snapshot);
    if (windowVisible_ && window_) {
      if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) {
        self->SetInsufficientBalance(insufficientBalance_);
        self->SetBalanceExhausted(balanceExhausted_);
        self->OnBalanceChanged(snapshot, poll);
      }
    }
  });
  // Little data left (the sdk's LowDataWarningForBalance, once per threshold
  // per balance period): the connect screen's notice, and the tray's while the
  // window is in the background. Nothing disconnects.
  balance_.SetLowDataWarningHandler(
      [this](const urnet::LowDataWarning& warning) { OnLowDataWarning(warning); });
  // and it goes as soon as new data arrives (owner, 2026-12-04)
  balance_.SetLowDataWarningEndedHandler([this] { OnLowDataWarningEnded(); });
  // The subscription state changed (SubscriptionState.h): the window took the
  // notice and the trial's line with the change handler above, while it
  // presents; the trial reminder applies the sdk's plan, window or not.
  balance_.SetSubscriptionStateHandler([this] { ApplyTrialReminder(); });
  // Referral celebrations (the king-frog gold moments). The store only polls
  // while the window is visible, so a celebration always has a window to land
  // in; the visibility check is belt-and-suspenders.
  balance_.SetReferralCelebrationHandler([this](const ReferralCelebration& celebration) {
    if (windowVisible_ && window_) {
      if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
        self->OnReferralCelebration(celebration);
    }
  });

  // The session's crypto invoice (crypto-pay CONTRACT §4.4). Its listener hops
  // onto this (UI) thread; the window paints the Account rows and the open
  // upgrade sheet from each change, and reads the current state again when it
  // shows (MainWindow::SetPresentationActive), as it does the balance.
  cryptoInvoice_.Initialize(uiThread_);
  cryptoInvoice_.SetChangeHandler([this](const cryptopay::CryptoInvoiceView& view) {
    if (windowVisible_ && window_) {
      if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) {
        self->OnCryptoInvoiceChanged(view);
      }
    }
  });

  // Debounced placement save. Restarted on every move/resize the user makes,
  // so it lands once they settle rather than once per drag frame.
  if (uiThread_) {
    placementSaveTimer_ = uiThread_.CreateTimer();
    placementSaveTimer_.Interval(std::chrono::milliseconds(700));
    placementSaveTimer_.IsRepeating(false);
    placementSaveTimer_.Tick([this](auto const&, auto const&) {
      SavePlacement();
    });

    // The slow-internet dwell's next step (SlowInternet.h): one-shot, armed
    // by ObserveSlowInternet for when the tray's presentation can change with
    // no new reading.
    slowTimer_ = uiThread_.CreateTimer();
    slowTimer_.IsRepeating(false);
    slowTimer_.Tick([this](auto const&, auto const&) {
      ObserveSlowInternet();
      UpdateTray();
    });
    // While the tray says slow, fresh numbers for its tooltip, at most every
    // 30 s (apple/DELAY.md §5.5): the read comes back through the handler. The
    // words move with time too: what most of the last minute was.
    slowRefreshTimer_ = uiThread_.CreateTimer();
    slowRefreshTimer_.Interval(std::chrono::milliseconds(slow::kNumbersRefreshMillis));
    slowRefreshTimer_.IsRepeating(true);
    slowRefreshTimer_.Tick([this](auto const&, auto const&) {
      sdk_.RefreshTransportDelay();
      ObserveSlowInternet();
      UpdateTray();
    });
  }

  // The connection reminder (ReengageReminders.h): the sdk's plan kept pending
  // on this thread's timers, posted as the tray's notification when a moment
  // comes. Its plans arrive with the auth and tunnel pushes below.
  ReengageReminders::Callbacks reminderCallbacks;
  reminderCallbacks.post = [this](std::wstring const& text) {
    return tray_.ShowBalloon(Localized("app_name"), text, kBalloonReengageReminder);
  };
  reminderCallbacks.withdraw = [this] { tray_.HideBalloon(kBalloonReengageReminder); };
  reminderCallbacks.connected = [this] { return connected_; };
  reminderCallbacks.signedIn = [this] {
    return authState_ == AuthState::LoggedIn && sdk_.IsLoggedIn();
  };
  // the same timer keeps the trial reminder (SubscriptionState.h), and hands
  // it back here at its moment
  reminderCallbacks.trialDue = [this] { OnTrialReminderDue(); };
  reminders_.Start(uiThread_, sdk_, std::move(reminderCallbacks));

  // The update checker (beta spec §5): its worker owns the launch-delay check
  // and the 6h cadence, and an update runs the elevated helper and waits on
  // it. The app does not quit for the installer: the MSI closes it before it
  // replaces its files (WM_CLOSE, a close request, through CloseApplication)
  // and stops the service itself.
  //
  // What the service last told this process of the tunnel, pushed or
  // answered: an update whose hand-off finds no status pushed starts its note
  // of the VPN from it (UpdateMarker.h VpnNote, the lead's G10a). The
  // service's word, not the sign-in state: a tunnel from another session on
  // this machine is still the VPN's state.
  updates_.SetVpnAnswerProbe([this]() -> std::optional<bool> {
    const std::optional<proto::TunnelState> state = sdk_.AdoptedServiceState();
    if (!state) return std::nullopt;
    return *state == proto::TunnelState::Up;
  });
  updates_.Start();

  // "Launch URnetwork on system startup": a registration the user turned on
  // follows this install (its path, and --autostart), and none is made here
  // (StartupRegistration.h).
  RefreshLaunchAtStartup();
  RemoveSidecarStart();
  // A per-user urnetwork:// handler an earlier build wrote for this user follows this install the
  // same way (ProtocolRegistration.h): refreshed here, never created here.
  RefreshProtocolHandler();

  LogInfo("app: initializing the sdk host");
  if (!sdk_.Initialize()) {
    // The tray icon is up by now, so from outside the app looks fine: an icon,
    // a menu, and nothing behind them — sign-in and connect would each fail
    // later, separately, with no explanation. Say it once, here, where the
    // cause is still known.
    LogError("app: sdk host initialization FAILED");
    FailVisible(
        L"URnetwork started, but its network SDK could not be initialized.\n\n"
        L"Signing in and connecting will not work. The app is in the "
        L"notification area — quit it from there.",
        L"SdkHost::Initialize returned false; the SDK's own error is in the log.");
  }
  // The theme (Theme.h), from the appearance the sdk's local state keeps, before
  // any window exists; with no local state it reads Auto. A change the sdk
  // reports (its listener, a new network space) comes back to this thread.
  sdk_.SetAppearanceHandler([this](std::string stored) {
    OnUi([stored = std::move(stored)] { theme::OnStoredChoice(appearance::FromName(stored)); });
  });
  theme::Start(theme::Store{
      .read = [this] { return appearance::FromName(sdk_.StoredAppearance()); },
      .write = [this](appearance::Choice choice) {
        sdk_.SetAppearance(std::string(appearance::NameOf(choice)));
      },
  });
  UpdateTray();
  LogInfo("app: started");
}

void AppController::Shutdown(lifetime::Ending ending) {
  // Once. A double Quit click, or the relaunch handoff racing a tray quit,
  // must not run the teardown below twice against a window that is half gone.
  // exchange() also flips the OnUi gate before anything is torn down, so no
  // SDK callback can queue new UI work into the drain that follows.
  if (quitting_.exchange(true, std::memory_order_acq_rel)) return;
  const lifetime::Plan plan = lifetime::PlanFor(ending);
  LogInfo("app: shutdown requested ({}): {}", lifetime::ToString(ending), plan.why);
  // Before anything holds this thread: a launch that reaches this instance
  // from here on is refused with the exiting signal raised, waits for this
  // process to end and starts the app itself, instead of being queued for a
  // window this thread will never show (InstanceHandover.h).
  BeginExiting();
  // First, and joined: the checker's worker is the one thread here that does
  // long blocking I/O (a zip download), and it polls its stop flag between
  // reads, so this is bounded — see UpdateChecker::Stop.
  updates_.Stop();
  // ...and quitting is the other
  SavePlacement();
  // D3: DRAIN THE ASYNC MACHINERY WHILE THE QUEUE STILL DISPATCHES. The
  // tray-quit crash (0xc000027b, CoreMessagingXP, ERROR_INVALID_OPERATION)
  // is what a late completion looks like when it resumes on a DispatcherQueue
  // that has begun tearing down and nothing observes the throw. Everything
  // that can produce such a completion is stopped HERE, on the UI thread,
  // before Exit() ends the loop:
  //
  //   * the controller-owned DispatcherQueueTimers (placement save, the
  //     balance poll) are stopped — a timer left running keeps a CoreMessaging
  //     callback registered into the teardown;
  //   * the window is closed AND RELEASED. The release is the load-bearing
  //     half: window_ used to hold the MainWindow alive until static
  //     destruction, long after the queue was gone, so every page timer
  //     (charts, developer poll, login debounces, snackbar auto-hide) was
  //     still scheduled while the queue shut down. Dropping the reference on
  //     this thread runs ~MainWindow now — the page destructors stop their
  //     own timers, by their documented contract — and every weak-ref lambda
  //     already queued finds null and no-ops instead of touching a dead tree.
  //
  // Nothing up to the service stop below waits on anything unbounded:
  // updates_.Stop() above is the only join, and it is bounded by design.
  if (placementSaveTimer_) placementSaveTimer_.Stop();
  // the slow-internet dwell and its numbers' refresh
  if (slowTimer_) slowTimer_.Stop();
  if (slowRefreshTimer_) slowRefreshTimer_.Stop();
  // The connection reminder's timers, which keep the trial reminder too: a
  // trial reminder that has not shown is planned again at the next launch. A tunnel up as the app ends was
  // connected until now, and the tunnel's stop that follows reaches no handler
  // any more: the quiet stretch starts from here (a small file write, bounded).
  if (connected_) reminders_.RecordConnected();
  reminders_.Stop();
  balance_.Stop();
  // the controller closes; a saved invoice stays for the next launch
  cryptoInvoice_.Stop(/*signedOut=*/false);
  // the Pro features controller and its hourly read end with the app
  CloseProFeatures();
  // the claim too; its notification's moment is kept for the next launch
  CloseTop200Claim();
  tray_.Destroy();
  if (window_) window_.Close();
  window_ = nullptr;
  windowHwnd_ = nullptr;
  programNotices_.reset();
  providerNotices_.reset();
  leftOpenNotice_.reset();
  browserWatch_.reset();
  // The sidecar's work ends with the app, once its pages are gone, which hold its
  // controllers. It ends on its own threads, beside the service's stop, and is
  // waited for last, so the user's Disconnect never waits for it (ExitDrain.h).
  const auto start = std::chrono::steady_clock::now();
  const auto sidecarCap = exitdrain::SidecarCapFor(plan.stopService);
  teamSignIn_.End();
  sidecar_.BeginEnd(sidecarCap);
  // The user's Quit ends the tunnel and the provider too (owner decision,
  // 2026-10-05). Last before the exit, with the window and the tray already
  // gone, because it holds this thread: the user's Disconnect still queued
  // runs first, then the service stops, and none of it holds the exit past
  // exitdrain::kQuitCap, a sign-out of Windows waiting in WM_ENDSESSION
  // included (ExitDrain.h). Every other ending leaves the service as it is,
  // but the user's Disconnect still reaches it first, for at most the
  // commands' cap, so the next launch does not reattach to a connection the
  // user ended. Nothing on screen is left to freeze meanwhile. Nothing it
  // throws may keep the app from exiting: the tray, its only way out, is
  // already gone.
  try {
    if (plan.stopService) sdk_.Quit();
    else sdk_.SettleCommandsForExit(std::chrono::steady_clock::now() + exitdrain::kCommandsCap);
    // A sign-out's tail ends before the exit too, or the next launch is still
    // signed in: Quit waits for it among its joins, every other ending here, for
    // at most the commands' cap again, within the quit's own bound.
    if (!plan.stopService) {
      sdk_.SettleSignOutForExit(std::chrono::steady_clock::now() + exitdrain::kCommandsCap);
    }
  } catch (const std::exception& e) {
    LogError("app: stopping the service on quit failed: {}", e.what());
  }
  // A pass or the quit still inside an rpc owns the host
  if (!sdk_.ExitSettled()) LeaveAppToProcessExit();
  // and so does a sidecar that still finishes an act once the ending's time is over
  if (!sidecar_.AwaitEnd(start + sidecarCap)) LeaveAppToProcessExit();
  if (auto app = Application::Current()) app.Exit();
}

sidecar::SidecarHost::Callbacks AppController::SidecarCallbacks() {
  return {
      .ui =
          [this](sidecar::Task task) {
            // as OnUi: nothing is queued onto a queue that is tearing down
            if (quitting_.load(std::memory_order_acquire) || !uiThread_) return false;
            return uiThread_.TryEnqueue([task = std::move(task)] { task(); });
          },
      .openShell = [this](std::uint64_t epoch) { return sdk_.OpenSidecarShell(epoch); },
      .openDaemon =
          [this](std::uint64_t epoch) {
            auto [daemon, api] = sdk_.OpenSidecarDaemon(epoch);
            return sidecar::DesktopDaemon(std::move(daemon), std::move(api));
          },
      .openApi = [this](std::uint64_t epoch) { return sdk_.OpenMemberApi(epoch); },
      .openSignedOutDaemon = [this] { return sdk_.OpenSignedOutDaemon(); },
      .bindDevice =
          [this](const urnet::Sidecar& sidecar) {
            // the disclosures in the person's language, which SdkHost read at the start
            sidecar.setDisclosureLocale(PrimaryLanguage());
            sdk_.BindForwardingDevice(sidecar);
          },
      .giveLogDevice =
          [this](const urnet::SidecarSupportViewController& controller) { sdk_.GiveLogDevice(controller); },
      .updateApp =
          [this] {
            if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
              self->CheckForUpdate();
          },
      .showDevices =
          [this] {
            if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
              self->ShowDevices();
          },
      .switchNetwork =
          [this](const std::string& byJwt, std::function<void(bool)> done) {
            if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
              self->SwitchNetwork(byJwt, std::move(done));
          },
      .signInToAccount =
          [this](std::function<void()> then) {
            if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
              self->OpenAccountSignIn(std::move(then));
          },
      .openTeamRepair =
          [this](std::function<void()> returned) {
            if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
              self->OpenTeamRepair(std::move(returned));
          },
      .keyNeedsBackup = [](const std::string& networkId) { return BittensorKeyNeedsBackup(networkId); },
      .backUpKey = [this] { OpenEarningsKeyScreen(); },
      .deletingTeam = [this](const std::string& networkId) { return DeletingTeam(networkId); },
      .teamNotDeleted = [this] { TeamNotDeleted(); },
      .leavingTeam = [this](const std::string& networkId,
                            const std::string& name) { return LeavingTeam(networkId, name); },
      .onChanged =
          [this] {
            if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
              self->OnSidecarChanged();
            // after the tray, which shows them, and not once the app is quitting
            if (programNotices_) programNotices_->OnHost();
            if (providerNotices_) providerNotices_->OnHost();
            if (leftOpenNotice_) leftOpenNotice_->OnHost();
            if (browserWatch_) browserWatch_->OnHost();
          },
  };
}

TeamSignIn::Seams AppController::TeamSignInSeams() {
  return {
      .open = [this] { return sdk_.OpenTeamLogin(); },
      .begin = [this] { return sdk_.BeginTeamSignIn(); },
      .signIn = [this](const std::string& byJwt, std::uint64_t epoch,
                       TeamSignIn::Done done) { sdk_.FinishSignIn(byJwt, epoch, std::move(done)); },
      .refuse = [this](std::uint64_t epoch, TeamSignIn::Done done) { sdk_.RefuseSignIn(epoch, done); },
      // the system's browser, never a view of the app: any Team chooses that page
      .browse = sidecar::PageOpener(sidecar_.MakeLoops().main),
      .changed =
          [this] {
            if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
              self->login().RenderTeamSignIn();
          },
      .ended =
          [this](AuthResult result) {
            OnUi([this, result] {
              if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
                self->login().OnTeamSignInEnded(result);
            });
          },
  };
}

std::shared_ptr<const urnet::Sidecar> AppController::CurrentSidecar() const {
  const std::optional<std::uint64_t> signIn = sidecar_.signIn();
  // a sign-out that another sign-in overtook reports nothing: until the new one
  // is heard here, the sidecar held is the last person's
  if (!signIn || !sdk_.AuthEventIsCurrent(*signIn) || !sdk_.IsLoggedIn()) return nullptr;
  const auto& attached = sidecar_.attached();
  if (!attached) return nullptr;
  return {attached, &attached->sidecar};
}

void AppController::SignOutOfDeletedNetwork(std::optional<std::uint64_t> signIn, const std::string& networkId,
                                            std::function<void()> done) {
  static_assert(authlogout::kCauseNetworkDeleted == urnet::AuthLogoutCauseNetworkDeleted);
  static_assert(authlogout::kEraseOtherMember == urnet::SidecarErrorOtherMember);
  static_assert(authlogout::kErasePending == urnet::SidecarErrorErasePending);
  // somebody else's sign-in neither asks for the erase nor ends with it
  if (signIn && !sdk_.AuthEventIsCurrent(*signIn)) {
    done();
    return;
  }
  deletedDone_.push_back(std::move(done));
  if (signingOutDeleted_) return;
  signingOutDeleted_ = true;
  const auto finish = [this, signIn, networkId](authlogout::Notice notice) {
    signingOutDeleted_ = false;
    deletion_.Over();
    // its sheet closes before the sign-in page comes
    for (const auto& close : std::exchange(deletedDone_, {})) close();
    // not somebody who signed in meanwhile
    if (sdk_.IsLoggedIn() && (!signIn || sdk_.AuthEventIsCurrent(*signIn))) {
      signedOutNotice_.Deleted(notice);
      KeepDeletedNetwork(networkId);
      sdk_.Logout();
    }
  };
  if (!CurrentSidecar()) {
    finish(authlogout::Notice::None);
    return;
  }
  // it stays open until the answer, which the sdk bounds
  const auto attached = sidecar_.attached();
  attached->sidecar.eraseDeletedNetwork(
      *attached->api, networkId,
      [this, attached, finish](std::optional<urnet::SidecarResult> result, std::optional<std::string>) {
        const bool erased = result && result->ok;
        // the core's own id of what went wrong
        const std::string errorId = result ? result->code.value_or(std::string()) : std::string();
        OnUi([finish, erased, errorId] {
          LogInfo("app: this computer's copy of the deleted network: {}", erased ? "erased" : "not erased (" + errorId + ")");
          finish(authlogout::NoticeForErase(erased, errorId));
        });
      });
}

std::function<void(std::string)> AppController::DeletingTeam(const std::string& networkId) {
  deletingTeam_ = networkId;
  return [this, signIn = sidecar_.signIn()](std::string deleted) {
    OnUi([this, signIn, deleted = std::move(deleted)] {
      if (signIn && sdk_.AuthEventIsCurrent(*signIn) && sdk_.IsLoggedIn()) DeletedTeam(deleted);
    });
  };
}

std::function<void(std::string)> AppController::LeavingTeam(const std::string& networkId, const std::string& name) {
  return [this, signIn = sidecar_.signIn(), networkId, name](std::string left) {
    OnUi([this, signIn, networkId, name, left = std::move(left)] {
      // not somebody who signed in meanwhile, and not another Team
      if (left != networkId || !signIn || !sdk_.AuthEventIsCurrent(*signIn) || !sdk_.IsLoggedIn()) return;
      LogInfo("app: the person left their team; signing out");
      signedOutNotice_.Left(name);
      sdk_.Logout();
    });
  };
}

void AppController::DeletedTeam(const std::string& networkId) {
  deletingTeam_.clear();
  // the answer and the server's report both say it
  if (signingOutDeleted_) return;
  // a report that comes now waits for the erase, which asks with this sign-in
  deletion_.Sent();
  ForgetBittensorKey(networkId);
  SignOutOfDeletedNetwork(sidecar_.signIn(), networkId, [] {});
}

bool AppController::DeletionFailed() {
  // the account's end is known, and this computer is being cleared of it
  if (signingOutDeleted_) return true;
  const std::optional<authlogout::DeletionHere::Held> held = deletion_.Failed();
  if (!held) return false;
  if (authlogout::SaysDeleted(held)) {
    // as if it was answered: the erase asks the server itself whether it is gone
    deletion_.Sent();
    return true;
  }
  if (held->accountOnly) {
    OnAccountSignInRequired(held->cause);
  } else {
    OnAuthInvalid(held->cause);
  }
  return false;
}

void AppController::OnAuthInvalid(const std::string& cause) {
  // the sign-out follows the deletion's answer and the erase, which asks with this sign-in
  if (deletion_.Holds(cause, /*accountOnly=*/false)) return;
  // the Team that the person deleted here, reported before the deletion's own answer
  if (cause == authlogout::kCauseNetworkDeleted && !deletingTeam_.empty() && sdk_.IsLoggedIn()) {
    const std::optional<urnet::ByJwt> jwt = sdk_.ParsedJwt();
    if (jwt && jwt->NetworkId && *jwt->NetworkId == deletingTeam_) {
      DeletedTeam(*jwt->NetworkId);
      return;
    }
  }
  // With a session up the Api's listener and the device's both report the
  // rejection, and a sign-out the user made may have run before either: only
  // the first report to find the app signed in signs it out, and leaves the
  // sign-in page its notice.
  if (!signedOutNotice_.Rejected(sdk_.IsLoggedIn(), cause)) return;
  LogInfo("app: the server ended this sign-in (cause \"{}\"); signing out", cause);
  if (cause == authlogout::kCauseNetworkDeleted) {
    const std::optional<urnet::ByJwt> jwt = sdk_.ParsedJwt();
    KeepDeletedNetwork(jwt ? jwt->NetworkId.value_or(std::string()) : std::string());
  }
  sdk_.Logout();
}

void AppController::KeepDeletedNetwork(const std::string& networkId) {
  if (networkId.empty()) return;
  const std::optional<urnet::ByJwt> jwt = sdk_.ParsedJwt();
  const bool its = jwt && jwt->NetworkId.value_or(std::string()) == networkId;
  sidecar::KeepDeletedNetwork({.id = networkId, .name = its ? jwt->NetworkName : std::string()});
}

void AppController::OnAccountSignInRequired(const std::string& cause) {
  if (deletion_.Holds(cause, /*accountOnly=*/true)) return;
  switch (authlogout::AccountSignInStepFor(sdk_.IsLoggedIn(), ownSessionSignOut_)) {
    case authlogout::AccountSignInStep::None:
      return;
    case authlogout::AccountSignInStep::SignOut:
      // as the confirmation said: "This app will be signed out", and no notice
      LogInfo("app: this app signed its own session out from Sessions; signing out");
      ownSessionSignOut_ = false;
      sdk_.Logout();
      return;
    case authlogout::AccountSignInStep::Notice:
      // nothing signs out or disconnects: the window says the account needs a
      // sign-in again, until its close, or the next sign-in or sign-out
      LogInfo("app: the server refused the account's sign-in (cause \"{}\"); this device stays "
              "signed in",
              cause);
      SetAccountSignInNotice(authlogout::AccountSignInNoticeFor(cause));
      return;
  }
}

void AppController::SetAccountSignInNotice(authlogout::AccountSignInNotice notice) {
  if (notice == accountSignInNotice_) return;
  accountSignInNotice_ = notice;
  if (!windowVisible_ || !window_) return;  // resynced on show
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
    self->SetAccountSignInNotice(accountSignInNotice_);
}

void AppController::DismissAccountSignInNotice() {
  LogInfo("app: account sign-in notice -> closed");
  SetAccountSignInNotice(authlogout::AccountSignInNotice::None);
  // the sdk keeps the notice across restarts until the close ends it there
  sdk_.DismissAccountSignInNotice();
}

void AppController::OnAuthState(AuthState state, const std::string& error) {
  const AuthState previous = authState_;
  const bool wasLoggedIn = (authState_ == AuthState::LoggedIn);
  authState_ = state;
  authError_ = error;
  authErrorUndelivered_ = !error.empty();
  // a sign-in or a sign-out ends the Sessions page's sign-out of this session
  if (state == AuthState::LoggedIn || state == AuthState::LoggedOut) {
    ownSessionSignOut_ = false;
  }
  // and the account sign-in notice: a sign-in starting (every one pushes
  // Authenticating first) or a sign-out. Not LoggedIn: a start from the stored
  // sign-in reports LoggedIn too, and the sdk reports the notice it keeps
  // across restarts again then, which LoggedIn would wipe
  if (state == AuthState::Authenticating || state == AuthState::LoggedOut) {
    SetAccountSignInNotice(authlogout::AccountSignInNotice::None);
  }
  UpdateTray();
  // balance store lifecycle follows the session. A repeated LoggedIn push is a
  // device re-registration (guest upgrade): restart the store so the plan
  // reseeds from the new jwt's claims (Guest -> Free).
  if (state == AuthState::LoggedIn) {
    balance_.Start();
    // signed in again: an earlier sign-out's notice is not shown
    signedOutNotice_.Clear();
  } else if (state == AuthState::LoggedOut && wasLoggedIn) {
    balance_.Stop();
  }
  // The session's crypto invoice follows the session the same way: opened at
  // sign-in, with the invoice saved for this network resumed (at launch too,
  // which arrives here signed in); closed at sign-out, the saved invoice and
  // the remembered method going with the sign-in.
  if (state == AuthState::LoggedIn) {
    cryptoInvoice_.Start();
  } else if (state == AuthState::LoggedOut && wasLoggedIn) {
    cryptoInvoice_.Stop(/*signedOut=*/true);
  }
  // The trial reminder follows the session too (SubscriptionState.h). At
  // sign-in (at launch too) the plan is applied (none while the balance
  // store's new tracker does not know the trial; a switch turned off cancels).
  // A sign-out drops it, pending (the timer's Cancel below drops both
  // families) or on screen, and keeps no id.
  if (state == AuthState::LoggedIn) {
    ApplyTrialReminder();
  } else if (state == AuthState::LoggedOut && wasLoggedIn) {
    tray_.HideBalloon(kBalloonTrialReminder);
    KeepTrialReminder(substate::TrialReminderKept{});
  }
  // A sign-out takes down the Pro ending notification too: it was the signed
  // out network's (P12). The alerts' switch stays as the user set it (P13).
  if (state == AuthState::LoggedOut && wasLoggedIn) {
    tray_.HideBalloon(kBalloonProEnding);
  }
  // The network's Pro features in use follow the sign-in as well
  // (ProFeaturesNotice.h): one controller per sign-in, so its notice alerts
  // once per sign-in and a dismissal ends with it. Opened at sign-in (at launch
  // too, which arrives here signed in), a fresh one at a repeated push, which
  // may come with another server's Api; closed at sign-out, its notice with it.
  if (state == AuthState::LoggedIn) {
    OpenProFeatures();
  } else if (state == AuthState::LoggedOut && wasLoggedIn) {
    CloseProFeatures();
  }
  // The one-tap Top 200 claim runs for the sign-in, whether or not a window
  // shows (Top200Claim.h): opened at sign-in (at launch too), a fresh one at a
  // repeated push as above, closed at sign-out with its notification.
  if (state == AuthState::LoggedIn) {
    OpenTop200Claim();
  } else if (state == AuthState::LoggedOut) {
    CloseTop200Claim();
    KeepTop200Reminder(top200claim::Reminder{});
  }
  // The connection reminder follows the sign-in too (ReengageReminders.h): a
  // sign-in, the launch's from the stored one included, keeps the sdk's plan
  // for this network space; a sign-out cancels everything, the reminder on
  // screen included, and keeps the plan the cleared space has, which is none.
  if (state == AuthState::LoggedIn) {
    reminders_.Reschedule();
  } else if (state == AuthState::LoggedOut && wasLoggedIn) {
    reminders_.Cancel();
    reminders_.Reschedule();
  }
  // a sign-in or sign-out ends the session the out-of-balance state describes
  // (the sdk's start gate starts over with the space's next sign-in)
  if (state == AuthState::LoggedIn || (state == AuthState::LoggedOut && wasLoggedIn)) {
    rawInsufficientBalance_ = false;
    insufficientBalance_ = false;
    balanceExhausted_ = false;
    // a connect the previous session asked for must not start in this one
    connectRequested_ = false;
    ClearBalanceRecovery();
    // and its client limit hold ends with it, with the tray's notice
    // (ClientLimitNoticeTracker.Reset) and the plan it was read against
    clientLimit_.reset();
    ApplyClientLimitTray(clientLimitTracker_.reset());
    clientLimitNotice_.reset();
    PublishClientLimit();
    clientLimitBalanceLoaded_ = false;
    clientLimitBalancePro_ = false;
    // a low-data warning is about the previous session's balance
    lowDataWarningMessage_.clear();
    PublishLowDataWarning();
  }
  // the tray always reflects state; only push into the window when it is
  // actually visible (resynced on show) so a hidden window doesn't churn.
  if (windowVisible_ && window_) {
    if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) {
      self->OnAuthStateChanged(state, error);
      authErrorUndelivered_ = false;  // a presented window has it now
    }
  }
  // "Signed in" only after a real sign-in (owner, 2026-12-04): one that was
  // signing in, or a refused one that the device list let through. Not the
  // stored sign-in each start reports, nor a server switch into one.
  if (state == AuthState::LoggedIn &&
      (previous == AuthState::Authenticating || previous == AuthState::Error)) {
    tray_.ShowBalloon(Localized("app_name"), Localized("signed_in"));
  }
  // a window already on screen when the sign-in lands
  ObserveWelcomeBack();
}

void AppController::OnTunnelState(const proto::TunnelStatus& status) {
  const bool isUp = (status.state == proto::TunnelState::Up);
  // the tunnel as the last status had it, before this one (connected_ is
  // false until the first status: a tunnel found up at the start is an edge)
  const bool wasConnected = connected_;
  // #27: health evidence is scoped to the tunnel session that produced it. Any
  // transition — down, up-from-down, error — invalidates it; only a steady Up
  // keeps it. Without this, a tray showing Degraded when the window was hidden
  // would keep saying so across a reconnect that fixed everything (stats stop
  // flowing while hidden, so nothing else would ever correct it).
  if (!(connected_ && isUp)) trayHealth_.reset();
  // The SDK's no post-quantum exits notice is the device's state, not this
  // tunnel session's evidence, and each change of it pushes stats with the
  // window hidden too (SdkHost::BootstrapSession): held across the live
  // session's own transitions, dropped when no session is live.
  if (!proto::IsSessionLive(status.state)) {
    trayPostQuantumUnavailable_ = false;
    trayPostQuantumUnavailableLocation_.clear();
  }
  // --- #41: the service turned the tunnel off BY ITSELF ----------------------
  //
  // The one transition the user did not ask for, and therefore the only one that
  // has to announce itself. It is announced ONCE A STOP (FailsafeNotice.h),
  // because the reason persists in every subsequent status until the next start
  // — through a restart of this app and a reconnect of the pipe too — and a
  // balloon per poll would be worse than silence.
  //
  // The balloon is deliberately the channel: this fires when the window may not
  // exist (closed to tray), and it is exactly then that the owner is looking at
  // a machine whose internet just changed with no explanation on screen.
  // Only the service's own status carries a reason, and its protocol version.
  const bool wasAnnounced = failsafeNotice_.announced();
  const bool announce = failsafeNotice_.Observe(0 < status.protocol_version,
                                                proto::IsFailsafeStop(status.stop_reason));
  if (failsafeNotice_.announced() != wasAnnounced) {
    SaveAppPref(kFailsafeAnnouncedPrefKey, failsafeNotice_.announced());
  }
  if (announce) {
    const bool stillBlocked = status.wfp_state != "off";
    LogWarn("app: the service stopped the tunnel by itself ({}); the machine is "
            "{}",
            status.stop_reason,
            stillBlocked ? "STILL BLOCKED (kill switch on)"
                         : "back on its normal connection, unprotected");
    tray_.ShowBalloon(
        Localized("app_name"),
        stillBlocked
            // Kill switch ON. The promise is being kept, so the copy leads with
            // that rather than apologising: traffic is held, except the apps
            // and sites the user chose to bypass (owner 2026-12-21: the kill
            // switch lets those out), and the escape is named because it is
            // one click away in this very menu.
            ? pages::AdvW(
                  "conn_tray_failsafe_blocked",
                  L"The tunnel could not carry traffic, so URnetwork shut it "
                  L"down. The kill switch holds traffic, except apps and sites "
                  L"you chose to bypass. Reconnect, or turn it off from this "
                  L"menu.")
            // Kill switch OFF. Two facts, in the order that matters to someone
            // whose internet just came back: what happened, then that they are
            // no longer protected.
            : pages::AdvW(
                  "conn_failsafe_restored",
                  L"URnetwork disconnected you to keep you online: the tunnel "
                  L"was up but nothing was getting through. Your traffic is "
                  L"going out normally now and is NOT protected. Press Connect "
                  L"to try again."));
  }
  connected_ = isUp;
  // an update notes it as it begins: its report says to connect again only
  // when there was a VPN to lose
  updates_.SetVpnConnected(isUp);
  lastTunnelStatus_ = status;
  // The in-app re-engagement's one fact from here (ReengageReminders.h): the
  // tunnel connected, was found up at the start, or stopped after being up.
  // Each restarts the quiet stretch, and the reminders move with it. Nothing
  // is recorded while signed out or signing out.
  if (isUp != wasConnected) reminders_.RecordConnected();
  // a slow reading counts only with the tunnel up (ObserveSlowInternet)
  ObserveSlowInternet();
  UpdateTray();
  if (windowVisible_ && window_) {
    if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
      self->OnTunnelStateChanged(status);
  }
  // the service has said whether the tunnel is up: the welcome back can be asked
  ObserveWelcomeBack();
}

void AppController::OnTransportDelay(std::optional<slow::Reading> reading) {
  transportDelay_ = std::move(reading);
  ObserveSlowInternet();
  UpdateTray();
  // the pill follows the level directly; replayed on show
  if (windowVisible_ && window_) {
    if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
      self->OnTransportDelayChanged(transportDelay_);
  }
}

void AppController::ObserveSlowInternet() {
  // Signed in with the tunnel up, or nothing to say: no tunnel, no slow
  // internet to report, and a level from before it is stale.
  const tray::Facts facts = CurrentTrayFacts();
  std::optional<slow::Reading> reading;
  if (facts.signedIn && facts.statusKnown && facts.tunnel == tray::Tunnel::Up) {
    reading = transportDelay_;
  }
  const int64_t now = SteadyMillis();
  // first the sleep since the last time, which was not slow time
  slowTray_.Slept(slowSleep_.Take(CountingMillis(), StoppingMillis()), now);
  const slow::Presentation presentation = slowTray_.Observe(reading, now);
  if (slowTimer_) {
    slowTimer_.Stop();
    if (0 <= presentation.nextMillis) {
      slowTimer_.Interval(
          std::chrono::milliseconds(std::max<int64_t>(1, presentation.nextMillis - now)));
      slowTimer_.Start();
    }
  }
  if (slowRefreshTimer_) {
    const bool refreshing = presentation.phase == slow::Phase::Slow;
    if (refreshing && !slowRefreshTimer_.IsRunning()) slowRefreshTimer_.Start();
    if (!refreshing && slowRefreshTimer_.IsRunning()) slowRefreshTimer_.Stop();
  }
}

void AppController::SetSlowInternetNotify(bool on) {
  slowNotify_ = on;
  SaveAppPref(kSlowInternetNotifyPrefKey, on);
}

bool AppController::ConnectionRemindersEnabled() {
  const std::shared_ptr<ReengageInApp> reengage = sdk_.Reengage();
  // the sdk's default, with no space to read it from
  return reengage ? reengage->GetRemindersEnabled() : true;
}

void AppController::SetConnectionRemindersEnabled(bool on) {
  const std::shared_ptr<ReengageInApp> reengage = sdk_.Reengage();
  if (!reengage) return;
  LogInfo("app: connection reminders {}", on ? "switched on" : "switched off");
  reengage->SetRemindersEnabled(on);
  // the sdk's plan with the switch as it is now: none while it is off
  reminders_.Reschedule();
}

void AppController::ObserveWelcomeBack() {
  if (welcomeBackAsked_ || !windowVisible_ || !window_ || !lastTunnelStatus_) return;
  if (authState_ != AuthState::LoggedIn || !sdk_.IsLoggedIn()) return;
  // after the presentation, the auth push or the status that brought it here
  // has rendered
  OnUi([this] {
    if (welcomeBackAsked_ || !windowVisible_ || !window_) return;
    if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) {
      welcomeBackAsked_ = self->OfferWelcomeBack();
    }
  });
}

void AppController::ObserveProductUpdatesPrompt() {
  // before the welcome back was asked this is the run's first presentation,
  // whose ask is the welcome back's
  if (!welcomeBackAsked_ || !windowVisible_ || !window_) return;
  if (authState_ != AuthState::LoggedIn || !sdk_.IsLoggedIn()) return;
  // after the presentation's replays have rendered, as the welcome back
  OnUi([this] {
    if (!windowVisible_ || !window_) return;
    if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) {
      self->OfferProductUpdatesPrompt();
    }
  });
}

bool AppController::PostBittensorKeyReminder() {
  const bool posted = tray_.ShowBalloon(Localized("bittensor_key_reminder_title_2"),
                                        Localized("bittensor_key_reminder_body_2"), kBalloonBittensorKey);
  LogInfo("app: the Bittensor key reminder {}", posted ? "was posted" : "could not be posted");
  return posted;
}

void AppController::OpenEarningsKeyScreen() {
  ShowWindow(nullptr);
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) {
    self->OpenEarningsKeyScreen();
  }
}

// ---- the one-tap Top 200 claim (Top200Claim.h) -----------------------------------

void AppController::OpenTop200Claim() {
  CloseTop200Claim();
  if (!sdk_.spaceReady() || !sdk_.IsLoggedIn()) return;
  if (const auto jwt = sdk_.ParsedJwt(); jwt && jwt->NetworkId) top200NetworkId_ = *jwt->NetworkId;
  top200OpenedAtMillis_ = UnixMillisNow();
  // an sdk thread, or inside a call on this one: only the hop
  Top200Claim::Shared().SetListener([this] { OnUi([this] { OnTop200Claim(); }); });
  if (!Top200Claim::Shared().Open(sdk_.space())) return;
  // a moment kept from the last run is waited for, until the sdk says otherwise
  ArmTop200Reminder();
  OnTop200Claim();
}

void AppController::CloseTop200Claim() {
  if (top200Timer_) top200Timer_.Stop();
  Top200Claim::Shared().SetListener(nullptr);
  Top200Claim::Shared().Close();
  top200NetworkId_.clear();
}

void AppController::OnTop200Claim() {
  const auto now = Top200Claim::Shared().Snapshot();
  if (!now) return;  // closed since
  // not known, or for no network this app can name: what is kept, or on screen, stays
  if (now->remindKnown && !top200NetworkId_.empty()) {
    KeepTop200Reminder(top200claim::ReminderAfter(top200Reminder_, top200NetworkId_, now->remindAtMillis));
    ArmTop200Reminder();
  }
  if (!windowVisible_ || !window_) return;  // read again on show
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) self->OnTop200ClaimChanged();
}

void AppController::KeepTop200Reminder(top200claim::Reminder const& next) {
  if (next == top200Reminder_) return;
  // taken back, or moved: the one on screen is not true any more
  if (top200Reminder_.posted && !next.posted) tray_.HideBalloon(kBalloonTop200Claim);
  top200Reminder_ = next;
  // off this thread, in the order the changes came
  sdk_.PostFileWork("the Top 200 claim's reminder", [next] {
    SaveAppPref(kTop200ReminderPrefKey, nlohmann::json{{kTop200ReminderNetworkKey, next.networkId},
                                                       {kTop200ReminderAtKey, next.atMillis},
                                                       {kTop200ReminderPostedKey, next.posted}});
  });
}

void AppController::ArmTop200Reminder() {
  if (top200Timer_) top200Timer_.Stop();
  auto wait = top200claim::ReminderWaitMillis(top200Reminder_, top200NetworkId_, UnixMillisNow(),
                                              top200OpenedAtMillis_);
  if (!wait) return;
  if (*wait == 0) {
    if (PostTop200Reminder()) return;
    // the shell refused it: tried again later
    wait = top200claim::kReminderLongestWaitMillis;
  }
  if (!top200Timer_) {
    top200Timer_ = uiThread_.CreateTimer();
    top200Timer_.IsRepeating(false);
    top200Timer_.Tick([this](auto const&, auto const&) { ArmTop200Reminder(); });
  }
  top200Timer_.Interval(std::chrono::milliseconds(*wait));
  top200Timer_.Start();
}

bool AppController::PostTop200Reminder() {
  // Windows shows it as a toast while the app's notifications are allowed: there
  // is no permission to ask for
  const bool posted = tray_.ShowBalloon(Localized(top200claim::kReminderTitleKey),
                                        Localized(top200claim::kReminderBodyKey), kBalloonTop200Claim);
  LogInfo("app: the Top 200 claim's reminder {}", posted ? "was posted" : "could not be posted");
  if (!posted) return false;
  top200claim::Reminder kept = top200Reminder_;
  kept.posted = true;
  KeepTop200Reminder(kept);
  return true;
}

void AppController::OpenTop200Screen() {
  ShowWindow(nullptr);
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) self->OpenTop200Claim();
}

// ---- the data and plan alerts (DataPlanAlerts.h) ---------------------------------

void AppController::SetDataPlanAlertsOn(bool on) {
  dataPlanAlertsOn_ = on;
  SaveAppPref(kDataPlanAlertsPrefKey, on);
  LogInfo("app: data and plan alerts {}", on ? "switched on" : "switched off");
  // switched off, the notifications showing go too (P13); the tray keeps none
  // pending to cancel
  if (!on) {
    tray_.HideBalloon(kBalloonDataLow);
    tray_.HideBalloon(kBalloonProEnding);
  }
}

bool AppController::DataLowNoticeClosedToday() const {
  return dataLowClosedDay_ == planalerts::UtcDay(NowUnixSeconds());
}

void AppController::CloseDataLowNotice() {
  const int64_t today = planalerts::UtcDay(NowUnixSeconds());
  LogInfo("app: low data notice -> closed for the rest of the UTC day");
  dataLowClosedDay_ = today;
  SaveAppPref(kDataLowClosedDayPrefKey, today);
}

void AppController::CloseProEndingNotice() {
  const int64_t today = planalerts::UtcDay(NowUnixSeconds());
  LogInfo("app: Pro ending notice -> closed for the rest of the UTC day");
  proEndingClosedDay_ = today;
  SaveAppPref(kProEndingClosedDayPrefKey, today);
}

bool AppController::CountDataLowShown() {
  const int64_t today = planalerts::UtcDay(NowUnixSeconds());
  if (!planalerts::AlertShownCounts(dataLowShownDay_, today)) return false;
  dataLowShownDay_ = today;
  SaveAppPref(kDataLowShownDayPrefKey, today);
  return true;
}

bool AppController::CountProEndingShown() {
  const int64_t today = planalerts::UtcDay(NowUnixSeconds());
  if (!planalerts::AlertShownCounts(proEndingShownDay_, today)) return false;
  proEndingShownDay_ = today;
  SaveAppPref(kProEndingShownDayPrefKey, today);
  return true;
}

void AppController::ObserveDataPlanAlerts(BalanceSnapshot const& snapshot) {
  if (!snapshot.loaded) return;
  const int64_t now = NowUnixSeconds();
  const int64_t today = planalerts::UtcDay(now);
  // Windows' switches for the app's notifications: read only when one would
  // go out (a registry read)
  const auto permitted = [] { return ReengageNotificationsPermitted(); };

  // low data, a free plan: once a UTC day, while the window is out of sight
  const bool low = planalerts::DataLow(snapshot.loaded, snapshot.isPro, snapshot.startBalanceByteCount,
                                       snapshot.availableByteCount);
  if (!low) {
    // new data arrived, or the plan is Pro now: the notification is over
    tray_.HideBalloon(kBalloonDataLow);
  } else if (planalerts::DataLowNotifies(low, dataPlanAlertsOn_, true, InBackground(), today,
                                         dataLowNotifiedDay_) &&
             permitted()) {
    const bool posted =
        tray_.ShowBalloon(Localized("data_low_title"), DataLowNotificationBodyText(snapshot), kBalloonDataLow);
    LogInfo("app: the low data notification {}", posted ? "was posted" : "could not be posted");
    // one that went out is today's; the shell's refusal is tried again
    if (posted) {
      dataLowNotifiedDay_ = today;
      SaveAppPref(kDataLowNotifiedDayPrefKey, today);
    }
  }

  // a year of Pro that ends without renewing: once per end, from 14 days
  // before it (a coin's year not before its paid term ends); only a gift's, a
  // grant's or a store's (P7), never a coin's year's or x402's
  const std::optional<int64_t> end = ProEndingEnd(snapshot, now);
  const bool ending = ProEndingDueAt(snapshot, now);
  if (!ending) {
    // renewed, or over: the notification is over too (P12)
    tray_.HideBalloon(kBalloonProEnding);
  } else if (planalerts::ProEndingNotifies(ending, ProEndingNotifiesFor(snapshot, now), dataPlanAlertsOn_, true,
                                           *end, proEndingNotifiedEnd_) &&
             permitted()) {
    const bool posted =
        tray_.ShowBalloon(ProEndingTitleText(*end), Localized("pro_ending_body"), kBalloonProEnding);
    LogInfo("app: the Pro ending notification {}", posted ? "was posted" : "could not be posted");
    if (posted) {
      proEndingNotifiedEnd_ = *end;
      SaveAppPref(kProEndingNotifiedEndPrefKey, *end);
    }
  }
}

// ---- the trial reminder (SubscriptionState.h) -----------------------------------

void AppController::SetTrialReminderOn(bool on) {
  trialReminderOn_ = on;
  SaveAppPref(kTrialReminderPrefKey, on);
  ApplyTrialReminder();
}

void AppController::ApplyTrialReminder() {
  // Safe at any time: while the tracker does not know the trial yet (right
  // after a launch) its plan leaves the reminder as it is.
  const std::optional<SubscriptionBalanceStore::TrialReminderPlans> plans =
      balance_.TrialReminderPlan(trialReminderOn_, trialReminder_.scheduledId);
  if (!plans) return;  // signed out
  // The plan as the trial family's local notifications, kept by the
  // connection reminders' timer under the family's own key: a schedule
  // replaces what is pending there, a cancel withdraws it, none leaves it.
  reminders_.ApplyPlan(plans->notifications);
  // a reminder the plan cancels or replaces goes from the screen too
  if (!plans->plan.cancelId.empty()) tray_.HideBalloon(kBalloonTrialReminder);
  KeepTrialReminder(substate::KeptAfterPlan(trialReminder_, plans->plan));
  // A reminder whose moment came posts now if the plan keeps it for a trial
  // the tracker knows. Not known yet, it waits for the details: the state
  // change that brings them applies the plan again.
  if (substate::ReminderPostsNow(trialReminder_, plans->plan, balance_.CurrentSubscriptionState().trialKnown)) {
    PostTrialReminder();
  }
}

void AppController::OnTrialReminderDue() {
  const substate::TrialReminderKept kept = substate::KeptAtMoment(trialReminder_);
  if (!kept.due) return;  // canceled since, or shown
  trialReminder_ = kept;
  // With the window hidden nothing reads the balance, so this read makes the
  // tracker's state the account's now, and the plan is applied once it
  // settles: it posts the reminder while it keeps it (ApplyTrialReminder).
  balance_.FetchThen([this] { ApplyTrialReminder(); });
}

void AppController::PostTrialReminder() {
  if (!trialReminder_.pending) return;
  // Its words now, in the reader's language. The tray's notification, which
  // Windows shows as a toast while the app's notifications are allowed, and
  // drops quietly while they are not: there is no permission to ask for. Its
  // click opens Account's plan pane.
  const bool posted = tray_.ShowBalloon(substate::TrialReminderTitleText(*trialReminder_.pending),
                                        substate::TrialReminderBodyText(*trialReminder_.pending),
                                        kBalloonTrialReminder);
  LogInfo("app: the trial reminder {}", posted ? "was posted" : "could not be posted");
  // only one that went out is shown; the shell's refusal is tried again at
  // the next plan
  if (!posted) return;
  KeepTrialReminder(substate::KeptAfterShown(trialReminder_));
}

void AppController::KeepTrialReminder(substate::TrialReminderKept const& kept) {
  const std::string before = substate::KeptIdAcrossRuns(trialReminder_);
  trialReminder_ = kept;
  const std::string after = substate::KeptIdAcrossRuns(trialReminder_);
  if (after != before) SaveAppPref(kTrialReminderShownIdPrefKey, after);
}

bool AppController::OpenHotspotProxyLink(const std::string& link) {
  // the sdk's parser decides what is one; the link is not logged
  bool hotspotProxyLink = false;
  try {
    hotspotProxyLink = urnet::parseHotspotProxyDevicesLink(link).has_value();
  } catch (const std::exception&) {
    LogWarn("app: a link could not be read as a hotspot proxy link");
  }
  if (!hotspotProxyLink) return false;
  LogInfo("app: a hotspot proxy link opens the devices sheet");
  OpenHotspotProxySheet(link);
  return true;
}

void AppController::OpenHotspotProxySheet(const std::string& link) {
  ShowWindow(nullptr);
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) {
    self->OpenHotspotProxySheet(link);
  }
}

void AppController::OpenProgram(const std::string& programId) {
  ShowWindow(nullptr);
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) self->OpenSidecarProgram(programId);
}

void AppController::OpenProvider(const std::string& provider) {
  ShowWindow(nullptr);
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) self->OpenSidecarProvider(provider);
}

void AppController::OpenLeftOpen() {
  ShowWindow(nullptr);
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) self->OpenSidecarLeftOpen();
}

void AppController::OpenAccountPlan() {
  ShowWindow(nullptr);
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) {
    self->OpenAccountPlan();
  }
}

void AppController::OnStats(const LiveStats& stats) {
  // Reads on different threads finish out of order: one older than a snapshot
  // already applied would roll the tray and the window back (StatsReadOrder.h).
  if (!statsReadOrder_.Admit(stats.readSequence)) return;
  // #27: the tray is a stats consumer now — the aggregate health rides every
  // snapshot. Change-gated: stats push on every throughput tick, and a
  // Shell_NotifyIcon per second for an unchanged icon is churn for nothing.
  // A read that began after the held tap settled says what it left.
  const bool tapHeld = trayTap_.has_value();
  trayTap_ = taphold::AfterSnapshot(trayTap_, stats.gestureSettled);
  // The SDK's no post-quantum exits notice rides the same snapshot; its
  // location's name is external text, filtered as the connect page filters it.
  const std::string postQuantumUnavailableLocation =
      stats.postQuantumUnavailable
          ? kit::SanitizeExternalDisplayText(stats.postQuantumUnavailableLocation)
          : std::string();
  if (trayHealth_ != std::optional<health::State>{stats.health} ||
      tapHeld != trayTap_.has_value() ||
      trayPostQuantumUnavailable_ != stats.postQuantumUnavailable ||
      trayPostQuantumUnavailableLocation_ != postQuantumUnavailableLocation) {
    trayHealth_ = stats.health;
    trayPostQuantumUnavailable_ = stats.postQuantumUnavailable;
    trayPostQuantumUnavailableLocation_ = postQuantumUnavailableLocation;
    UpdateTray();
  }
  // The contract status is reset with the destination, the user's Disconnect
  // included, so the gate reads the sdk's latch, not the raw push (BalanceGate.h).
  rawInsufficientBalance_ = stats.insufficientBalance;
  connectRequested_ = stats.connected;
  FeedStartGate();
  ReactToBalance();
  ObserveBalanceRecovery();
  // the client limit notice follows the connection request
  ObserveClientLimit();
  // Live stats otherwise only matter to the window; push only when visible.
  // The window's gate and banner read the same latched state.
  if (windowVisible_ && window_) {
    if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) {
      LiveStats latched = stats;
      latched.insufficientBalance = insufficientBalance_;
      self->OnStatsChanged(latched);
    }
  }
}

void AppController::FeedStartGate() {
  // The sdk's start gate (connect_start_gate.go) keeps the out-of-balance
  // latch past the user's Disconnect; this tells it what the app reads: the
  // raw contract status, the balance with its age, the plan and the
  // confirmation poll. The notices and the window read its latched state.
  const std::shared_ptr<urnet::ConnectStartGate> gate = sdk_.StartGate();
  if (!gate) {
    insufficientBalance_ = rawInsufficientBalance_;
    balanceExhausted_ = false;
    return;
  }
  const BalanceSnapshot balance = balance_.Current();
  try {
    gate->setContractInsufficientBalance(rawInsufficientBalance_);
    gate->setAccountPro(balance.isPro);
    gate->setConfirmingPurchase(balance_.CurrentPoll().confirming);
    if (balance.loaded) {
      // the read as the store made it, with its age on the store's clock
      gate->setAccountBalance(balance.availableByteCount, balance.pendingByteCount, balance.isPro,
                              std::max<long long>(0, NowMs() - balance.fetchedAtMillis));
    }
    insufficientBalance_ = gate->getInsufficientBalance();
    balanceExhausted_ = gate->getBalanceExhausted();
  } catch (const std::exception& e) {
    LogWarn("app: the start gate could not be told the balance: {}", e.what());
  }
}

void AppController::ReactToBalance() {
  // The sinks the shared reaction may use. Disconnect is the user path and is
  // never called from there: out of balance, capture stays until the user
  // disconnects, so nothing leaves outside the tunnel without them knowing.
  struct Sinks {
    AppController& app;
    void Notice() {
      // one line per posted notice: the acceptance driver counts these, since
      // a balloon cannot be read back from the shell
      LogInfo("app: insufficient balance notice posted");
      app.ShowRefusalNotice(/*dataLimit=*/false);
    }
    void DataLimitNotice() {
      LogInfo("app: data limit notice posted");
      app.ShowRefusalNotice(/*dataLimit=*/true);
    }
    // the sdk's quiet time, one for both notices
    bool QuietTimeAlerts() {
      const bool alerts = app.refusalNoticeQuietTime_.post();
      if (!alerts) LogInfo("app: refusal notice back within the quiet time: no balloon");
      return alerts;
    }
    void NoticeEnded() { app.refusalNoticeQuietTime_.remove(); }
    void Disconnect() { app.sdk_.Disconnect(); }
  } sinks{*this};
  const BalanceSnapshot balance = balance_.Current();
  const bool confirming = balance_.CurrentPoll().confirming;
  urnw::balance::ReactToBalancePush(balanceNotice_, insufficientBalance_, balance.isPro,
                                    confirming, sinks);
  dataLimit_ = dataLimitGate_.Observe(rawInsufficientBalance_, balance.loaded, balance.isPro,
                                      confirming);
  urnw::balance::ReactToDataLimitPush(dataLimitNotice_, rawInsufficientBalance_, dataLimit_,
                                      sinks);
  PublishDataLimit();
}

void AppController::ShowRefusalNotice(bool dataLimit) {
  const gesture::ServiceFacts facts = CurrentServiceFacts();
  const char* line = urnw::datainfo::TrafficLineKey(
      dataLimit, urnw::balance::TrafficLineFor(connectRequested_, facts.routesInstalled,
                                               gesture::WfpInForce(facts)));
  // what the traffic is doing, else what Pro adds or a data pack does
  tray_.ShowBalloon(Localized(urnw::datainfo::AlertTitleKey(dataLimit)),
                    Localized(line ? line : urnw::datainfo::OutOfDataBodyKey(dataLimit)));
}

void AppController::PublishDataLimit() {
  if (!windowVisible_ || !window_) return;
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
    self->SetDataLimit(dataLimit_);
}

bool AppController::OutOfBalance() const {
  // the sdk's start gate: latched out of balance, not Pro, no purchase being
  // confirmed
  const std::shared_ptr<urnet::ConnectStartGate> gate = sdk_.StartGate();
  if (!gate) {
    return urnw::balance::OutOfBalance(insufficientBalance_, balance_.Current().isPro,
                                       balance_.CurrentPoll().confirming);
  }
  try {
    return gate->getOutOfBalance();
  } catch (const std::exception&) {
    return false;
  }
}

urnw::balance::AccountBalance AppController::CurrentAccountBalance() const {
  const BalanceSnapshot balance = balance_.Current();
  urnw::balance::AccountBalance b;
  b.known = balance.loaded;
  b.pro = balance.isPro;
  b.availableBytes = balance.availableByteCount;
  b.openTransferBytes = balance.pendingByteCount;
  b.fetchedAtMs = balance.fetchedAtMillis;
  return b;
}

long long AppController::NowMs() const {
  // the same monotonic clock the store stamps its fetches with
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

void AppController::ShowUpgradeForBlockedConnect() {
  // Deferred: a row click lands here from inside the location chooser, whose
  // dialog must close before the upgrade sheet can show.
  OnUi([this] {
    ShowWindow(nullptr);
    if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
      self->OpenUpgradeForBlockedConnect();
  });
}

void AppController::WaitOnBalance(std::function<void()> refused) {
  if (!refused) return;
  balanceRecovery_.StartRefused(std::move(refused), NowMs());
  PublishBalanceRecovery();
}

void AppController::ClearBalanceRecovery() {
  balanceRecovery_.Clear();
  PublishBalanceRecovery();
}

void AppController::ObserveBalanceRecovery() {
  // the balance as the store read it, on the same monotonic clock
  auto step = balanceRecovery_.Observe(OutOfBalance(), connectRequested_, CurrentAccountBalance(),
                                       NowMs());
  PublishBalanceRecovery();
  if (step.kind == urnw::balance::RecoveryStepKind::None) return;
  LogInfo("app: the balance is back: retrying the connect it blocked");
  // Past the gate: the recovery decided on a fresh balance, and a held
  // connection keeps the gate latched until the rebuild replaces it.
  if (step.kind == urnw::balance::RecoveryStepKind::Start) {
    sdk_.RetryRefusedConnect(step.target);
  } else {
    // the held connection's selection, read on the session worker
    sdk_.RetryRefusedConnect([this] { sdk_.ConnectSelected(); });
  }
  tray_.ShowBalloon(Localized("app_name"), Localized("insufficient_balance_reconnecting"));
}

void AppController::PublishBalanceRecovery() {
  if (!windowVisible_ || !window_) return;
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
    self->SetBalanceRecovery(balanceRecovery_.State());
}

// ---- the client limit hold (ClientLimitNotice.h) ------------------------------

void AppController::OnClientLimit(std::optional<clientlimit::Reading> reading) {
  if (clientlimit::Held(reading) != clientlimit::Held(clientLimit_)) {
    LogInfo("app: the platform {} this device for its network's client limit (prompt {})",
            clientlimit::Held(reading) ? "holds off" : "no longer holds off",
            reading ? reading->prompt : std::string());
  }
  clientLimit_ = std::move(reading);
  ObserveClientLimit();
}

void AppController::ObserveClientLimit() {
  // The window's notice: while held and a connection is requested. The words
  // and buttons follow the sdk's prompt.
  const std::optional<clientlimit::Notice> notice =
      clientlimit::NoticeFor(clientLimit_, connectRequested_);
  if (notice != clientLimitNotice_) {
    clientLimitNotice_ = notice;
    PublishClientLimit();
  }
  // The tray's notice, as the sdk decides it for every platform: once per
  // connection request, quietly when the hold returns or its prompt changes,
  // and gone with the hold or the request. Nothing here disconnects.
  std::optional<urnet::ClientLimitStatus> status;
  if (clientLimit_) {
    urnet::ClientLimitStatus s;
    s.Status = clientLimit_->status;
    s.RetryTime = clientLimit_->retryTimeMillis;
    s.Prompt = clientLimit_->prompt;
    status = std::move(s);
  }
  ApplyClientLimitTray(clientLimitTracker_.update(status, connectRequested_));
}

void AppController::ApplyClientLimitTray(const std::string& action) {
  const clientlimit::TrayStep step = clientlimit::TrayStepFor(action, InBackground());
  switch (step) {
    case clientlimit::TrayStep::None:
      return;
    case clientlimit::TrayStep::Withdraw:
      tray_.HideBalloon(kBalloonClientLimit);
      return;
    case clientlimit::TrayStep::Alert:
    case clientlimit::TrayStep::Quiet: {
      // the notice's words: a post or an update only comes with a hold
      const clientlimit::Notice notice = clientLimitNotice_.value_or(clientlimit::Notice{});
      const bool quiet = step == clientlimit::TrayStep::Quiet;
      // one line per posted notice, as the balance notice logs: a balloon
      // cannot be read back from the shell
      LogInfo("app: client limit notice posted{}", quiet ? " (quietly)" : "");
      tray_.ShowBalloon(Localized(clientlimit::kTitleKey),
                        clientlimit::MessageText(clientlimit::MessageKey(notice)),
                        kBalloonClientLimit, quiet);
      return;
    }
  }
}

void AppController::PublishClientLimit() {
  if (!windowVisible_ || !window_) return;
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
    self->SetClientLimitNotice(clientLimitNotice_);
}

bool AppController::InBackground() const { return !windowVisible_ || !windowFocused_; }

// ---- the low-data warning (sdk LowDataWarningForBalance) ---------------------

void AppController::OnLowDataWarning(const urnet::LowDataWarning& warning) {
  // a free plan's low data is the low data notice's (DataPlanAlerts.h, a
  // fifth of the day's data and Get Pro), so the sdk's warning is a Pro
  // plan's alone: one notice for one thing
  if (!planalerts::SdkLowDataWarningShows(balance_.Current().isPro)) {
    LogInfo("app: low data warning ({}) left to the low data notice: the plan is free", warning.Kind);
    return;
  }
  // the amount as the usage bar and the data sheet print it
  const std::wstring amount = Widen(FormatByteCountCompact(warning.AvailableByteCount));
  const int64_t percent = warning.AvailablePercent;
  lowDataWarningMessage_ = warning.Kind == urnet::LowDataWarningKindPercent
                               ? Format("low_data_warning_percent", percent, amount)
                               : Format("low_data_warning_byte_count", amount);
  // one line per warning, as the other notices log: a balloon cannot be read
  // back from the shell
  LogInfo("app: low data warning posted ({})", warning.Kind);
  // with the window in front, its notice says it
  if (InBackground()) {
    tray_.ShowBalloon(Localized("low_data_warning_title"), lowDataWarningMessage_,
                      kBalloonLowDataWarning);
  }
  PublishLowDataWarning();
}

void AppController::OnLowDataWarningEnded() {
  // the tray's notification, if it is still on screen
  tray_.HideBalloon(kBalloonLowDataWarning);
  if (lowDataWarningMessage_.empty()) return;
  LogInfo("app: low data warning -> over, new data arrived");
  lowDataWarningMessage_.clear();
  PublishLowDataWarning();
}

// ---- the hotspot proxy's join notification (sdk PROXY-DEVICES.md) ----------

void AppController::OnProxyDeviceJoined(hotspotproxy::JoinNotice const& notice) {
  // A device names itself to the hotspot: its name is external text, filtered
  // as the window filters a network's name. One line per join, as the other
  // notices log, without the device's name or address.
  const std::wstring body = Format("hotspot_proxy_device_joined_body",
                                   Widen(kit::SanitizeExternalDisplayText(notice.name)));
  // what its click opens (the tray's click names no notification of its own)
  proxyJoinLink_ = notice.link;
  const bool posted =
      tray_.ShowBalloon(Localized("hotspot_proxy_device_joined_title"), body, kBalloonHotspotProxyDeviceJoined);
  LogInfo("app: a device joined the hotspot proxy: notification {}", posted ? "posted" : "refused");
}

void AppController::PublishLowDataWarning() {
  if (!windowVisible_ || !window_) return;
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
    self->SetLowDataWarning(lowDataWarningMessage_);
}

void AppController::DismissLowDataWarning() {
  LogInfo("app: low data warning -> closed");
  lowDataWarningMessage_.clear();
}

void AppController::RetryClientLimit() {
  LogInfo("app: client limit notice -> Retry");
  sdk_.RetryClientLimit();
}

// ---- the network's Pro features in use (ProFeaturesNotice.h) --------------------
//
// The sdk's ProFeaturesViewController decides everything the notice says and
// when the main window says it; this holds the one controller of the sign-in.
// It is the Api's, not the device's, so it reads whether or not a tunnel is up.
// Every call on it returns at once (the read runs on the sdk's goroutines), so
// all of this runs on the UI thread; its listener, called on an sdk thread or
// from inside a call, only hops here with the snapshot by value. There is no
// tray notification for it (owner, 2026-11-11): the window's notice is all.

void AppController::OpenProFeatures() {
  CloseProFeatures();  // a repeated sign-in push opens a fresh one
  // IsLoggedIn(), not apiReady(): apiReady is set at SDK init, not at sign-in
  if (!sdk_.apiReady() || !sdk_.IsLoggedIn()) return;
  try {
    proFeatures_.emplace(sdk_.api().openProFeaturesViewController());
  } catch (const std::exception& e) {
    LogError("app: could not open the Pro features controller: {}", e.what());
    proFeatures_.reset();
    return;
  }
  if (!*proFeatures_) {
    // a handle of 0: the sdk refused the Api
    LogError("app: the sdk opened no Pro features controller");
    proFeatures_.reset();
    return;
  }
  const std::uint64_t generation = proFeaturesGeneration_;
  try {
    proFeaturesSub_.emplace(proFeatures_->addProFeaturesListener(
        [this, generation](std::optional<urnet::ProFeaturesSnapshot> snapshot) {
          // an sdk thread, or inside a call on this one: only the hop
          if (!snapshot) return;
          OnUi([this, generation, snapshot = std::move(*snapshot)] {
            OnProFeatures(generation, snapshot);
          });
        }));
    // the first read of the network's proxies, then one every hour while open
    proFeatures_->start();
  } catch (const std::exception& e) {
    LogError("app: could not start the Pro features controller: {}", e.what());
  }
}

void AppController::CloseProFeatures() {
  ++proFeaturesGeneration_;  // a snapshot already queued for it is dropped
  proFeaturesSub_.reset();   // unsubscribes, before the controller closes
  if (proFeatures_) {
    try {
      proFeatures_->stop();
      proFeatures_->close();
    } catch (const std::exception& e) {
      LogWarn("app: closing the Pro features controller failed: {}", e.what());
    }
    proFeatures_.reset();
  }
  proFeaturesErrorId_.clear();
  // its notice goes with it; the next sign-in's controller says what shows
  SetProFeaturesNotice({});
  SetHostedProxies({});
}

void AppController::OnProFeatures(std::uint64_t generation,
                                  const urnet::ProFeaturesSnapshot& snapshot) {
  if (generation != proFeaturesGeneration_) return;  // a closed controller's
  const urnet::ProFeaturesStatus status = snapshot.Status.value_or(urnet::ProFeaturesStatus{});
  // one line per change of what shows and per failed read: the prompts and the
  // counts, never a proxy
  if (snapshot.MainPrompt != proFeaturesNotice_.prompt) {
    LogInfo("app: the Pro features notice says \"{}\" (the network's prompt \"{}\", {} SOCKS and {} "
            "WireGuard proxies)",
            snapshot.MainPrompt, status.Prompt, status.SocksProxyCount,
            status.WireguardProxyCount);
  }
  if (snapshot.ErrorId != proFeaturesErrorId_) {
    if (!snapshot.ErrorId.empty()) {
      LogWarn("app: the Pro features read failed ({}); the last status stands", snapshot.ErrorId);
    }
    proFeaturesErrorId_ = snapshot.ErrorId;
  }
  const urnet::HostedProxiesStatus hostedProxies =
      status.HostedProxies.value_or(urnet::HostedProxiesStatus{});
  SetProFeaturesNotice({snapshot.MainPrompt, hostedProxies.EndTime});
  SetHostedProxies({hostedProxies.Entry, hostedProxies.PartOfPro});
}

void AppController::SetProFeaturesNotice(profeatures::Notice notice) {
  if (notice == proFeaturesNotice_) return;
  proFeaturesNotice_ = std::move(notice);
  if (!windowVisible_ || !window_) return;  // resynced on show
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
    self->SetProFeaturesNotice(proFeaturesNotice_);
}

void AppController::SetHostedProxies(profeatures::HostedProxies hostedProxies) {
  if (hostedProxies == hostedProxies_) return;
  hostedProxies_ = std::move(hostedProxies);
  if (!windowVisible_ || !window_) return;  // resynced on show
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
    self->SetHostedProxies(hostedProxies_);
}

void AppController::RefreshProFeatures() {
  if (!proFeatures_) return;
  try {
    proFeatures_->refresh();
  } catch (const std::exception& e) {
    LogWarn("app: the Pro features refresh failed: {}", e.what());
  }
}

void AppController::DismissProFeaturesNotice() {
  LogInfo("app: Pro features notice -> Close");
  if (!proFeatures_) return;
  try {
    // the sdk withdraws it while its prompt stays the same, and says so in a
    // snapshot; the device list keeps showing the prompt
    proFeatures_->dismissMainNotice();
  } catch (const std::exception& e) {
    LogWarn("app: dismissing the Pro features notice failed: {}", e.what());
  }
}

gesture::ServiceFacts AppController::CurrentServiceFacts() const {
  gesture::ServiceFacts f;
  if (!lastTunnelStatus_) return f;
  // The pipe is up if the service has ever pushed us a status and has not since
  // told us it went away (OnServiceDisconnected pushes the honest all-defaults
  // status, which lands here).
  f.pipeUp = sdk_.ServiceConnected();
  f.known = f.pipeUp;
  f.state = lastTunnelStatus_->state;
  f.mode = lastTunnelStatus_->mode;
  f.routesInstalled = lastTunnelStatus_->routes_installed;
  f.wfpState = lastTunnelStatus_->wfp_state;
  f.stopReason = lastTunnelStatus_->stop_reason;
  f.heldForReconnect = lastTunnelStatus_->held_for_reconnect;
  return f;
}

std::optional<health::State> AppController::HeldTrayHealth() const {
  if (!trayTap_ || authState_ != AuthState::LoggedIn) return std::nullopt;
  return trayTap_->kind == taphold::Kind::Connect ? health::State::Connecting
                                                  : health::State::Disconnected;
}

void AppController::OnTapRecorded(std::uint64_t gesture, taphold::Kind kind) {
  trayTap_ = taphold::AfterTap(trayTap_, taphold::Hold{.gesture = gesture, .kind = kind});
  UpdateTray();
  if (!windowVisible_ || !window_) return;  // forwarded on show
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
    self->OnTapRecorded(gesture, kind);
}

health::State AppController::TrayHealth() const {
  if (const auto held = HeldTrayHealth()) return *held;
  if (trayHealth_) return *trayHealth_;
  return connected_ ? health::State::Connected : health::State::Disconnected;
}

tray::Facts AppController::CurrentTrayFacts() const {
  tray::Facts facts;
  // a sign-out's tail still running: signed out from its click, no action
  facts.signedIn = authState_ == AuthState::LoggedIn && sdk_.IsLoggedIn();
  facts.statusKnown = lastTunnelStatus_.has_value();
  if (lastTunnelStatus_) {
    facts.tunnel = tray::TunnelOf(lastTunnelStatus_->state);
    facts.routesInstalled = lastTunnelStatus_->routes_installed;
    facts.wfpState = lastTunnelStatus_->wfp_state;
    facts.failsafeStop = proto::IsFailsafeStop(lastTunnelStatus_->stop_reason);
    facts.heldForReconnect = lastTunnelStatus_->held_for_reconnect;
  }
  // a held tap's own state, connecting or disconnected, until it settles
  const std::optional<health::State> held = HeldTrayHealth();
  facts.health = held ? held : trayHealth_;
  facts.connectHeld = held == health::State::Connecting;
  facts.actionIsDisconnect = gesture::ActionIsDisconnect(CurrentServiceFacts(), TrayHealth());
  facts.postQuantumUnavailable = trayPostQuantumUnavailable_;
  return facts;
}

void AppController::UpdateTray() {
  // v1 maps provide=false. The icon shows connected, and the status says so,
  // only with the tunnel up and (#27) the aggregate health connected: "proven
  // working", so Evaluating/Degraded keep the not-connected art. With no stats
  // since the tunnel came up its own claim stands (TrayConnectionState.h).
  const tray::View view = tray::Decide(CurrentTrayFacts());
  // The slow states (SlowInternet.h) as the dwell has them, over Connected
  // only: every other status says something more urgent. While slow, the
  // tunnel for the depth stands in for the connected art.
  const slow::TrayView slowView =
      slowTray_.Decide(view.status == tray::Status::Connected, slowNotify_);
  tray_.SetState(view.connectedIcon ? TrayState::NoProvideConnect
                                    : TrayState::NoProvideNoConnect,
                 slowView.icon);
  // "URnetwork — Connected": the app name, then the status. The em dash is
  // punctuation, not text. The health words reuse the connect page's exact
  // strings (same ids), so the tooltip and the status line can never name the
  // same state differently.
  std::wstring status;
  switch (view.status) {
    case tray::Status::None:
      break;
    case tray::Status::Connected:
      status = Localized("connected");
      break;
    case tray::Status::FindingProviders:
      status = pages::AdvW("conn_finding_providers", L"Finding providers…");
      break;
    case tray::Status::Degraded:
      status = pages::AdvW("conn_degraded", L"Connection degraded — reconnecting");
      break;
    case tray::Status::Connecting:
      // a connect in progress, the tunnel starting or up with no provider yet
      status = Localized("connecting_status_indicator");
      break;
    case tray::Status::Failed:
      // a start the service could not finish, or the window honesty layer's
      // terminal outcome (track 2): the page shows the reason and a Retry
      status = pages::AdvW("conn_failed", L"Couldn't connect");
      break;
    case tray::Status::PostQuantumUnavailable:
      // the SDK's notice, in the connect page's words (owner, 2026-11-24)
      status = urnw::Format("post_quantum_no_exits",
                            urnw::Widen(trayPostQuantumUnavailableLocation_));
      break;
    // #41: states that are not "disconnected" though no tunnel is up, which the
    // app name alone would render as an idle machine. The icon keeps the
    // ordinary not-connected art, so the tooltip carries the distinction.
    case tray::Status::Disconnecting:
      // routes still installed with nothing carrying them (the owner's bug A):
      // the transient word, as the stop is in flight
      status = pages::AdvW("conn_tray_disconnecting",
                           L"Disconnecting — traffic is still going through the tunnel");
      break;
    case tray::Status::BlockedKillSwitch:
      // blocked on purpose and nothing is leaking; the menu's lift item undoes it
      status = pages::AdvW("conn_tray_blocked_kill_switch", L"Blocked (kill switch on)");
      break;
    case tray::Status::BlockedNoTunnel:
      // a policy the kill switch did not put there, outliving its tunnel: blocked,
      // and the honest word for it is not "kill switch"
      status = pages::AdvW("conn_tray_blocked_no_tunnel",
                           L"Blocked — leak protection is still in force with no tunnel up");
      break;
    case tray::Status::FailsafeStopped:
      status = pages::AdvW("conn_tray_failsafe_stopped", L"Disconnected (the tunnel failed)");
      break;
  }
  std::wstring tip = Localized("app_name");
  // "URnetwork — Slow internet (↑ 640 ms · ↓ 1.2 s)": the words, and the
  // numbers while the shell's 127 characters have room for them
  const bool fallback = slowTray_.presentation().fallback;
  switch (slowView.tip) {
    case slow::Tip::Status:
      break;
    case slow::Tip::Slow:
      status = slow::SlowStatus(
          Localized(fallback ? "slow_internet_fallback_title" : "slow_internet"),
          slowTray_.slowReading(), tip.size() + 3);
      break;
    case slow::Tip::Recovered:
      status = Localized("slow_internet_recovered");
      break;
  }
  if (!status.empty()) tip += L" — " + status;
  tray_.SetTooltip(tip);
  // Once per slow episode, when the setting is on (the moment is spent either
  // way). One line per posted notice: a balloon cannot be read back from the
  // shell.
  if (slowView.postBalloon) {
    LogInfo("app: slow internet notice posted");
    tray_.ShowBalloon(
        Localized(fallback ? "slow_internet_fallback_title" : "slow_internet"),
        Localized(fallback ? "slow_internet_fallback_body" : "slow_internet_still_connected"));
  }
}

void AppController::ShowWindow(const POINT* anchor) {
  // Every caller of this arrives from the tray icon's window procedure, and a
  // C++ exception must not unwind out of one (TrayIcon::WndProc catches as the
  // last resort, but by then the message is generic). Everything this path does
  // — creating the window, asking it for its HWND, wiring its events, moving it,
  // and starting the presentation controllers in ReconcileWindowPresentation —
  // is a WinRT call that can throw.
  // A quit is in progress: the window reference was just released on purpose,
  // and rebuilding it from a racing activation (deep link, relaunch) would
  // resurrect the exact timers the shutdown drain exists to stop.
  if (quitting_.load(std::memory_order_acquire)) return;
  try {
    ShowWindowImpl(anchor);
  } catch (winrt::hresult_error const& e) {
    LogError("app: showing the window failed: {}", Narrow(std::wstring{e.message()}));
    FailVisible(L"URnetwork's window could not be opened.\n\n"
                L"The app is still running in the notification area.",
                std::wstring{e.message()});
  } catch (const std::exception& e) {
    LogError("app: showing the window failed: {}", e.what());
    FailVisible(L"URnetwork's window could not be opened.\n\n"
                L"The app is still running in the notification area.",
                Widen(e.what()));
  }
}

void AppController::ShowWindowImpl(const POINT* anchor) {
  if (!window_) {
    // First open. This is where XAML actually parses MainWindow.xaml and the
    // resource lookups run, so it is the second place the app can fail with
    // nothing on screen (the first is the tray icon): a click that produces no
    // window and no message would send the owner back to guessing.
    LogInfo("app: creating the main window");
    window_ = winrt::make<winrt::URnetwork::implementation::MainWindow>();
    // Closing the window hides to tray (the tunnel keeps running); the tray
    // "Quit" is the only real exit (macOS parity). Wired once, on creation.
    if (auto native = window_.try_as<::IWindowNative>()) {
      HWND hwnd = nullptr;
      native->get_WindowHandle(&hwnd);
      windowHwnd_ = hwnd;
      LogInfo("app: main window created (hwnd {})", reinterpret_cast<uintptr_t>(hwnd));
      // The native shell: Mica (or the solid fallback), brand caption buttons,
      // the compact default size and the saved placement. Before this the window
      // was never sized at all and opened filling the whole work area.
      //
      // The return value matters: if it restored a position the user chose, the
      // anchor block below must not overwrite it one statement later.
      applyingPlacement_ = true;
      ownPlacement_ = shell::ApplyNativeShell(window_, hwnd);
      applyingPlacement_ = false;
      auto windowId = winrt::Microsoft::UI::GetWindowIdFromWindow(hwnd);
      auto appWindow = winrt::Microsoft::UI::Windowing::AppWindow::GetFromWindowId(windowId);
      appWindow.Closing(
          [this](winrt::Microsoft::UI::Windowing::AppWindow const&,
                 winrt::Microsoft::UI::Windowing::AppWindowClosingEventArgs const& args) {
            if (quitting_) return;  // real quit from the tray — allow the close
            args.Cancel(true);      // otherwise closing hides to tray
            HideWindow();
          });
      // The user moving or resizing the window is what makes the placement
      // THEIRS - and that happens long before the first save. Without this the
      // anchor kept overriding a drag on a first run, which is the state every
      // new user is in.
      appWindow.Changed(
          [this](winrt::Microsoft::UI::Windowing::AppWindow const&,
                 winrt::Microsoft::UI::Windowing::AppWindowChangedEventArgs const& args) {
            if (!args.DidPositionChange() && !args.DidSizeChange()) return;
            OnWindowPlacementChanged();
          });
      // whatever ApplyNativeShell just did was OURS, not the user's
      NoteAppliedPlacement();
    }
    // --preview-ui: the signed-in shell with no session, so the screens behind
    // sign-in can be looked at before they are called done (Startup.h).
    if (const std::string preview = PreviewUiDestination(); !preview.empty()) {
      previewUi_ = true;
      if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>())
        self->EnterPreviewUi(preview);
    }
    // Minimize/restore tracking. windowShown_ only knows about the tray
    // (ShowWindow/HideWindow); the minimize box passes through neither, so
    // without this the presentation would keep burning CPU into a taskbar
    // button. XAML's Window.VisibilityChanged reports Visible=false on
    // minimize as well as on AppWindow.Hide(), so it covers both teardown
    // states; the handler re-reads IsIconic instead of trusting args.Visible()
    // (see SyncWindowMinimized for why). Window.Activated does not feed the
    // presentation gate: focus loss used to stop the presentation, and the
    // rebuild-on-refocus was the reset the owner reported.
    window_.VisibilityChanged([this](auto const&, auto const&) {
      SyncWindowMinimized();
      ReconcileWindowPresentation();
    });
    // Activation feeds the purchase-confirmation poll and nothing else of the
    // presentation. A hosted checkout leaves this window visible behind the
    // browser, so without focus the confirmation budget burned while the user
    // paid and came back to a false "timed out" (UPGRADE.md D1). It also says
    // whether the user is looking at the window, which decides whether the
    // client limit notice goes to the tray as well (InBackground). Coming to
    // the front (a show from the tray, a restore, a click back) reads the
    // network's proxies again, as the sdk asks: one made or removed on ur.io
    // meanwhile changes the Pro features notice.
    window_.Activated([this](auto const&, WindowActivatedEventArgs const& args) {
      windowFocused_ = args.WindowActivationState() != WindowActivationState::Deactivated;
      balance_.SetFocused(windowFocused_);
      sidecar_.SetForeground(windowFocused_, windowHwnd_);
      SetSidecarSight();
      // a person is at the window: no cover stays that an unheard unlock left
      if (windowFocused_) SetSidecarLocked(false);
      if (windowFocused_) RefreshProFeatures();
      if (windowFocused_) Top200Claim::Shared().CheckNow();
      // back from Windows' notification settings, say: the Hotspot proxy
      // sheet's controller hears Windows' answer again (nothing while closed)
      if (windowFocused_) sdk_.ReportHotspotProxyNotificationsAllowed();
    });
  }

  // Position near the tray anchor for the flyout-style left-click - but ONLY
  // while the user has not placed the window themselves.
  //
  // This app is not a volume-flyout: it has a title bar, caption buttons and a
  // resize border, so moving it is an expression of intent. Re-anchoring on
  // every tray click threw that away, and threw away the position half of
  // placement persistence with it: the shell would restore (300,200), log that
  // it had, and this block would move the window to the tray corner in the same
  // call. The anchor is the DEFAULT placement, not an override.
  if (anchor && !ownPlacement_) {
    if (auto native = window_.try_as<::IWindowNative>()) {
      HWND hwnd = nullptr;
      native->get_WindowHandle(&hwnd);
      auto windowId = winrt::Microsoft::UI::GetWindowIdFromWindow(hwnd);
      auto appWindow = winrt::Microsoft::UI::Windowing::AppWindow::GetFromWindowId(windowId);
      auto size = appWindow.Size();
      // place the window's bottom-right near the tray icon (bottom-right corner)
      int x = anchor->x - size.Width;
      int y = anchor->y - size.Height;

      // ...then clamp into the WORK AREA of the monitor the anchor is on, or
      // the window lands where nobody can see it. Unclamped, this put the
      // window at (-1136,-875) on a two-monitor desktop -- entirely off both
      // screens, with the tray still saying the app was open. Every anchor
      // near a top or left edge does it: the taskbar is not always bottom
      // right (it can be moved, and the icon may live in the overflow flyout),
      // a secondary monitor can sit at negative coordinates, and the window
      // can be taller than the screen it is anchored on. MONITOR_DEFAULTTONEAREST
      // keeps a bogus anchor on a real monitor rather than failing.
      POINT anchorPt{anchor->x, anchor->y};
      HMONITOR mon = ::MonitorFromPoint(anchorPt, MONITOR_DEFAULTTONEAREST);
      MONITORINFO mi{};
      mi.cbSize = sizeof(mi);
      if (mon && ::GetMonitorInfoW(mon, &mi)) {
        // RECT is LONG and AppWindow's size is int32_t; std::min/max deduce a
        // single T and will not mix the two. Narrow the work area to int once,
        // here, instead of casting at each call.
        const int workLeft = static_cast<int>(mi.rcWork.left);
        const int workTop = static_cast<int>(mi.rcWork.top);
        const int workRight = static_cast<int>(mi.rcWork.right);
        const int workBottom = static_cast<int>(mi.rcWork.bottom);
        // max() after min() so a window larger than the work area still has
        // its TOP-LEFT on screen (the title bar and close button) rather than
        // its bottom-right
        x = (std::max)(workLeft, (std::min)(x, workRight - size.Width));
        y = (std::max)(workTop, (std::min)(y, workBottom - size.Height));
      }

      winrt::Windows::Graphics::PointInt32 pos{x, y};
      LogInfo("app: window anchor ({},{}) size {}x{} -> position ({},{})",
              anchor->x, anchor->y, size.Width, size.Height, pos.X, pos.Y);
      // ours, not the user's: Changed is raised from inside Move()
      applyingPlacement_ = true;
      appWindow.Move(pos);
      applyingPlacement_ = false;
      NoteAppliedPlacement();
    }
  }
  // A tray-show reaching a MINIMIZED window must restore it first: Activate()
  // does not un-minimize (a long-standing WinUI quirk), and with the gate keyed
  // on visibility the click would otherwise read as dead — shown, still iconic,
  // presentation off. Before the rect log below, so that line reports the real
  // placement instead of the iconic placeholder rect (-32000,-32000).
  if (windowHwnd_ && ::IsIconic(windowHwnd_)) ::ShowWindow(windowHwnd_, SW_RESTORE);
  // What the window actually did, as opposed to what any one step intended.
  // The shell's "restored placement" line was true when it was written and
  // false a moment later, which is the failure mode this project keeps paying
  // for: a mechanism whose signal describes an intermediate state.
  if (windowHwnd_) {
    RECT rc{};
    if (::GetWindowRect(windowHwnd_, &rc)) {
      LogInfo("app: window shown at ({},{}) {}x{} - {}", rc.left, rc.top,
              rc.right - rc.left, rc.bottom - rc.top,
              ownPlacement_ ? "the placement the user chose"
                            : (anchor ? "tray anchor" : "default placement"));
    }
  }
  windowShown_ = true;
  SyncWindowMinimized();
  window_.Activate();
  // Activate() is ShowWindow + SetActiveWindow: it never asks for the foreground,
  // so it leaves the window BEHIND the browser a sign-in just came back from,
  // painting a result no one can see (measured). RaiseToFront asks -
  // SetForegroundWindow, which the SDK's redirect has made permissible for a
  // browser click or any launch that held a right - and falls back to lifting
  // the window without focus when Windows refuses. A tray click owns the
  // foreground already and returns on its first line.
  shell::RaiseToFront(windowHwnd_);
  ReconcileWindowPresentation();
}

void AppController::NoteAppliedPlacement() {
  if (!windowHwnd_) return;
  ::GetWindowRect(windowHwnd_, &lastAppliedRect_);
}

// The window moved or resized. AppWindow.Changed cannot say WHO did it, and our
// own moves raise it too, so the test is by result: if the rect is the one we
// last applied, it was us.
//
// This is the half of placement persistence that was missing. ownPlacement_ was
// only ever set by a restore or a save, so on a FIRST run - no saved placement
// yet - a user could drag the window somewhere, click the tray icon again, and
// be yanked straight back to the anchor. That is the exact state every new user
// is in, and it is the defect this whole mechanism exists to prevent.
void AppController::OnWindowPlacementChanged() {
  if (applyingPlacement_) return;  // a move we made
  if (!windowHwnd_) return;
  RECT rc{};
  if (!::GetWindowRect(windowHwnd_, &rc)) return;
  if (rc.left == lastAppliedRect_.left && rc.top == lastAppliedRect_.top &&
      rc.right == lastAppliedRect_.right && rc.bottom == lastAppliedRect_.bottom) {
    return;  // our own move
  }
  if (::IsIconic(windowHwnd_)) return;  // minimize is not a placement

  if (!ownPlacement_) {
    LogInfo("app: the window was moved or resized - its placement is the user's now");
  }
  ownPlacement_ = true;
  // ...and persist it shortly, so a process that is killed rather than closed
  // does not silently lose a placement it had already started honouring.
  if (placementSaveTimer_) {
    placementSaveTimer_.Stop();
    placementSaveTimer_.Start();
  }
}

// A preview run saves none: its window may have the size its name asked for.
void AppController::SavePlacement() {
  if (previewUi_) return;
  if (shell::SaveWindowPlacement(windowHwnd_)) ownPlacement_ = true;
}

void AppController::HideWindow() {
  // Hiding to the tray is one of the two ways this window goes away; record
  // where the user left it before it does. A successful save means there is now
  // a placement worth honouring, so the anchor stops moving the window on the
  // next tray click - within this session as well as across restarts.
  SavePlacement();
  windowShown_ = false;
  // A sheet may not outlive the surface that feeds it: the window only hides, and
  // a dialog left open would come back on a draft read before the hide, so every
  // open sheet closes here. A minimize reaches only VisibilityChanged, never this,
  // and keeps its sheet, as it keeps the window.
  if (window_) {
    if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) {
      self->CloseSheetsForHide();
    }
  }
  ReconcileWindowPresentation();
  if (window_) window_.try_as<Window>().AppWindow().Hide();
}

// The minimize half of the gate. IsIconic is read fresh rather than carried
// from the VisibilityChanged payload: AppWindow.Hide() also raises
// Visible=false, and letting that set "minimized" would latch the flag across
// a hide → tray-show cycle whose window comes back restored.
void AppController::SyncWindowMinimized() {
  windowMinimized_ = windowHwnd_ != nullptr && ::IsIconic(windowHwnd_) != FALSE;
}

void AppController::SetSidecarSight() {
  if (!window_) return;
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) {
    self->SetSidecarSight({.shown = windowShown_, .minimized = windowMinimized_, .behind = !windowFocused_});
  }
}

void AppController::SetSidecarLocked(bool locked) {
  if (programNotices_) programNotices_->SetLocked(locked);
  if (providerNotices_) providerNotices_->SetLocked(locked);
  if (!window_) return;
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) self->SetSidecarLocked(locked);
}

void AppController::ReconcileWindowPresentation() {
  // The sidecar's pages stop only for the tray, not in a minimized window: a stop
  // clears a key that its page shows only once, and the person may have minimized the
  // window to paste it.
  SetSidecarSight();
  const bool active =
      WindowPresentationShouldRun(windowShown_, windowMinimized_);
  if (windowVisible_ == active) return;
  windowVisible_ = active;

  // One line per transition, with the gate's inputs: a "stopped" here while
  // the window is plainly on screen is the focus-loss regression coming back.
  LogInfo("app: presentation {} (shown={}, minimized={})",
          active ? "started" : "stopped", windowShown_, windowMinimized_);

  sdk_.SetPresentationActive(active);
  balance_.SetVisible(active);
  // an invoice on screen polls only while the window presents (no background
  // check, ZCASH.md §0.3)
  cryptoInvoice_.SetPresenting(active);
  sidecar_.compute().SetShown(active);
  if (!window_) return;
  if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) {
    self->SetPresentationActive(active);
    if (!active) return;

    // Re-apply the current state after the hidden/inactive interval. The stats
    // snapshot goes through OnStats (#27), not straight to the window, so the
    // tray's health reading refreshes at the same instant the window's does,
    // and it is read on SdkHost's publish worker: its DeviceRemote getters wait
    // on the device's state lock, which a connect write holds through its rpc
    // for up to the rpc timeout, and a show must not freeze this thread for
    // that long. It arrives through the stats handler, in read order.
    // The standing ERROR is replayed only while no presented window has seen it
    // (authErrorUndelivered_): a failure that landed while the window was hidden
    // is delivered once on the next show, never again after that.
    self->OnAuthStateChanged(authState_,
                             authErrorUndelivered_ ? authError_ : std::string());
    authErrorUndelivered_ = false;
    // the sidecar's shell, where its gate is open: this window may be a new one
    self->OnSidecarChanged();
    if (lastTunnelStatus_) self->OnTunnelStateChanged(*lastTunnelStatus_);
    // the slow-internet pill: the level now, and fresh numbers behind it
    self->OnTransportDelayChanged(transportDelay_);
    sdk_.RefreshTransportDelay();
    // the client limit notice, as it stands: a hold that began while the
    // window was hidden shows now
    self->SetClientLimitNotice(clientLimitNotice_);
    // and the Pro features notice, which the sdk may have posted meanwhile
    self->SetProFeaturesNotice(proFeaturesNotice_);
    self->SetHostedProxies(hostedProxies_);
    // and the account sign-in notice, for a refusal that came while hidden
    self->SetAccountSignInNotice(accountSignInNotice_);
    // and the low-data warning, until it is closed
    self->SetLowDataWarning(lowDataWarningMessage_);
    sdk_.RepublishStats();
    self->OnBalanceChanged(balance_.Current(), balance_.CurrentPoll());
    // a tap the tray holds, made while the window was hidden
    if (trayTap_) self->OnTapRecorded(trayTap_->gesture, trayTap_->kind);
    // a start that began waiting on its balance while the window was hidden
    // a sign-out that began while the window was hidden
    self->SetSigningOut(sdk_.SigningOut());
    self->OnStartWaitChanged(sdk_.StartConnectWaiting() ? StartWaitChange::Waiting
                                                        : StartWaitChange::Ended);
    if (authState_ == AuthState::LoggedIn) balance_.Refresh();
  }
  // the first signed-in window of this run, once the tunnel's state is known
  ObserveWelcomeBack();
  // ...and each return after it
  ObserveProductUpdatesPrompt();
}

// ---- urnetwork:// protocol activation --------------------------------------

void AppController::ServeLaunch(const instance::LaunchRequest& request) {
  const instance::LaunchAction action = instance::ActionFor(request);
  LogInfo("app: launch{}: {}", request.autostart ? " (autostart)" : "",
          instance::ToString(action));
  switch (action) {
    case instance::LaunchAction::HandleDeepLink:
      HandleDeepLink(request.deepLink);
      return;
    case instance::LaunchAction::ShowWindow:
      ShowWindow(nullptr);
      return;
    case instance::LaunchAction::TrayOnly:
      // An autostart at sign-in: a connection reminder that came due while the
      // app was not running is looked for, once per process
      // (ReengageReminders.h). One that finds the app running already had its
      // timer, and the sdk hands a reminder out once.
      if (request.autostart) reminders_.CheckAfterAutostart();
      return;
  }
}

void AppController::HandleDeepLink(const std::string& url) {
  // never log the uri itself: a wallet callback carries the address + signature
  LogInfo("app: deep link received");
  // the callback comes back through the browser, so the app is in the background
  // (and may be hidden to the tray) — bring the window forward for the result
  ShowWindow(nullptr);
  // a Team's own provider, before every other reader of a link: the sdk says which
  // are its returns, and whether one is this attempt's
  if (urnet::isTeamSignInReturnUrl(url)) {
    teamSignIn_.Return(url, !sdk_.IsLoggedIn());
    return;
  }
  // the campaign emails' buttons land on the window's destinations
  if (url.rfind("urnetwork://onboarding/", 0) == 0) {
    if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) {
      self->HandleOnboardingLink(url);
    }
    return;
  }
  // a join notification's link, from any program: the Hotspot proxy sheet
  if (OpenHotspotProxyLink(url)) return;
  // the ur.io Top 200 page's "Open in the app": the sign sheet, pre-filled only
  if (top200sign::ParseSignLink(url).sign) {
    if (auto self = window_.try_as<winrt::URnetwork::implementation::MainWindow>()) {
      self->HandleTop200SignLink(url);
    }
    return;
  }
  try {
    sdk_.HandleDeepLink(url);
  } catch (const std::exception&) {
    // The wallet bridge's crypto throws on a malformed link, and any program can
    // fire one at the app. The link is dropped and its text is not logged.
    LogWarn("app: a deep link could not be handled");
  }
}

std::string DeepLinkFromActivation(
    winrt::Microsoft::Windows::AppLifecycle::AppActivationArguments const& args) {
  namespace lifecycle = winrt::Microsoft::Windows::AppLifecycle;
  namespace activation = winrt::Windows::ApplicationModel::Activation;
  if (!args) return {};

  // Typed: the scheme was registered through ActivationRegistrationManager.
  if (args.Kind() == lifecycle::ExtendedActivationKind::Protocol) {
    if (auto protocolArgs = args.Data().try_as<activation::IProtocolActivatedEventArgs>()) {
      return Narrow(protocolArgs.Uri().RawUri());
    }
    return {};
  }
  // Plain: the MSI registers `"URnetwork.exe" "%1"`, so the uri arrives as a
  // launch argument. For a redirected activation this command line — the one the
  // other instance was launched with — is all we get, so scan it for the scheme.
  if (args.Kind() == lifecycle::ExtendedActivationKind::Launch) {
    if (auto launchArgs = args.Data().try_as<activation::ILaunchActivatedEventArgs>()) {
      return Narrow(DeepLinkFromCommandLine(launchArgs.Arguments()));
    }
  }
  return {};
}

std::string LaunchDeepLink() { return Narrow(DeepLinkFromCommandLine(::GetCommandLineW())); }

instance::LaunchRequest LaunchRequestFromActivation(
    winrt::Microsoft::Windows::AppLifecycle::AppActivationArguments const& args) {
  namespace lifecycle = winrt::Microsoft::Windows::AppLifecycle;
  namespace activation = winrt::Windows::ApplicationModel::Activation;
  instance::LaunchRequest request{.deepLink = DeepLinkFromActivation(args)};
  if (args && args.Kind() == lifecycle::ExtendedActivationKind::Launch) {
    if (auto launchArgs = args.Data().try_as<activation::ILaunchActivatedEventArgs>()) {
      request.autostart =
          instance::HasArgument(launchArgs.Arguments(), instance::kAutostartArgument);
    }
  }
  return request;
}

instance::LaunchRequest OwnLaunchRequest() {
  namespace lifecycle = winrt::Microsoft::Windows::AppLifecycle;
  const auto activation = lifecycle::AppInstance::GetCurrent().GetActivatedEventArgs();
  instance::LaunchRequest request{.deepLink = DeepLinkFromActivation(activation),
                                  .autostart = LaunchedByAutostart()};
  if (request.deepLink.empty()) request.deepLink = LaunchDeepLink();  // our own command line
  return request;
}

}  // namespace urnw
