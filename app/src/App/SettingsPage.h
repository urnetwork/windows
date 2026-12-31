// The Settings destination and the Support destination (the feedback form),
// which iOS carries inside the same settings surface.
//
// Settings is macOS SettingsForm parity: account (client id, referral code,
// referral network, auth codes, sign-in methods), device (name, spec),
// connections (kill switch, blocked locations, VLESS, hotspot proxy),
// post-quantum identity, preferences (product updates, with an email field
// for a network with no email login, and earnings emails), subscription, logs,
// community links, version, licenses (LicensesPage),
// and — below sign out — delete account.
//
// The sections above the split rules are BUILT IN CODE, into the three empty
// host panels the markup provides (SettingsSections, SettingsDangerSection).
// SettingsSheets.h explains why, and carries the row kit they are built from.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "HotspotProxySheet.h"
#include "ProFeaturesNotice.h"
#include "ServiceSetup.h"
#include "SettingsSheets.h"
#include "Sidecar/Areas/Settings/SettingsRows.h"
#include "StatsSheets.h"
#include "StillWorkingLine.h"  // "Still working" under Send while a feedback send runs long
#include "SubscriptionState.h"
#include "Theme.h"
#include "UpdateChecker.h"
#include "UrComponents.h"
#include "VlessSheet.h"

namespace winrt::URnetwork::implementation {
struct MainWindow;
}

namespace urnw {

class SettingsPage {
 public:
  explicit SettingsPage(winrt::URnetwork::implementation::MainWindow& window);

  // Builds the code-built sections on first call, then (re)labels everything.
  void ApplyStrings();
  // Advanced Mode changed (D5): reflect it in the toggle. Called from
  // MainWindow::ApplyAdvancedMode, which is the one apply path — the toggle
  // itself only writes, it never applies.
  void ApplyAdvancedMode(bool on);

  // Pane B's fold state, pushed by MainWindow::ApplyBreakpoint (its
  // settingsTwo gate, inverted - the window computes the one gate, this page
  // renders it, the same push shape as ApplyAdvancedMode above). While pane B
  // is folded its Advanced-mode toggle and version/update rows would fold with
  // it, so their second copies at the end of pane A show instead
  // (BuildAdvancedFoldSection / BuildVersionFoldSection): the fold rule bars a
  // foldable pane from owning content with no second door.
  void ApplyPaneBFolded(bool folded);
  // The service manager's snapshot changed (beta spec §3): show the uninstall
  // row only while a service is actually registered. Hidden — not disabled —
  // for NotInstalled / ConsoleMode / Unknown, because an affordance for
  // removing something that is not there is noise, and in ConsoleMode the verb
  // would only fight the developer's console run. Pushed by
  // MainWindow::ApplyServiceSetup, the one writer of that snapshot.
  void ApplyServiceSetup(urnw::ServiceSetup::Snapshot const& snap);
  // MainWindow::ApplyBreakpoint: whether the About pane is on screen. The
  // Licenses row lives there, and moves to the foot of General while About is
  // folded (see BuildLicensesRows).
  void ApplyAboutPaneVisible(bool visible);
  // General > Rate URnetwork, which opens the feedback page. It shows while the
  // sidecar's shell has Support's place for the conversation (Q-UI-16).
  void ShowSurveyRow(bool shown);
  // Under "Launch URnetwork on system startup", while the sidecar's shell is open and
  // this app runs the sidecar: mail and Bot go on in the tray and end with Quit (owner
  // decision, 2026-12-24; there is no second switch for it).
  void ShowStartupSidecarLine(bool shown);
  // Brings the row that says whether this build is current into view.
  void ShowUpdateRow();
  // The sidecar's rows, in their titled groups after Connections. Which there are is
  // its shell's to say (SidecarShell::SettingsGroups): none without it.
  void ShowSidecarRows(std::vector<urnw::sidecar::SettingsGroup> groups);
  // A sign-out's tail runs off the UI thread (SdkHost::Logout): Sign out stays
  // disabled until it ends, so the click that started it is the only one.
  void SetSigningOut(bool signingOut);
  // The account that its open question is about is gone.
  void CloseDeleteSheet();

  // The auto-connect offer's Turn on (MainWindow::ShowAutoConnectOffer): both of
  // General's switches it stands for, launch on system startup and connect when
  // the app starts. Says so when Windows refused the first.
  void TurnOnAutoConnect();
  // Manage Subscription shows only for a Stripe subscription
  // (ShowsManageSubscription): the store family from the balance snapshot.
  void ApplySubscriptionStore(std::string const& storeFamily);
  // The sdk's subscription state from the balance snapshot (SubscriptionState.h):
  // the free trial's line, and the payment failed notice and the other-plan
  // notice above Manage Subscription, each exactly while the state has one,
  // whatever the plan and its store.
  void ApplySubscriptionState(substate::SubscriptionStateView const& state);
  // What the server reports of hosted proxies (ProFeaturesNotice.h): the note
  // under the row that leads to them, and whether its click opens the page or
  // the app's Get Pro.
  void ApplyHostedProxies(profeatures::HostedProxies const& hostedProxies);
  // The Hotspot proxy sheet's controller's snapshot as SdkHost pushed it, on the
  // UI thread (the page's constructor binds the push), drawn by the sheet that
  // shows. nullopt is no session. Nothing is kept: the controller is open only
  // while the sheet shows, and the sheet's first snapshot is its own open's.
  void ApplyProxyDevices(std::optional<SdkHost::ProxyDevicesSnapshot> const& snapshot);
  // The Hotspot proxy sheet on a hotspot proxy devices link's device: the join
  // notification's click or a protocol activation, once the window shows
  // Settings (MainWindow::OpenHotspotProxySheet). The link goes to the sheet's
  // controller (SdkHost::OpenHotspotProxyLink), which brings its device first;
  // a sheet already showing takes it as it is. Nothing while another sheet
  // shows: one ContentDialog at a time, and the link waits for no later open.
  void OpenHotspotProxySheet(std::string const& link);
  // Per-app split tunneling's availability on this PC changed, or the row was
  // just built (SdkHost::CurrentAppSplit, read here on the UI thread): the line
  // under the App split rules row and the sheet, if it shows, follow it.
  void ApplyAppSplit();

  // The update checker's snapshot changed (beta spec §5): the "Update" value
  // row in the Device pane's version section reads the running build plus the
  // last check's outcome from it. Pushed by MainWindow's fan-out (already on
  // the UI thread) whenever the checker publishes, and replayed at the end of
  // BuildVersionSection — the bind-then-replay contract UpdateChecker.h spells
  // out, because these sections build on the first ApplyStrings, which can be
  // minutes after the launch check already ran.
  void ApplyUpdateCheck(urnw::UpdateChecker::Snapshot const& snap);

  // The settings destination's API loads: network user (sign-in methods,
  // network name), device info, referral code + network, account preferences.
  // Skipped by --preview-ui exactly as the other destinations' loads are.
  void LoadSettings();

  void OnManageAppSplitTunnel(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnSignOut(winrt::Windows::Foundation::IInspectable const&,
                 winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnSendFeedback(winrt::Windows::Foundation::IInspectable const&,
                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // urnetwork://onboarding/feedback?token=&r=&why=: records the click for the
  // campaign (GET /onboarding/feedback/{token}), pre-fills the form with the
  // rating, and keeps the reason the email button carried for the send.
  void PrefillFromCampaign(std::string const& token, int rating, std::string const& reason);

  // --preview-ui only (Startup.h): raise the feedback acknowledgement, the
  // severity that SHOULD time out, so both snackbar behaviours are visible.
  void ShowPreviewSnackbar();

  // The page's own snackbar, reached by the UI-thread continuations of its SDK
  // callbacks (which resolve the window's weak reference and come back here).
  urnw::kit::Snackbar& settingsSnackbar() { return snackbar_; }

  // Re-read the network user; called by the add-auth sheet after it links a
  // method, by the remove path after it unlinks one, and by the email change
  // sheet once the email changed.
  void LoadNetworkUser();

  // Re-read the referral network when MainWindow opens the dedicated
  // referrals destination. The destination and Settings share this state: the
  // sdk controller's snapshot, which the balance store holds.
  void LoadReferral();
  // The balance store published: the referral network row and the open update
  // sheet draw the snapshot's referral network.
  void OnReferral();

  // The product-updates prompt's Open Settings (MainWindow): during this visit
  // to Settings a tick turned on records the prompt as where it was turned on
  // (ProductUpdatesSurfacePrompt), and once the preferences are read the row is
  // brought into view with the email field focused when it takes an address.
  // Leaving Settings or signing out ends the visit.
  void BeginProductUpdatesPromptVisit();
  void EndProductUpdatesPromptVisit();
  // Read the product-updates row again, and the earnings email row beside it,
  // when the window comes back with Settings showing: the confirmation link
  // and the earnings email's unsubscribe link are clicked outside the app.
  void RefreshProductUpdates();

  // Drop everything describing the account that just signed out, and put every
  // field back to NoSession. The network name is the dangerous one: it is what
  // the delete-account gate compares against, and Api::networkDelete acts on
  // the CURRENT JWT, so a name left over from the previous session turns the
  // confirmation ritual into a way to destroy a different network.
  void ResetForSignOut();

  // The blocked-locations sheet. Public because the Network destination's
  // detail pane is a second door to it: blocked countries are what the location
  // list is filtered by, so the list is where a user looks for them. Still
  // reachable from Settings' VPN group; one sheet, two entry points.
  winrt::fire_and_forget ShowBlockedLocationsSheet();
  winrt::fire_and_forget ShowExcludedExitLocationsSheet();

 private:
  winrt::fire_and_forget ShowAppRulesSheet();

  // ---- section construction (once, on the first ApplyStrings) ----
  void BuildSections();
  // R4: what used to be BuildAccountSection, split in two and built onto
  // ACCOUNT's panes (spec override #2). The builders stay here because this
  // class owns their sheets, loads and echo guards; only the host changed.
  void BuildSecuritySection(winrt::Microsoft::UI::Xaml::Controls::Panel const& host);
  void BuildReferralSection(winrt::Microsoft::UI::Xaml::Controls::Panel const& host);
  void BuildDeviceSection(winrt::Microsoft::UI::Xaml::Controls::Panel const& host);
  // R4: the reconciled preference sections. General is the one preference that
  // ships; Advanced carries export logs and the Advanced Mode host.
  void BuildGeneralSection(winrt::Microsoft::UI::Xaml::Controls::Panel const& host);
  void BuildAdvancedSection(winrt::Microsoft::UI::Xaml::Controls::Panel const& host);
  void BuildConnectionsSection(winrt::Microsoft::UI::Xaml::Controls::Panel const& host);
  void BuildIdentitySection(winrt::Microsoft::UI::Xaml::Controls::Panel const& host);
  void BuildStayInTouchSection(winrt::Microsoft::UI::Xaml::Controls::Panel const& host);
  // Support's pane B: the mailto sentence and the protocol row. Built twice -
  // into the pane and into the narrow-width inline host, which is the one the
  // group header is for (the pane has its own 40px header strip).
  void BuildSupportContactSection(winrt::Microsoft::UI::Xaml::Controls::Panel const& host,
                                  bool withGroupHeader);
  void BuildSubscriptionSection(winrt::Microsoft::UI::Xaml::Controls::Panel const& host);
  void BuildVersionSection(winrt::Microsoft::UI::Xaml::Controls::Panel const& host);
  // The App version row of both version sections: a row that opens the bundled
  // release note (ReleaseNotesSheet), or the plain value row when the note did
  // not read.
  // The version row with Copy beside its value, for both version sections; the
  // caller keeps the value it returns and fills it (BuildSections).
  winrt::Microsoft::UI::Xaml::Controls::TextBlock CopyVersionRow(
      winrt::Microsoft::UI::Xaml::Controls::Panel const& card);
  void BuildAppVersionRow(winrt::Microsoft::UI::Xaml::Controls::Panel const& card);
  void BuildLicensesRows(winrt::Microsoft::UI::Xaml::Controls::Panel const& about,
                         winrt::Microsoft::UI::Xaml::Controls::Panel const& general);
  void BuildDangerSection();
  // The fold-gated SECOND copies (the fold rule; ApplyPaneBFolded above):
  // pane B's Advanced-mode toggle and version/update rows, built again at the
  // end of pane A and shown exactly while pane B is folded - the
  // BuildSupportContactSection build-twice pattern, one page over.
  void BuildAdvancedFoldSection(winrt::Microsoft::UI::Xaml::Controls::Panel const& host);
  void BuildVersionFoldSection(winrt::Microsoft::UI::Xaml::Controls::Panel const& host);

  // ---- loads ----
  void LoadDeviceInfo();
  void LoadPreferences();
  // `state` is the terminal state of the network-user load; only Loaded
  // renders rows, and every other state renders the line that names it.
  void RenderAuthMethods(rows::FieldState state);
  void ApplyLocalDeviceState();  // client id + kill switch, straight off the SDK
  // "Launch URnetwork on system startup", read from Windows (LaunchAtStartup.h)
  void ApplyLaunchAtStartup();
  void OnLaunchAtStartupToggled();
  // "Connect automatically when the app starts" (ConnectOnLaunch.h), as the app
  // keeps it
  void ApplyConnectOnLaunch();
  // "Connection reminders", read from the sdk's switch for the network space
  // in use (ReengageInApp.h), and written back with the reminders rescheduled
  void ApplyConnectionReminders();
  void OnConnectionRemindersToggled();

  // ---- Appearance (Theme.h) ----
  // Dark, Light or Auto in the app's segmented control, the note under it.
  void BuildAppearanceRow(winrt::Microsoft::UI::Xaml::Controls::Panel const& host);
  // the control shows the theme's choice, with no write
  void ApplyAppearanceChoice();
  // a tap hands the choice to the theme, which stores and applies it
  void OnAppearanceChanged();
  winrt::Microsoft::UI::Xaml::Controls::SelectorBar appearanceBar_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::SelectorBarItem appearanceDark_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::SelectorBarItem appearanceLight_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::SelectorBarItem appearanceAuto_{nullptr};
  bool applyingAppearance_ = false;
  urnw::theme::Subscription appearanceSubscription_;

  // ---- the product-updates row (ProductUpdatesPresentation.h) ----
  // For a network with no email login: the email field under the toggle, the
  // consent line, the confirmation's status, Send the link again and the
  // refusal line, all collapsed until a view shows the email (ShowsEmail).
  void BuildProductUpdatesEmail(winrt::Microsoft::UI::Xaml::Controls::Panel const& host);
  // The row for the sdk's view of the preferences (urnet::newProductUpdatesView).
  void ApplyProductUpdatesView(urnet::ProductUpdatesView view);
  // What can be used now: the toggle, the field, Send the link again.
  void ApplyProductUpdatesControls();
  // The toggle moved on a row that shows the email: on checks the typed
  // address first (urnet::productUpdatesEmailProblem).
  void OnProductUpdatesEmailToggled(bool on);
  void OnProductUpdatesEmailEdited();
  void OnProductUpdatesResend();
  // A change of the tick with its address, the consent attached
  // (urnet::newProductUpdatesSetArgs), and the row rebuilt from its answer
  // (productupdates::AnswerFor).
  void SendProductUpdatesEmail(bool checked, std::string const& email);
  // The refusal line under the field, announced; hidden while empty.
  void ShowProductUpdatesError(winrt::hstring const& text);
  // A change whose outcome was unknown, settled by the read after it
  // (productupdates::UnconfirmedAfterReread): `rereadChecked` is the tick the
  // read found, none when it failed. A read that shows the change drops the
  // email row's line; otherwise the plain tick, whose row has no line, says
  // on the snackbar that it couldn't confirm the change.
  void SettleUnconfirmedProductUpdates(std::optional<bool> rereadChecked);
  // The prompt's visit, once the preferences are read: the row into view, and
  // the field focused when it takes an address.
  void RevealProductUpdates();

  // ---- the earnings email row (SdkHost::EarningsEmail) ----
  // The row as the sdk's controller holds it now, read again at every call:
  // drawn while Shown, the switch at Checked and held while Updating, and the
  // failed line under it. On the UI thread: at the build, a load, a sign-out,
  // a tap, and each push SdkHost tells.
  void ApplyEarningsEmail();
  // the user moved the switch: the controller asks the server, and the switch
  // shows its answer
  void OnEarningsEmailToggled();

  // ---- actions ----
  void OnKillSwitchToggled();
  winrt::fire_and_forget ShowKillSwitchException();
  void OnProductUpdatesToggled();
  // modal confirm, then RemoveAuth (apple SettingsView's confirmationDialog)
  winrt::fire_and_forget ConfirmRemoveAuth(std::string authType);
  void RemoveAuth(std::string const& authType);
  // modal confirm, then MainWindow::BeginServiceUninstall (elevated
  // `urnetworkd uninstall`). Same dialog shape as ConfirmRemoveAuth: defaults
  // to Cancel, commits only on the explicit destructive button.
  winrt::fire_and_forget ConfirmUninstallService();
  // Manage subscription: ask the server for the Stripe billing portal and open
  // it (LaunchCustomerPortal); the server's refusal reads in this app's words
  // (PaymentRefusal.h).
  winrt::fire_and_forget OpenCustomerPortal();
  // Open the portal url in the browser, observing the launch: a failure shows
  // site_billing_portal_error instead of looking like a portal that opened.
  winrt::fire_and_forget LaunchCustomerPortal(std::string url);
  // The payment failed notice's "Update payment method": ask for a one-time
  // auth code and open ur.io's Manage Subscription signed in with it
  // (pastdue::UpdatePaymentUrl). Without a code, after any failure or a blank
  // answer, the bare url opens and ur.io asks the user to sign in.
  winrt::fire_and_forget OpenUpdatePayment();
  // Open that url in the browser, observing the launch the way
  // LaunchCustomerPortal does.
  winrt::fire_and_forget LaunchUpdatePayment(std::string url);
  // The notice's "Retry payment": the failing invoice's Stripe-hosted page
  // (the sdk's RetryUrl) in the browser, observing the launch: a failure shows
  // something_went_wrong. The url pays an invoice, so it is never logged.
  winrt::fire_and_forget OpenRetryPayment(std::string url);
  // Lay the notice's actions out for `notice` (substate::PaymentFailedActionsFor):
  // the primary as its action button, the others beside it.
  void ApplyPaymentFailedActions(substate::PaymentFailedView const& notice);
  // The other-plan notice, as the state has it: it can be closed once we
  // turned the other plan's renewal off, and offers Cancel the other plan while
  // it still renews.
  void ApplyOtherPlan(std::optional<substate::OtherPlanView> const& notice);
  // "Cancel the other plan": the page where it is canceled, in the browser,
  // observing the launch. ur.io's Manage Subscription opens signed in, as
  // Update payment method opens it (OpenUpdatePayment).
  winrt::fire_and_forget OpenOtherPlan();
  // Open the ur.io cloud proxies page (CloudProxyLink.h) in the browser, the
  // same observed launch: a failure shows something_went_wrong.
  winrt::fire_and_forget OpenCloudProxies();
  // The hosted proxies row and the entry it shows (ApplyHostedProxies).
  kit::PaneTwoLineRowButton cloudProxiesRow_;
  std::string hostedProxiesEntry_;
  // Open the protocol page (the Support pane's last row) in the browser, the
  // same observed launch: a failure shows something_went_wrong.
  winrt::fire_and_forget OpenProtocolPage();
  winrt::fire_and_forget SaveLogsToFile();
  // Attaches the service's logs to an already-accepted feedback report, using
  // the server's own feedback id (SdkHost::UploadFeedbackLogs: the service
  // first, connected or not, then the DeviceRemote, on its own thread). Only
  // OnSendFeedback calls it, and only when the user ticked the box.
  void UploadLogs(std::string const& feedbackId);
  void SetFeedbackSending(bool sending);
  void ApplyFeedbackSendButton();
  // The referral network row from the sdk's snapshot: the linked network's
  // name, "None", the failure (a lookup that did not answer is never "None"),
  // or loading.
  void ApplyReferralNetwork();

  // ---- sheets (one at a time, through the window's sheetOpen_ guard) ----
  winrt::fire_and_forget ShowDeviceNameSheet();
  winrt::fire_and_forget ShowAuthCodeSheet();
  winrt::fire_and_forget ShowAddAuthSheet();
  // the email sign-in row's Change email (EmailChangeSheet)
  winrt::fire_and_forget ShowEmailChangeSheet();
  winrt::fire_and_forget ShowReferralNetworkSheet();
  winrt::fire_and_forget ShowIdentitySheet();
  winrt::fire_and_forget ShowDeleteAccountSheet();
  // Connections > VLESS: the active space's VLESS server (VlessSheet.h). The
  // login screen's network sheet opens the same sheet before sign-in.
  winrt::fire_and_forget ShowVlessSheet();
  // Connections > Hotspot proxy: the proxy the service runs for the devices on
  // this computer's hotspot and the devices using it (HotspotProxySheet.h), with
  // its controller open while it shows (SdkHost::SetProxyDevicesShown).
  winrt::fire_and_forget ShowHotspotProxySheet();
  // About > App version: the release note the app bundles.
  winrt::fire_and_forget ShowReleaseNotesSheet();

  winrt::URnetwork::implementation::MainWindow& w_;
  // "Thanks for the feedback": a transient acknowledgement (iOS UrSnackBar)
  urnw::kit::Snackbar snackbar_;
  // The subscription rows' messages, on the window-level bar (AccountSnackbar,
  // which LoginPage also writes): the rows live on Account, where snackbar_'s
  // bar, on the Support destination, is never on screen.
  urnw::kit::Snackbar accountSnackbar_;
  std::shared_ptr<urnw::AppRulesSheet> appRulesSheet_;
  // the line under the App split rules row while per-app split tunneling is
  // unavailable on this PC, in its own host so a pane row's box collapses with
  // it; ApplyAppSplit is the only writer of both
  winrt::Microsoft::UI::Xaml::Controls::StackPanel appSplitNoteHost_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock appSplitNote_{nullptr};

  bool built_ = false;
  // a feedback send is out (FeedbackSendState.h)
  bool feedbackSending_ = false;
  // "Still working" under Send while the send runs past the setting's while
  // (owner decision 8): the markup's FeedbackStillWorkingText
  urnw::StillWorkingLine feedbackStillWorking_;
  // the why= of the email link that opened the form (PrefillFromCampaign),
  // sent with the next feedback as its email reason and cleared once one is
  // sent; the sdk sends only the emails' reason ids, never free text
  std::string feedbackEmailReason_;

  // ---- the code-built controls the loads write into ----
  winrt::Microsoft::UI::Xaml::Controls::TextBlock clientIdValue_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button clientIdCopy_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock referralNetworkValue_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel authMethodsPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock deviceNameValue_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock deviceSpecValue_{nullptr};
  // the danger section's Sign out row, and whether a sign-out is ending
  winrt::Microsoft::UI::Xaml::Controls::Button signOutRow_{nullptr};
  bool signingOut_ = false;
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch advancedMode_{nullptr};
  // IsOn assignment raises Toggled, so a push from the apply path would be
  // written straight back through SdkHost without this. Same guard, same reason,
  // as applyingKillSwitch_.
  bool applyingAdvancedMode_ = false;
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch killSwitch_{nullptr};
  // The uninstall-service row (beta spec §3), wrapped in its own host panel so
  // visibility can collapse the WHOLE row — ButtonRow returns only the button,
  // and hiding a button inside a still-visible labelled row would leave a
  // caption pointing at nothing.
  winrt::Microsoft::UI::Xaml::Controls::StackPanel serviceRowHost_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button uninstallServiceButton_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch productUpdates_{nullptr};
  // why the toggle above is disabled, when it is (S4)
  winrt::Microsoft::UI::Xaml::Controls::TextBlock productUpdatesState_{nullptr};
  // the toggle's row, its state line and the email block, which the prompt
  // brings into view as one
  winrt::Microsoft::UI::Xaml::Controls::StackPanel productUpdatesRows_{nullptr};
  // BuildProductUpdatesEmail's controls
  winrt::Microsoft::UI::Xaml::Controls::Border productUpdatesEmailBlock_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox productUpdatesEmail_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock productUpdatesStatus_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton productUpdatesResend_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock productUpdatesError_{nullptr};
  // the earnings email row below product updates: the switch and the failed
  // line, collapsed together while the row is not drawn
  winrt::Microsoft::UI::Xaml::Controls::StackPanel earningsEmailRows_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch earningsEmail_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock earningsEmailError_{nullptr};
  // the row's own writes of the switch raise Toggled too; they are not the
  // user's
  bool applyingEarningsEmail_ = false;
  // "Check for updates automatically" (beta spec §5). No applying_ guard like
  // its neighbours: nothing ever writes IsOn back — the pref has one writer
  // (this toggle) and one reader path (the checker), so there is no echo.
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch autoUpdateCheck_{nullptr};
  // "Notify me when my internet is slow" (SlowInternet.h). One writer (this
  // toggle) and one reader (the tray), so no echo guard either.
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch slowInternetNotify_{nullptr};
  // "Trial reminder" (SubscriptionState.h): whether the app posts the free
  // trial's reminder. One writer (this toggle) and one reader (AppController),
  // so no echo guard either.
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch trialReminder_{nullptr};
  // "Connection reminders" (ReengageInApp.h). Written by each read of the
  // sdk's switch, so it has an echo guard (applyingConnectionReminders_).
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch connectionReminders_{nullptr};
  // "Data and plan alerts" (DataPlanAlerts.h): whether the tray posts the low
  // data and Pro ending notifications. One writer (this toggle) and one reader
  // (AppController), so no echo guard either.
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch dataPlanAlerts_{nullptr};
  // The "Update" value row in the Device pane's version section (beta spec §5):
  // the running build plus the last check's outcome. ApplyUpdateCheck is the
  // one writer — the checker is the one source of that state.
  winrt::Microsoft::UI::Xaml::Controls::TextBlock updateStateValue_{nullptr};
  // "Launch URnetwork on system startup" (StartupRegistration.h)
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch launchAtStartup_{nullptr};
  // the line under it (ShowStartupSidecarLine)
  winrt::Microsoft::UI::Xaml::Controls::StackPanel startupSidecarLine_{nullptr};
  bool startupSidecarLineShown_ = false;
  // "Rate URnetwork" (ShowSurveyRow)
  winrt::Microsoft::UI::Xaml::Controls::Button surveyRow_{nullptr};
  bool surveyRowShown_ = false;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel sidecarRows_{nullptr};
  std::vector<urnw::sidecar::SettingsGroup> sidecarGroups_;
  // "Connect automatically when the app starts" (ConnectOnLaunch.h)
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch connectOnLaunch_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button manageSubscription_{nullptr};
  // the free trial's line, in a status row that hides while it is empty
  // (ApplySubscriptionState)
  winrt::Microsoft::UI::Xaml::Controls::TextBlock trialStatusText_{nullptr};
  // the payment failed notice above Manage Subscription and its actions: the
  // primary is its action button, the others sit in pastDueActions_
  // (ApplyPaymentFailedActions)
  winrt::Microsoft::UI::Xaml::Controls::InfoBar pastDueNotice_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel pastDueActions_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button pastDueRetry_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button pastDueUpdate_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button pastDueCrypto_{nullptr};
  // the page Retry payment opens, "" for none (the sdk's RetryUrl)
  std::string pastDueRetryUrl_;
  // the other-plan notice under it and its action (ApplyOtherPlan)
  winrt::Microsoft::UI::Xaml::Controls::InfoBar otherPlanNotice_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button otherPlanCancel_{nullptr};
  // the notice shown now, for its action
  std::optional<substate::OtherPlanView> otherPlan_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock versionValue_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button deleteAccountButton_{nullptr};
  // the Licenses row, twice: About's, and General's while About is folded
  winrt::Microsoft::UI::Xaml::Controls::StackPanel licensesAboutRow_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel licensesGeneralRow_{nullptr};
  bool aboutPaneVisible_ = true;
  // >>> ADVANCED MODE GOES HERE (D5). <<< The first host in Settings' Advanced
  // group; see BuildAdvancedSection for the row shape to append.
  winrt::Microsoft::UI::Xaml::Controls::StackPanel advancedModeHost_{nullptr};

  // ---- the fold-gated second copies (BuildSections appends them to pane A) --
  // Separate INSTANCES, not shared elements: a XAML element has one parent, so
  // the build-twice pattern is two rows and every writer writes both (the
  // toggle through ApplyAdvancedMode's one apply path, the version rows
  // through BuildSections and ApplyUpdateCheck).
  winrt::Microsoft::UI::Xaml::Controls::StackPanel paneBFoldHost_{nullptr};
  // The version rows' fold host gates on the ABOUT pane, not pane B - post-
  // merge the primary rows live in About, so ApplyAboutPaneVisible shows this
  // copy exactly while the pane is folded (the Licenses row's fold copy beside
  // it carries the About strip heading for both).
  winrt::Microsoft::UI::Xaml::Controls::StackPanel versionFoldHost_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch advancedModeFold_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock versionValueFold_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock updateStateValueFold_{nullptr};
  // The last fold state ApplyPaneBFolded pushed, read at build time so a gate
  // that landed before the sections existed is replayed (the bind-then-replay
  // contract every other pushed value here follows).
  bool paneBFolded_ = false;

  // ---- loaded state ----
  std::string clientId_;
  std::string networkName_;
  std::string deviceName_;
  std::vector<std::string> authTypes_;
  // a remove whose call failed, said once the list read again does not show
  // it gone (SignInMethodChange.h)
  std::optional<std::string> unconfirmedRemove_;
  // the account's email sign-in (urnet::networkUserEmailSignIn), "" for none:
  // the email row offers Change email only with one
  std::string emailSignIn_;
  // Guards the product-updates write the way apple's AccountPreferencesViewModel
  // does: the toggle's own Toggled event fires when the LOAD writes it, and
  // without this that echo would post the value straight back to the server.
  bool applyingPreference_ = false;
  bool preferencesLoaded_ = false;
  // The product-updates row as the server last answered it.
  urnet::ProductUpdatesView productUpdatesView_;
  // The address the last rebuild wrote into the field; text other than it was
  // typed by the user (productupdates::KeepsTypedEmail).
  winrt::hstring productUpdatesEmailShown_;
  // A change of the email row is out: one at a time, and a read meanwhile
  // waits for its answer, which carries the row.
  bool productUpdatesChanging_ = false;
  // Counts the row's reads and changes; an answer for an older one (before a
  // newer read, a change or a sign-out) is dropped.
  uint64_t productUpdatesGeneration_ = 0;
  // The tick a change asked for whose outcome was unknown, until the read
  // after it settles it (SettleUnconfirmedProductUpdates); none otherwise.
  std::optional<bool> productUpdatesUnconfirmed_;
  // Where a tick turned on now is turned on (ProductUpdatesSurface*): Settings,
  // or the prompt during the visit it opened.
  std::string productUpdatesSurface_ = urnet::ProductUpdatesSurfaceSettings;
  // The prompt's visit: bring the row into view once the preferences are read.
  bool revealProductUpdates_ = false;
  // same echo guard for the kill switch, whose value is written by the load
  bool applyingKillSwitch_ = false;
  // the kill switch writes made, so only the last one's answer is shown
  uint64_t killSwitchWrites_ = 0;
  // and for the launch-on-startup toggle, written whenever Windows is read
  bool applyingLaunchAtStartup_ = false;
  // and for the connect-on-launch toggle, written when the offer turns it on
  bool applyingConnectOnLaunch_ = false;
  // and for the connection reminders toggle, written whenever the sdk is read
  bool applyingConnectionReminders_ = false;

  std::shared_ptr<urnw::DeviceNameSheet> deviceNameSheet_;
  std::shared_ptr<urnw::AuthCodeSheet> authCodeSheet_;
  std::shared_ptr<urnw::AddAuthSheet> addAuthSheet_;
  std::shared_ptr<urnw::EmailChangeSheet> emailChangeSheet_;
  std::shared_ptr<urnw::ReferralNetworkSheet> referralSheet_;
  std::shared_ptr<urnw::BlockedLocationsSheet> blockedSheet_;
  std::shared_ptr<urnw::ExcludedExitLocationsSheet> excludedExitSheet_;
  std::shared_ptr<urnw::PostQuantumIdentitySheet> identitySheet_;
  std::shared_ptr<urnw::DeleteAccountSheet> deleteSheet_;
  std::shared_ptr<urnw::VlessSheet> vlessSheet_;
  std::shared_ptr<urnw::HotspotProxySheet> hotspotProxySheet_;
  std::shared_ptr<urnw::ReleaseNotesSheet> releaseNotesSheet_;
};

}  // namespace urnw
