// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "SettingsPage.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Pickers.h>

#include "ApiErrorKindSdk.h"  // a keyed call's failure, by the sdk's kind
#include "AppSplitPresentation.h"  // the App split rules row's line
#include "BalanceSheets.h"  // SetMarkdownLinkText, for the community link rows
#include "ClientEvents.h"
#include "CloudProxyLink.h"
#include "FeedbackSendState.h"
#include "Ids.h"
#include "LaunchAtStartup.h"
#include "Localization.h"
#include "Log.h"
#include "LogExport.h"
#include "MainWindow.xaml.h"
#include "ManageSubscription.h"
#include "PageContext.h"
#include "PaymentPastDueSdk.h"
#include "PaymentRefusal.h"
#include "ProductUpdatesPresentation.h"
#include "ReleaseNotes.h"  // the App version row's note (ReleaseNotesSheet)
#include "SignInMethodChange.h"  // a removed sign-in method that did not go through
#include "BittensorKeySheets.h"  // the sign-out warning while the key isn't backed up
#include "Strings.h"
#include "SubscriptionBalance.h"
#include "SubscriptionStateText.h"
#include "SupportContact.h"
#include "UpdateChecker.h"
#include "UrColors.h"
#include "Version.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace urnw::pages;
using namespace urnw::rows;

namespace urnw {

// winrt::implements makes IInspectable a member typedef of every C++/WinRT
// implementation type, which is why MainWindow could name it unqualified. A
// plain class outside that hierarchy has to bring it in.
using winrt::Windows::Foundation::IInspectable;

// ProductUpdatesPresentation.h spells the sdk's codes so its spec needs no sdk
// header; they are the sdk's.
static_assert(std::string_view(urnet::ProductUpdatesEmailErrorEmpty) == productupdates::kErrorEmpty);
static_assert(std::string_view(urnet::ProductUpdatesEmailErrorInvalid) == productupdates::kErrorInvalid);
static_assert(std::string_view(urnet::ProductUpdatesEmailErrorRateLimited) ==
              productupdates::kErrorRateLimited);
static_assert(std::string_view(urnet::ProductUpdatesEmailErrorEmailLogin) ==
              productupdates::kErrorEmailLogin);
static_assert(std::string_view(urnet::ProductUpdatesEmailErrorFailed) == productupdates::kErrorFailed);
static_assert(std::string_view(urnet::ProductUpdatesEmailErrorOutcomeUnknown) ==
              productupdates::kErrorOutcomeUnknown);
static_assert(std::string_view(urnet::ProductUpdatesEmailErrorNotSent) == productupdates::kErrorNotSent);
static_assert(std::string_view(urnet::ProductUpdatesEmailErrorRetryShortly) ==
              productupdates::kErrorRetryShortly);

namespace {

// The community links. Both URLs also appear inside their localized markdown
// strings; these constants are what the affordance actually opens, and the two
// must be kept in step (the apple client carries the same duplication).
constexpr wchar_t kDiscordUrl[] = L"https://discord.com/invite/RUNZXMwPRK";
constexpr wchar_t kDePinHubUrl[] = L"https://depinhub.io/projects/urnetwork";

// A loaded value, or the Empty state when the server genuinely returned
// nothing. Never a bare em dash: rows::FieldState exists precisely because one
// dash cannot mean "not requested", "in flight", "nothing" and "failed" at once.
void ApplyValue(TextBlock const& field, std::string const& value) {
  if (value.empty()) {
    ApplyFieldState(field, FieldState::Empty);
    return;
  }
  ApplyFieldState(field, FieldState::Loaded, winrt::to_hstring(value));
}

// apple AuthMethods.parseAuthMethods: the server's auth_types list is the
// source, with the older single auth_type + userAuth shape as the fallback.
std::vector<std::string> ParseAuthMethods(urnet::NetworkUser const& user) {
  std::vector<std::string> methods;
  if (user.auth_types) {
    for (auto const& type : *user.auth_types) {
      if (!type.empty()) methods.push_back(type);
    }
  }
  if (!methods.empty()) return methods;
  if (!user.auth_type.empty()) methods.push_back(user.auth_type);
  if (user.user_auth && !user.user_auth->empty()) {
    const std::string derived =
        user.user_auth->find('@') != std::string::npos ? "email" : *user.user_auth;
    if (std::find(methods.begin(), methods.end(), derived) == methods.end()) {
      methods.push_back(derived);
    }
  }
  return methods;
}

// The auth type is a SERVER IDENTIFIER ("email", "google", "solana"), not a UI
// string, so it is rendered as data with its first letter raised - exactly as
// apple's methodDisplayName does, and for the same reason: there is no
// localization key per provider and inventing English ones would be worse.
std::string AuthMethodLabel(std::string const& authType) {
  if (authType.empty()) return authType;
  std::string label = authType;
  label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
  return label;
}

// The store key a label SHOULD have, with the English it falls back to until
// that key lands. This is DeveloperPage's Dev() idiom, verbatim and for the same
// reason: Localized() returns the key id itself on a miss, so the fallback is
// taken exactly when the store has nothing, and the screen localizes with no
// code change the moment @urnetwork/localizations grows the key.
//
// Used for two section titles and one About row label. 945 keys ship and none
// of "Advanced", "About" or "App version" is among them, and all are surfaces
// the reconciled IA names explicitly. They extract mechanically:
//
//     grep -oE 'Missing\("[a-z0-9_]+"' SettingsPage.cpp | sort -u
hstring Missing(std::string_view key, const wchar_t* english) {
  std::wstring value = urnw::Localized(key);
  if (value == urnw::Widen(key)) return hstring{english};
  return hstring{value};
}

// The leading marks of the Account rows this class builds (server
// session/REVOKE-UI-FINAL.md §1.2: every Account row leads with one, as
// android's and apple's do). Segoe Fluent Icons; android and apple mark none
// of these rows, so each is the glyph closest to what the row is.
// AccountPage.cpp and MainWindow.xaml carry the profile's and the referrals'.
constexpr wchar_t kSignInMethodGlyph[] = L"\uE8D7";   // Permissions, a key: a way to sign in
constexpr wchar_t kAuthCodeGlyph[] = L"\uE75F";       // Dialpad: a code typed on another device
constexpr wchar_t kClientIdGlyph[] = L"\uE8EC";       // Tag: this device's identifier
constexpr wchar_t kSignOutGlyph[] = L"\uF3B1";        // SignOut
constexpr wchar_t kDeleteAccountGlyph[] = L"\uE74D";  // Delete, the bin

// The row kit's pane mode for a scope, put back as it was at the end. For a
// renderer that runs after its section's build, which is where the mode is set.
class PaneModeScope {
 public:
  PaneModeScope() : previous_(rows::PaneMode()) { rows::SetPaneMode(true); }
  ~PaneModeScope() { rows::SetPaneMode(previous_); }
  PaneModeScope(PaneModeScope const&) = delete;
  PaneModeScope& operator=(PaneModeScope const&) = delete;

 private:
  bool previous_;
};

// A screen reader hears a live region only when its peer says it changed, and
// a peer exists only while assistive technology is asking (CryptoPayViews.cpp).
void Announce(FrameworkElement const& line) {
  namespace peers = winrt::Microsoft::UI::Xaml::Automation::Peers;
  if (!line) return;
  if (auto peer = peers::FrameworkElementAutomationPeer::FromElement(line)) {
    peer.RaiseAutomationEvent(peers::AutomationEvents::LiveRegionChanged);
  }
}

// An address set into a line of the user's language, isolated (FSI ... PDI)
// so an Arabic, Persian or Hebrew line keeps it whole and in its own order.
std::wstring IsolatedAddress(std::string const& email) {
  return L"\u2068" + Widen(email) + L"\u2069";
}

// A line by its store key from ProductUpdatesPresentation.h, which answers
// nullptr when there is nothing to say.
hstring OptionalLine(const char* line) { return line ? Loc(line) : hstring{}; }

}  // namespace

SettingsPage::SettingsPage(winrt::URnetwork::implementation::MainWindow& window)
    : w_(window),
      snackbar_(window.SupportInfo(), window.DispatcherQueue()),
      accountSnackbar_(window.AccountSnackbar(), window.DispatcherQueue()),
      feedbackStillWorking_(window.FeedbackStillWorkingText()) {
  // The Hotspot proxy sheet's snapshots, which SdkHost pushes on the
  // controller's thread or on its opener's: they hop through the dispatcher
  // like every SdkHost push, and resolve the window only on the UI side.
  Sdk().SetProxyDevicesHandler(
      [queue = window.DispatcherQueue(),
       weak = window.get_weak()](std::optional<SdkHost::ProxyDevicesSnapshot> snapshot) {
        queue.TryEnqueue([weak, snapshot = std::move(snapshot)] {
          if (auto self = weak.get()) self->settings().ApplyProxyDevices(snapshot);
        });
      });
  // The earnings email row's pushes, told on whichever thread saw them: they
  // hop through the dispatcher, and the row is read again there
  // (ApplyEarningsEmail).
  Sdk().SetEarningsEmailHandler([queue = window.DispatcherQueue(), weak = window.get_weak()] {
    queue.TryEnqueue([weak] {
      if (auto self = weak.get()) self->settings().ApplyEarningsEmail();
    });
  });
  // Per-app split tunneling's availability, told on whichever thread adopted
  // the service's status: it hops through the dispatcher, and the App split
  // rules row and sheet read it again there (ApplyAppSplit).
  Sdk().SetAppSplitHandler([queue = window.DispatcherQueue(), weak = window.get_weak()] {
    queue.TryEnqueue([weak] {
      if (auto self = weak.get()) self->settings().ApplyAppSplit();
    });
  });
  // Send follows the sdk's rule for the form (ApplyFeedbackSendButton), so each
  // edit of the text or the rating reads it again
  window.FeedbackText().TextChanged([this](auto const&, auto const&) { ApplyFeedbackSendButton(); });
  urnw::kit::TurnByWords(window.FeedbackIncludeLogsWords(), window.FeedbackIncludeLogs());
  window.FeedbackRating().ValueChanged(
      [this](auto const&, auto const&) { ApplyFeedbackSendButton(); });
}

void SettingsPage::ApplyStrings() {
  BuildSections();  // idempotent

  // support: two pane headers, and a landmark name each so a screen reader
  // can tell the form from the way to reach a human
  w_.SupportPaneATitle().Text(Loc("feedback"));
  w_.SupportPaneBTitle().Text(Loc("support"));
  // Why the screen exists, in one sentence. Already in the store, used nowhere
  // until this destination: the panel opened on five bare controls and no
  // sentence.
  w_.SupportIntroText().Text(Loc("site_app_support_intro"));
  w_.FeedbackRating().Caption(Loc("how_are_we_doing"));
  w_.FeedbackText().Header(LocBox("anything_else"));
  // The control shipped with no words whatsoever - an unlabelled tick offering to
  // upload the user's logs. The string existed the whole time.
  w_.FeedbackIncludeLogsLabel().Text(Loc("feedback_include_logs"));
  // The primary action's label ("Send", or "Sending…" while the request is out;
  // ApplyFeedbackSendButton owns both): the one way to submit this form is
  // never nameless to a screen reader.
  ApplyFeedbackSendButton();
  Automation::AutomationProperties::SetName(w_.SupportPaneA(), Loc("feedback"));
  Automation::AutomationProperties::SetName(w_.SupportPaneB(), Loc("support"));

  // settings: three pane headers, and a landmark name each so a screen reader
  // can tell the three regions apart. About folds first (1400dip of window);
  // its rows keep a second door at the foot of General (the fold hosts in
  // BuildSections), which is what the first About pane lacked.
  w_.SettingsPaneATitle().Text(Loc("general"));
  w_.SettingsPaneBTitle().Text(Loc("device"));
  w_.SettingsPaneCTitle().Text(Missing("about", L"About"));
  Automation::AutomationProperties::SetName(w_.SettingsPaneA(), Loc("general"));
  Automation::AutomationProperties::SetName(w_.SettingsPaneB(), Loc("device"));
  Automation::AutomationProperties::SetName(w_.SettingsPaneC(), Missing("about", L"About"));

  // The heading over the destructive end. It sits on ACCOUNT now (the rows under
  // it are Sign out and Delete account), which is why it is painted from here
  // rather than from AccountPage: this class still owns those rows.
  w_.SettingsAccountHeading().Text(Loc("account"));
}

// ---- section construction --------------------------------------------------

void SettingsPage::BuildSections() {
  if (built_) return;
  built_ = true;

  // R4 / spec override #2: THE ACCOUNT-SUBJECT SECTIONS ARE BUILT ONTO ACCOUNT.
  //
  // Login methods, the auth code, the client id, the bonus referral code, the
  // referral network, Manage Subscription and Delete account are not settings -
  // they are the account - and the reconciled IA moves them to that destination.
  // What did NOT move is this class: it owns their sheets, their loads, their
  // echo guards and their FieldState wiring, and re-homing four hundred lines of
  // that into AccountPage would have been a rewrite dressed up as a move. So the
  // builders stay here and the HOSTS they build into are Account's.
  //
  // Two consequences worth knowing:
  //   * LoadSettings() is what fills these rows, so MainWindow's navigation relay
  //     now calls it for the ACCOUNT destination as well as for Settings.
  //   * ResetForSignOut() still clears them from here, which is correct - they
  //     are still this object's state.
  //
  // Pane mode (rows::SetPaneMode) makes the same builder calls emit the pane
  // vocabulary instead of cards. It is set around the whole build because
  // Account is a pane shell; the Settings sections below are switched back for
  // now and follow in their own change.
  rows::SetPaneMode(true);
  BuildSecuritySection(w_.AccountSecurityHost());
  BuildReferralSection(w_.ReferralsNetworkHost());
  BuildSubscriptionSection(w_.AccountPlanExtraHost());
  BuildDangerSection();
  rows::SetPaneMode(false);

  // ---- what stays on Settings: preferences, in three panes ----------------
  // col 0 what the app DOES, col 1 what this machine IS, col 2 what the app is.
  // Each pane is one constrained column of rows, which is how the Windows
  // single-column settings guidance and the full-bleed pane model reconcile:
  // three columns of ~660dip in the 2062dip window this app is judged in.
  //
  // About folds first (1400dip of window) and Device below 900
  // (MainWindow::ApplyBreakpoint's settingsThree/settingsTwo gates), and the
  // fold rule bars a foldable pane from owning content with no second door:
  // About owns the version/update rows, Device the Advanced-mode toggle (with
  // Advanced OFF at a narrow window there was no way to turn it on). So those
  // rows build twice, the BuildSupportContactSection pattern one destination
  // over: once into their own pane above, once into the fold hosts at the foot
  // of General, and the gates show exactly one copy of each -
  // ApplyAboutPaneVisible for the version copy (which joins the Licenses row's
  // fold copy under its About strip, so the folded foot of General reads as
  // one About block), ApplyPaneBFolded for the Advanced toggle.
  rows::SetPaneMode(true);
  auto general = w_.SettingsSections();
  auto device = w_.SettingsSectionsRight();
  auto about = w_.SettingsAboutHost();
  BuildGeneralSection(general);
  BuildConnectionsSection(general);
  sidecarRows_ = StackPanel();
  general.Children().Append(sidecarRows_);
  ShowSidecarRows(std::move(sidecarGroups_));
  BuildDeviceSection(device);
  BuildIdentitySection(device);
  BuildAdvancedSection(device);
  BuildVersionSection(about);
  BuildLicensesRows(about, general);
  BuildStayInTouchSection(about);
  versionFoldHost_ = StackPanel();
  versionFoldHost_.Visibility(aboutPaneVisible_ ? Visibility::Collapsed
                                                : Visibility::Visible);
  general.Children().Append(versionFoldHost_);
  BuildVersionFoldSection(versionFoldHost_);
  paneBFoldHost_ = StackPanel();
  paneBFoldHost_.Visibility(paneBFolded_ ? Visibility::Visible : Visibility::Collapsed);
  general.Children().Append(paneBFoldHost_);
  BuildAdvancedFoldSection(paneBFoldHost_);
  rows::SetPaneMode(false);

  // ---- Support: the way to reach a human, in BOTH its homes ----------------
  // The same section is built twice: into pane B for the two-pane widths, and
  // into SupportContactInline (under the Send button) for the folded one. The
  // breakpoint shows exactly one of the hosts, so only one copy is ever on
  // screen; the inline copy carries the group header because there is no pane
  // header strip naming it there.
  rows::SetPaneMode(true);
  BuildSupportContactSection(w_.SupportContactHost(), false);
  BuildSupportContactSection(w_.SupportContactInline(), true);
  rows::SetPaneMode(false);

  // Everything that can be read without a round trip, so the page is not blank
  // before (or without) a load: the client id and the persisted kill switch.
  ApplyLocalDeviceState();
  // urnet::version() is EMPTY in this SDK build (the "sdk initialized:
  // version=" startup line shows it too), so the app version is what actually
  // identifies the build here.
  const std::string sdkVersion = urnet::version();
  ApplyValue(versionValue_, sdkVersion.empty() ? Sdk().appVersion() : sdkVersion);
  // ...and the fold-gated copy (BuildVersionFoldSection): one value, both rows.
  ApplyValue(versionValueFold_, sdkVersion.empty() ? Sdk().appVersion() : sdkVersion);
}

// HOW THE ACCOUNT SIGNS IN. Built onto Account's pane B (spec override #2):
// login methods, the short-lived auth code, and the client id support asks for.
void SettingsPage::BuildSecuritySection(Panel const& host) {
  // "Secure Your Account" is the shipped string closest to a Security heading;
  // the store has no "Security" key. Reported as a needed addition.
  Heading(host, Loc("secure_your_account"), L"");
  auto card = Card(host);

  // Sign-in methods FIRST: it is the section's subject, and it was buried under
  // three other rows when this lived on Settings.
  authMethodsPanel_ = StackPanel();
  card.Children().Append(authMethodsPanel_);
  auto addAuth = ButtonRow(card, kit::MakeRowGlyph(kSignInMethodGlyph),
                           Loc("site_app_login_methods"), hstring{}, Loc("add"));
  addAuth.Click([this](auto const&, auto const&) { ShowAddAuthSheet(); });
  // Nothing has been asked for yet; LoadSettings moves this on.
  RenderAuthMethods(FieldState::NoSession);

  // Auth code - a short-lived credential for signing in on another device.
  auto authCodeButton = ButtonRow(card, kit::MakeRowGlyph(kAuthCodeGlyph), Loc("auth_code"),
                                  Loc("created_auth_codes_expire_after_5_minutes"),
                                  Loc("site_app_create_auth_code"));
  authCodeButton.Click([this](auto const&, auto const&) { ShowAuthCodeSheet(); });

  // Client ID - the identifier support asks for; copy is the only action.
  clientIdValue_ = ValueActionRow(card, kit::MakeRowGlyph(kClientIdGlyph), Loc("client_id"),
                                  Loc("copy"), clientIdCopy_);
  clientIdCopy_.IsEnabled(false);
  clientIdCopy_.Click([this](auto const&, auto const&) {
    if (clientId_.empty()) return;
    CopyToClipboard(clientId_);
    snackbar_.Show(Loc("client_id_copied_to_clipboard"), InfoBarSeverity::Success);
  });
}

// WHO REFERRED WHOM. Built onto the Refer and earn page (ReferralsView), under
// the shared referral card and the figures ReferralsPage builds: this class
// still owns the referral-network sheet, its load and its FieldState wiring.
// The bonus code (with copy and share) is part of the card now.
void SettingsPage::BuildReferralSection(Panel const& host) {
  auto card = Card(host);

  // Referral network - who referred THIS network, editable in a sheet.
  auto referralButton = NavRow(card, Loc("referral_network"), referralNetworkValue_);
  referralButton.Click([this](auto const&, auto const&) { ShowReferralNetworkSheet(); });

  // The row starts in the state that says WHY it is empty. Without this it
  // rendered as a blank cell before any load ran - the exact "is this empty,
  // loading, or broken?" ambiguity FieldState exists to remove, and it was
  // visible on screen because --preview-ui never calls LoadSettings.
  ApplyFieldState(referralNetworkValue_, FieldState::NoSession);
}

void SettingsPage::BuildDeviceSection(Panel const& host) {
  // No group header: the pane header strip above already carries this word, and
  // a 28px strip repeating it read as a stutter - the same reason the
  // leaderboard has no panel heading under its destination title.
  auto card = Card(host);
  auto nameButton = NavRow(card, Loc("device_name_label"), deviceNameValue_);
  nameButton.Click([this](auto const&, auto const&) { ShowDeviceNameSheet(); });
  // Spec is server-assigned and read-only, exactly as on macOS.
  deviceSpecValue_ = ValueRow(card, Loc("device_spec_label"));
  ApplyFieldState(deviceNameValue_, FieldState::NoSession);
  ApplyFieldState(deviceSpecValue_, FieldState::NoSession);
  // The network's devices and hosted proxies, each removable but this one, to
  // free a slot of the concurrent client limit: the list the client limit
  // notice opens (ManageDevicesSheet; owner, 2026-11-08). It needs no session:
  // without one the list opens on the sign-in token.
  TextBlock unused{nullptr};
  auto manageDevices = NavRow(card, Loc("manage_devices"), unused);
  // the account's list, not a refused sign-in's
  manageDevices.Click([this](auto const&, auto const&) { w_.ShowManageDevicesSheet(false); });
}

// GENERAL. One preference ships today - whether the account wants product mail -
// and it IS a preference, so it opens the settings destination instead of
// sitting at the bottom of a community card as it used to.
void SettingsPage::BuildGeneralSection(Panel const& host) {
  // No group header: the pane header strip above already carries this word, and
  // a 28px strip repeating it read as a stutter - the same reason the
  // leaderboard has no panel heading under its destination title.
  auto card = Card(host);

  // Appearance first: what every other row here is drawn in.
  BuildAppearanceRow(card);

  // The product-updates row in a panel of its own, so the prompt's Open
  // Settings can bring all of it into view (RevealProductUpdates).
  productUpdatesRows_ = StackPanel();
  card.Children().Append(productUpdatesRows_);
  productUpdatesState_ = TextBlock();
  productUpdatesState_.FontSize(12);
  productUpdatesState_.TextWrapping(TextWrapping::Wrap);
  productUpdates_ = ToggleRow(productUpdatesRows_, Loc("send_product_updates"), hstring{});
  productUpdates_.IsEnabled(false);  // until the current value has been read
  productUpdates_.Toggled([this](auto const&, auto const&) { OnProductUpdatesToggled(); });
  // This was the ONE async field with no FieldState: a failed read left the
  // toggle disabled, byte-identical on screen to "no session" and to "still
  // loading". The line under it says which.
  rows::StatusLine(productUpdatesRows_, productUpdatesState_);
  ApplyFieldState(productUpdatesState_, FieldState::NoSession);
  // A network that signs in with a seed phrase, a wallet or as a guest has
  // nowhere to send product updates: the email field under the toggle (owner,
  // 2026-11-30). Hidden until a read says so.
  BuildProductUpdatesEmail(productUpdatesRows_);

  // Send me earnings emails, below product updates (owner, 2026-12-09: "Keep
  // it, add a toggle (Recommended)"): the email after each epoch, which its
  // unsubscribe link stops, with support the only way back in until now. The
  // sdk's controller draws it (ApplyEarningsEmail): hidden until a read says
  // the network signs in with an email, and the failed line under the switch
  // in the product-updates refusal's style.
  earningsEmailRows_ = StackPanel();
  earningsEmailRows_.Visibility(Visibility::Collapsed);
  card.Children().Append(earningsEmailRows_);
  earningsEmail_ = ToggleRow(earningsEmailRows_, Loc("earnings_emails_setting"), hstring{});
  earningsEmail_.IsEnabled(false);  // until a read draws the row
  earningsEmail_.Toggled([this](auto const&, auto const&) { OnEarningsEmailToggled(); });
  // assertive: it says why the switch did not move
  earningsEmailError_ = TextBlock();
  earningsEmailError_.FontSize(12);
  earningsEmailError_.TextWrapping(TextWrapping::Wrap);
  earningsEmailError_.Foreground(colors::DangerBrush());
  Automation::AutomationProperties::SetLiveSetting(
      earningsEmailError_, Automation::Peers::AutomationLiveSetting::Assertive);
  rows::StatusLine(earningsEmailRows_, earningsEmailError_);
  // the row as the controller holds it: it may have read before this build
  ApplyEarningsEmail();

  // Check for updates automatically (beta spec §5). A LOCAL preference, unlike
  // the account row above it: persisted in app_prefs.json beside Advanced Mode
  // — it describes this installation, not the account — which is why it needs
  // no session, no FieldState and no server round-trip. Default ON; turning it
  // on also fires a check right away (see SetAutoCheckEnabled). The labels are
  // Adv() ids like every update-surface string.
  autoUpdateCheck_ = ToggleRow(
      card, Adv("upd_auto_check", L"Check for updates automatically"),
      Adv("upd_auto_check_note",
          L"Look for new releases shortly after launch and every six hours. "
          L"Nothing is ever installed without a click."));
  autoUpdateCheck_.IsOn(urnw::UpdateChecker::AutoCheckEnabled());
  autoUpdateCheck_.Toggled([this](auto const&, auto const&) {
    urnw::pages::Updates().SetAutoCheckEnabled(autoUpdateCheck_.IsOn());
  });

  // Notify me when my internet is slow (SlowInternet.h): whether the tray
  // posts its balloon once per slow episode. A local preference like the one
  // above, in app_prefs.json, default ON; the tray keeps showing the slow
  // state either way, so this only silences the notice.
  slowInternetNotify_ = ToggleRow(card, Loc("slow_internet_notify_toggle"), hstring{});
  slowInternetNotify_.IsOn(urnw::pages::SlowInternetNotify());
  slowInternetNotify_.Toggled([this](auto const&, auto const&) {
    urnw::pages::SetSlowInternetNotify(slowInternetNotify_.IsOn());
  });

  // Trial reminder (SubscriptionState.h): whether the app posts its
  // notification 2 days before a free trial ends, at the sdk's moment. A local
  // preference like the one above, in app_prefs.json, on by default; a change
  // applies the sdk's plan for the reminder at once (AppController).
  trialReminder_ = ToggleRow(card, Loc("settings_trial_reminder"), Loc("settings_trial_reminder_description"));
  trialReminder_.IsOn(urnw::pages::TrialReminderOn());
  trialReminder_.Toggled([this](auto const&, auto const&) {
    urnw::pages::SetTrialReminderOn(trialReminder_.IsOn());
  });
  // Connection reminders (owner's go, 2026-11-30): the tray's notification
  // after 14 and 30 days without a connection (ReengageReminders.h). The
  // switch is the sdk's, kept with the network space and on until the user
  // turns it off, so it is read again whenever the page loads: a sign-out
  // clears it back to on.
  connectionReminders_ = ToggleRow(card, Loc("reengage_reminders_setting_title"),
                                   Loc("reengage_reminders_setting_description"));
  ApplyConnectionReminders();
  connectionReminders_.Toggled([this](auto const&, auto const&) { OnConnectionRemindersToggled(); });
  // Data and plan alerts (owner, 2026-12-15; DataPlanAlerts.h): whether the
  // tray posts its notification when today's free data is nearly used, or a
  // year of Pro that does not renew is about to end. A local preference like
  // the trial reminder's, in app_prefs.json, on by default; the notices on the
  // connect column show either way, so this only silences the notification.
  dataPlanAlerts_ = ToggleRow(card, Loc("settings_data_plan_alerts"),
                              Loc("settings_data_plan_alerts_description"));
  dataPlanAlerts_.IsOn(urnw::pages::DataPlanAlertsOn());
  dataPlanAlerts_.Toggled([this](auto const&, auto const&) {
    urnw::pages::SetDataPlanAlertsOn(dataPlanAlerts_.IsOn());
  });

  // Launch URnetwork on system startup, as on macOS (owner decision,
  // 2026-10-05): this installation's own registration with Windows, so it
  // needs no session. Off until the user turns it on; a sign-in then starts
  // the app in the tray (StartupRegistration.h). The value is Windows's, read
  // again whenever the page loads, since Task Manager can switch it off too.
  launchAtStartup_ = ToggleRow(card, Loc("launch_urnetwork_on_system_startup"), hstring{});
  ApplyLaunchAtStartup();
  launchAtStartup_.Toggled([this](auto const&, auto const&) { OnLaunchAtStartupToggled(); });
  startupSidecarLine_ = StackPanel();
  card.Children().Append(startupSidecarLine_);
  // whole, not a row's note, which a pane cuts to one line
  Supporting(startupSidecarLine_, Loc("settings_startup_sidecar_line"));
  ShowStartupSidecarLine(startupSidecarLineShown_);

  // Connect automatically when the app starts (ConnectOnLaunch.h), as on Linux:
  // a preference of this installation, off until the user turns it on. It
  // changes the next launch and connects nothing now, as its note says.
  connectOnLaunch_ = ToggleRow(card, Loc("conn_connect_on_launch"), Loc("conn_connect_on_launch_note"));
  ApplyConnectOnLaunch();
  connectOnLaunch_.Toggled([this](auto const&, auto const&) {
    if (applyingConnectOnLaunch_) return;  // the read wrote it; do not echo it back
    urnw::pages::SetConnectsOnLaunch(connectOnLaunch_.IsOn());
  });

  TextBlock unused{nullptr};
  surveyRow_ = NavRow(card, Loc("settings_rate_urnetwork"), unused);
  surveyRow_.Click([this](auto const&, auto const&) { w_.OpenSurvey(); });
  ShowSurveyRow(surveyRowShown_);
}

void SettingsPage::ShowSurveyRow(bool shown) {
  surveyRowShown_ = shown;
  if (surveyRow_) surveyRow_.Visibility(shown ? Visibility::Visible : Visibility::Collapsed);
}

void SettingsPage::ShowStartupSidecarLine(bool shown) {
  startupSidecarLineShown_ = shown;
  if (startupSidecarLine_) startupSidecarLine_.Visibility(shown ? Visibility::Visible : Visibility::Collapsed);
}

void SettingsPage::ShowUpdateRow() {
  // Deferred: the page may have been shown this tick and has no layout yet. Of the
  // two rows the one in the folded-away place moves nothing.
  auto queue = w_.DispatcherQueue();
  if (!queue) return;
  queue.TryEnqueue([row = updateStateValue_, fold = updateStateValueFold_] {
    if (row) row.StartBringIntoView();
    if (fold) fold.StartBringIntoView();
  });
}

void SettingsPage::ShowSidecarRows(std::vector<urnw::sidecar::SettingsGroup> groups) {
  const bool built = sidecarRows_ != nullptr;
  // the same rows again would drop the focus
  if (built && sidecarRows_.Children().Size() != 0 && sidecarGroups_ == groups) return;
  sidecarGroups_ = std::move(groups);
  if (!built) return;
  sidecarRows_.Children().Clear();
  const bool inPane = rows::PaneMode();
  rows::SetPaneMode(true);
  for (const urnw::sidecar::SettingsGroup& group : sidecarGroups_) {
    Heading(sidecarRows_, group.title, hstring{});
    auto card = Card(sidecarRows_);
    for (const urnw::sidecar::SettingsRow& row : group.rows) {
      TextBlock unused{nullptr};
      NavRow(card, row.title, unused).Click([this, screen = row.screen](auto const&, auto const&) {
        w_.OpenSidecarSetting(screen);
      });
    }
  }
  rows::SetPaneMode(inPane);
}

// Appearance (owner, 2026-12-07): Dark, Light or Auto in the app's segmented
// control (the SelectorBar Connect options' window type is), Dark by default,
// and the line that says what Auto does, as the mock draws it: the title, the
// three choices, the note. The choice is the sdk's (Theme.h): this row shows
// the theme's and hands a tap to it, which stores it and recolors the app at
// once. A pane row of its own, with the 12px inset and the bottom hairline.
void SettingsPage::BuildAppearanceRow(Panel const& host) {
  StackPanel column;
  column.Spacing(8);

  TextBlock title;
  title.Style(Lookup(L"UrRowTitleStyle"));
  title.Text(Loc("appearance"));
  // the bar carries the same name; the title is not a second item to read
  Automation::AutomationProperties::SetAccessibilityView(title, Automation::Peers::AccessibilityView::Raw);
  column.Children().Append(title);

  appearanceBar_ = SelectorBar();
  appearanceBar_.HorizontalAlignment(HorizontalAlignment::Left);
  Automation::AutomationProperties::SetName(appearanceBar_, Loc("appearance"));
  Automation::AutomationProperties::SetAutomationId(appearanceBar_, L"acceptance.settings.appearance");
  appearanceDark_ = SelectorBarItem();
  appearanceDark_.Text(Loc("appearance_dark"));
  appearanceLight_ = SelectorBarItem();
  appearanceLight_.Text(Loc("appearance_light"));
  // "Auto" is the store's window_type_auto, the same word in every language
  appearanceAuto_ = SelectorBarItem();
  appearanceAuto_.Text(Loc("window_type_auto"));
  appearanceBar_.Items().Append(appearanceDark_);
  appearanceBar_.Items().Append(appearanceLight_);
  appearanceBar_.Items().Append(appearanceAuto_);
  kit::MakeSegmented(appearanceBar_);
  appearanceBar_.SelectionChanged(
      [this](SelectorBar const&, SelectorBarSelectionChangedEventArgs const&) { OnAppearanceChanged(); });
  Border appearanceTrack;
  appearanceTrack.Style(Lookup(L"UrSegmentTrackStyle"));
  appearanceTrack.Child(appearanceBar_);
  column.Children().Append(appearanceTrack);

  TextBlock note;
  note.Style(Lookup(L"UrRowNoteStyle"));
  note.Text(Loc("appearance_auto_note"));
  note.TextWrapping(TextWrapping::Wrap);
  note.TextTrimming(TextTrimming::None);
  column.Children().Append(note);
  Automation::AutomationProperties::SetFullDescription(appearanceBar_, note.Text());

  Border row;
  row.Padding(ThicknessHelper::FromLengths(urnw::kit::kPaneInset, 8, urnw::kit::kPaneInset, 8));
  row.BorderBrush(colors::BorderBrush());
  row.BorderThickness(ThicknessHelper::FromLengths(0, 0, 0, 1));
  row.Child(column);
  host.Children().Append(row);

  ApplyAppearanceChoice();
  // the choice can change under the page (the sdk's listener, a new network
  // space); the bar follows
  appearanceSubscription_ = theme::Subscribe([this] { ApplyAppearanceChoice(); });
}

void SettingsPage::ApplyAppearanceChoice() {
  if (!appearanceBar_) return;
  SelectorBarItem item = appearanceAuto_;
  switch (theme::CurrentChoice()) {
    case appearance::Choice::Dark: item = appearanceDark_; break;
    case appearance::Choice::Light: item = appearanceLight_; break;
    case appearance::Choice::Auto: break;
  }
  if (appearanceBar_.SelectedItem() == item) return;
  applyingAppearance_ = true;
  appearanceBar_.SelectedItem(item);
  applyingAppearance_ = false;
}

void SettingsPage::OnAppearanceChanged() {
  if (applyingAppearance_) return;
  const SelectorBarItem item = appearanceBar_.SelectedItem();
  if (!item) return;
  appearance::Choice choice = appearance::Choice::Auto;
  if (item == appearanceDark_) choice = appearance::Choice::Dark;
  if (item == appearanceLight_) choice = appearance::Choice::Light;
  theme::SetChoice(choice);
}

// The email block under the product-updates toggle, on the pane's rhythm: the
// 12px inset and one bottom hairline for the whole block, the field under its
// caption (AccountPage's field rows). The consent line is, with the toggle's
// label, the consent text the server keeps with the address
// (product_updates_email_1), so it always shows with the field, wraps and is
// never trimmed. Then the confirmation's status, Send the link again while the
// confirmation waits, and the refusal line.
void SettingsPage::BuildProductUpdatesEmail(Panel const& host) {
  StackPanel column;
  column.Spacing(8);

  TextBlock caption;
  caption.Text(Loc("site_app_email"));
  caption.FontSize(12);
  caption.Foreground(colors::MutedBrush());
  // the field carries the same name; the caption is not a second item to read
  Automation::AutomationProperties::SetAccessibilityView(
      caption, Automation::Peers::AccessibilityView::Raw);
  column.Children().Append(caption);

  productUpdatesEmail_ = TextBox();
  productUpdatesEmail_.Style(Lookup(L"UrTextInputStyle"));
  {
    // the email keyboard, which also leaves the first letter as typed
    winrt::Microsoft::UI::Xaml::Input::InputScope scope;
    winrt::Microsoft::UI::Xaml::Input::InputScopeName email;
    email.NameValue(winrt::Microsoft::UI::Xaml::Input::InputScopeNameValue::EmailSmtpAddress);
    scope.Names().Append(email);
    productUpdatesEmail_.InputScope(scope);
  }
  // an address: no spelling marks, no suggested words
  productUpdatesEmail_.IsSpellCheckEnabled(false);
  productUpdatesEmail_.IsTextPredictionEnabled(false);
  Automation::AutomationProperties::SetName(productUpdatesEmail_, Loc("site_app_email"));
  Automation::AutomationProperties::SetAutomationId(productUpdatesEmail_,
                                                    L"acceptance.settings.product-updates-email");
  productUpdatesEmail_.TextChanged([this](auto const&, auto const&) { OnProductUpdatesEmailEdited(); });
  column.Children().Append(productUpdatesEmail_);

  TextBlock consent;
  consent.Text(Loc("product_updates_email_consent"));
  consent.FontSize(12);
  consent.TextWrapping(TextWrapping::Wrap);
  consent.Foreground(colors::MutedBrush());
  column.Children().Append(consent);
  // a screen reader hears what the address is for at the field
  Automation::AutomationProperties::SetFullDescription(productUpdatesEmail_, consent.Text());

  // a polite live region: the confirmation lands while the page may show
  productUpdatesStatus_ = TextBlock();
  productUpdatesStatus_.FontSize(12);
  productUpdatesStatus_.TextWrapping(TextWrapping::Wrap);
  productUpdatesStatus_.Foreground(colors::TextBrush());
  productUpdatesStatus_.Visibility(Visibility::Collapsed);
  Automation::AutomationProperties::SetLiveSetting(
      productUpdatesStatus_, Automation::Peers::AutomationLiveSetting::Polite);
  column.Children().Append(productUpdatesStatus_);

  productUpdatesResend_ = HyperlinkButton();
  productUpdatesResend_.Content(winrt::box_value(Loc("product_updates_email_resend")));
  productUpdatesResend_.Padding(ThicknessHelper::FromLengths(0, 0, 0, 0));
  productUpdatesResend_.Visibility(Visibility::Collapsed);
  productUpdatesResend_.Click([this](auto const&, auto const&) { OnProductUpdatesResend(); });
  column.Children().Append(productUpdatesResend_);

  // assertive: a refusal answers after the toggle moved, and says why it is
  // back where it was
  productUpdatesError_ = TextBlock();
  productUpdatesError_.FontSize(12);
  productUpdatesError_.TextWrapping(TextWrapping::Wrap);
  productUpdatesError_.Foreground(colors::DangerBrush());
  productUpdatesError_.Visibility(Visibility::Collapsed);
  Automation::AutomationProperties::SetLiveSetting(
      productUpdatesError_, Automation::Peers::AutomationLiveSetting::Assertive);
  column.Children().Append(productUpdatesError_);

  productUpdatesEmailBlock_ = Border();
  productUpdatesEmailBlock_.Padding(ThicknessHelper::FromLengths(urnw::kit::kPaneInset, 8, urnw::kit::kPaneInset, 8));
  productUpdatesEmailBlock_.BorderBrush(colors::BorderBrush());
  productUpdatesEmailBlock_.BorderThickness(ThicknessHelper::FromLengths(0, 0, 0, 1));
  productUpdatesEmailBlock_.Child(column);
  productUpdatesEmailBlock_.Visibility(Visibility::Collapsed);
  host.Children().Append(productUpdatesEmailBlock_);
}

// ADVANCED. The home the Advanced Mode toggle drops into, and export logs.
// The ONE apply path: MainWindow publishes the standing value here, whether it
// came from the toggle below or was restored from disk before any view existed.
// applyingAdvancedMode_ stops the resulting IsOn write from echoing back out as
// a user edit.
//
// It writes BOTH instances on every apply, and reads neither. A flip of either
// toggle has already moved that one by the time its value comes back here, so
// no instance can say whether the other still shows the old value: returning
// early because the Device pane's copy already read `on` left the fold copy
// stale, and it showed the old value as soon as the window narrowed. Writing a
// value a toggle already shows raises no Toggled; the echo guard covers the
// rest (tests/advanced_mode_twins_test.go).
void SettingsPage::ApplyAdvancedMode(bool on) {
  if (!advancedMode_) return;  // the section is not built yet
  applyingAdvancedMode_ = true;
  advancedMode_.IsOn(on);
  // ...and the fold-gated copy (BuildAdvancedFoldSection) under the SAME echo
  // guard: the one apply path writes both instances, so the two toggles can
  // never read differently.
  if (advancedModeFold_) advancedModeFold_.IsOn(on);
  applyingAdvancedMode_ = false;
}

void SettingsPage::ApplyPaneBFolded(bool folded) {
  paneBFolded_ = folded;
  if (!paneBFoldHost_) return;  // not built yet; BuildSections replays the state
  paneBFoldHost_.Visibility(folded ? Visibility::Visible : Visibility::Collapsed);
}

// The Advanced-mode toggle's SECOND door (BuildAdvancedSection is the primary;
// its comment carries the one-apply-path rule, which this copy follows
// verbatim: the toggle only writes through SdkHost, and MainWindow's apply
// path writes BOTH toggles back under the one echo guard). Export logs stays
// pane-B-only - a fold hides a convenience, not a capability, and the fold
// rule's doors are for what has no other way in.
void SettingsPage::BuildAdvancedFoldSection(Panel const& host) {
  Heading(host, Missing("advanced", L"Advanced"), hstring{});
  auto card = Card(host);
  advancedModeFold_ = ToggleRow(
      card, Adv("adv_advanced_mode", L"Advanced mode"),
      Adv("adv_advanced_mode_note",
          L"Show raw values, identifiers and the connection inspector "
          L"across the app."));
  advancedModeFold_.IsOn(Sdk().CurrentAdvancedMode());
  advancedModeFold_.Toggled([this](auto const&, auto const&) {
    if (applyingAdvancedMode_) return;  // the apply path wrote it; do not echo back
    w_.SetAdvancedMode(advancedModeFold_.IsOn());
  });
}

// The version/update rows' SECOND door (BuildVersionSection is the primary,
// and its comment carries the why and the replay contract). The About-pane
// copy needs no group header - its pane header strip names it - and this fold
// copy needs none either: it renders directly under the Licenses row's fold
// copy, whose About strip (BuildLicensesRows) heads the foot of General
// whenever the pane is folded, so the two read as one About block.
void SettingsPage::BuildVersionFoldSection(Panel const& host) {
  auto card = Card(host);
  versionValueFold_ = CopyVersionRow(card);
  // the build's own stamp (Common/Version.h), verbatim - see the primary
  BuildAppVersionRow(card);
  updateStateValueFold_ = ValueRow(card, Loc("update"));
  auto checkNow = ButtonRow(
      card, Loc("dev_check_updates"),
      Adv("upd_manual_note",
          L"Runs the release check now; the outcome lands on the row above."),
      Adv("upd_check_now", L"Check now"));
  checkNow.Click([](auto const&, auto const&) { urnw::pages::Updates().CheckNow(); });
  // Replay the standing state into the row just built: the primary's copy of
  // this call ran while this row did not exist (the fold section builds after
  // pane B's), and ApplyUpdateCheck writes BOTH instances - so this is also
  // what keeps the two rows on one outcome.
  ApplyUpdateCheck(urnw::pages::Updates().Current());
}

void SettingsPage::BuildAdvancedSection(Panel const& host) {
  Heading(host, Missing("advanced", L"Advanced"), hstring{});
  auto card = Card(host);

  // ADVANCED MODE. First in the Advanced group, above Export logs, because
  // everything the flag reveals hangs off it — including the Developer
  // destination, which folds behind it rather than staying a rail item.
  //
  // Merged here from D5: R4 rebuilt this page into panes and left this host
  // empty deliberately (a row wearing an invented English label is worse than
  // no row), while D5 built the row against the pre-pane Settings. The label
  // goes through Adv(), the same fallback the developer surface established —
  // key id in source, English until the key lands upstream — which is what
  // makes the row honest rather than invented.
  advancedModeHost_ = StackPanel();
  card.Children().Append(advancedModeHost_);

  // The toggle does NOT apply the mode itself. It persists through SdkHost,
  // which publishes back through the handler MainWindow bound in its
  // constructor, which lands in ApplyAdvancedMode — the same path a value
  // restored from disk takes. One apply path, so "set it in Settings" and "it
  // was already on at launch" cannot produce two different screens.
  advancedMode_ = ToggleRow(
      advancedModeHost_, Adv("adv_advanced_mode", L"Advanced mode"),
      Adv("adv_advanced_mode_note",
          L"Show raw values, identifiers and the connection inspector "
          L"across the app."));
  advancedMode_.IsOn(Sdk().CurrentAdvancedMode());
  advancedMode_.Toggled([this](auto const&, auto const&) {
    if (applyingAdvancedMode_) return;  // the apply path wrote it; do not echo back
    w_.SetAdvancedMode(advancedMode_.IsOn());
  });

  // Saving to a file the user picks is the ONLY log affordance here.
  //
  // There used to be a second row labelled "Share logs" that called
  // Device::uploadLogs. Three things were wrong with it and all three matter:
  // "Share logs" is apple's label for its LOCAL share sheet, not a server
  // upload, so it disclosed nothing about what left the machine; the feedback
  // id was minted client-side with newId(), so the upload correlated with
  // nothing and support could never find it; and it acknowledged with "Thanks
  // for the feedback!" when no feedback had been sent.
  //
  // Uploading now happens where apple does it - inside the feedback flow, with
  // the SERVER-issued feedback id, and only when the user ticks the box (see
  // OnSendFeedback). That makes the upload correlated, disclosed and consented.
  auto save = ButtonRow(card, Loc("save_logs"), Loc("export_logs"), Loc("save"));
  save.Click([this](auto const&, auto const&) { SaveLogsToFile(); });
}

void SettingsPage::BuildConnectionsSection(Panel const& host) {
  Heading(host, Loc("site_app_connections"), hstring{});
  auto card = Card(host);

  // Kill switch. The shipped note — "Block browser traffic when URnetwork is
  // disconnected" (site_app_kill_switch_note) — is wrong twice, and the second
  // way is what the owner ran into. It is not browser-only: it is a machine-wide
  // WFP policy. And "when disconnected" is the exact reading under which a
  // machine left blocked after pressing Disconnect looks CORRECT — it is the
  // sentence that made a plain bug read as a feature. What this guards is an
  // UNEXPECTED loss, and nothing else.
  StackPanel killSwitchControls;
  killSwitchControls.Orientation(Orientation::Horizontal);
  killSwitchControls.Spacing(8);

  Button killSwitchInfo;
  killSwitchInfo.Width(28);
  killSwitchInfo.Height(28);
  killSwitchInfo.Padding(ThicknessHelper::FromUniformLength(0));
  killSwitchInfo.Background(nullptr);
  killSwitchInfo.BorderThickness(ThicknessHelper::FromUniformLength(0));
  FontIcon killSwitchInfoGlyph;
  killSwitchInfoGlyph.FontFamily(
      winrt::Microsoft::UI::Xaml::Media::FontFamily(kit::kIconFontFamily));
  killSwitchInfoGlyph.Glyph(L"\uE946");  // Info
  killSwitchInfoGlyph.FontSize(14);
  killSwitchInfoGlyph.Foreground(colors::MutedBrush());
  killSwitchInfo.Content(killSwitchInfoGlyph);
  const auto killSwitchInfoName =
      Adv("show_kill_switch_exception", L"Show kill switch exception");
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(
      killSwitchInfo, killSwitchInfoName);
  ToolTipService::SetToolTip(killSwitchInfo, winrt::box_value(killSwitchInfoName));
  killSwitchInfo.Click(
      [this](auto const&, auto const&) { ShowKillSwitchException(); });
  killSwitchControls.Children().Append(killSwitchInfo);

  killSwitch_ = ToggleSwitch();
  killSwitch_.Style(Lookup(L"UrSwitchToggleStyle"));
  // the insufficient-balance acceptance driver's kill-switch case toggles this
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
      killSwitch_, L"acceptance.settings.kill-switch");
  killSwitchControls.Children().Append(killSwitch_);
  Row(card, Loc("kill_switch"),
      Adv("adv_kill_switch_note",
          L"If the tunnel drops unexpectedly, block this device's traffic "
          L"instead of letting it out unprotected."),
      killSwitchControls);
  killSwitch_.Toggled([this](auto const&, auto const&) { OnKillSwitchToggled(); });
  // What the toggle does NOT do, said before the disclosure below because it is
  // the question a user reading the word "kill switch" actually has. It is also
  // a promise the service has always kept and the app used not to: a deliberate
  // stop lifts the policy whatever this toggle says
  // (TunnelController::RevertMachineStateLocked's finalDisarm branch). Lockdown
  // — block whenever not connected — is a different product decision with its
  // own separately-worded toggle, and it is deliberately not shipped here.
  Supporting(card, Adv("adv_kill_switch_deliberate",
                       L"Pressing Disconnect always restores your internet "
                       L"straight away. The kill switch only applies to drops "
                       L"you did not ask for - a tunnel that stops carrying "
                       L"traffic, a network change, or the URnetwork service "
                       L"stopping."));
  // The one thing the shipped note does not say, and the one thing that is not
  // true of this feature: "traffic is held" (apart from the apps and sites the
  // user chose to bypass, owner 2026-12-21) holds while idle, but NOT during a
  // connection attempt. The service opens a DNS hole to reach our servers, and
  // that hole cannot be scoped to us - Windows performs name lookups in the DNS
  // Client service, so the permit is address-scoped and every app on the device
  // is inside it for the length of the attempt (Service/WfpPolicy.h, filter 9b).
  // Disclosed here rather than left to the log, because a user who reads "block
  // traffic when disconnected" and is not told this has been told something
  // false about the seconds that matter most.
  Supporting(card, Adv("adv_kill_switch_dns_window",
                       L"While it is on and nothing is connecting, traffic is "
                       L"held, name lookups included. Only apps and sites you "
                       L"chose to bypass can still connect. During a "
                       L"connection attempt, name lookups from any app on this "
                       L"device can leave in the clear so URnetwork can reach "
                       L"its servers; everything else stays held."));

  TextBlock unused{nullptr};
  auto blockedButton = NavRow(card, Loc("blocked_locations_2"), unused);
  blockedButton.Click([this](auto const&, auto const&) { ShowBlockedLocationsSheet(); });
  // the places a connection's picks avoid
  auto excludedButton = NavRow(card, Loc("excluded_exit_locations"), unused);
  excludedButton.Click([this](auto const&, auto const&) { ShowExcludedExitLocationsSheet(); });

  // VLESS: a server of the user's own that the client strategy also dials
  // through, for networks that block direct connections. A value of the
  // network space rather than of the session, so it needs no device; the login
  // screen's network sheet opens the same sheet before sign-in.
  auto vlessButton = NavRow(card, Loc("vless"), unused);
  vlessButton.Click([this](auto const&, auto const&) { ShowVlessSheet(); });

  // App split rules, in from the loose heading-plus-card-plus-button that used
  // to sit under both settings columns. It is a VPN-and-privacy preference like
  // the two above it, so it is a row like them.
  auto splitButton = ButtonRow(card, Loc("app_split_rules"), Loc("apps_listed_bypass_vpn"),
                               Loc("manage_apps"));
  splitButton.Click(
      [this](auto const& sender, auto const& args) { OnManageAppSplitTunnel(sender, args); });
  // While per-app split tunneling is unavailable on this PC a line under the
  // row says so; ApplyAppSplit is the only writer of its visibility. The row
  // still opens the sheet, which says why and keeps the rules already set.
  appSplitNoteHost_ = StackPanel();
  card.Children().Append(appSplitNoteHost_);
  appSplitNote_ = Supporting(appSplitNoteHost_, hstring{});
  ApplyAppSplit();

  // Hotspot proxy (sdk hotspot_proxy.go): the devices on this computer's mobile
  // hotspot or shared connection use URnetwork through an HTTP and a SOCKS5
  // proxy the service runs, as android's Settings offers on a phone, and in its
  // place there: right above the cloud proxies. The sheet draws the status
  // SdkHost pushes, so the row shows none.
  auto hotspotProxy =
      kit::MakePaneTwoLineRowButton(Loc("hotspot_proxy"), Loc("hotspot_proxy_row_note"));
  hotspotProxy.root.Click([this](auto const&, auto const&) { ShowHotspotProxySheet(); });
  card.Children().Append(hotspotProxy.root);

  // Cloud proxies, named for what they are for ("Use on a TV, console or
  // router", owner 2026-12-15). The app has no protocol switch, so WireGuard,
  // SOCKS and HTTPS proxies are created on ur.io, and this row opens that page
  // in the browser (CloudProxyLink.h). For an account that needs Pro for one,
  // the row opens the app's Get Pro instead (ApplyHostedProxies).
  cloudProxiesRow_ = kit::MakePaneTwoLineRowButton(
      Loc("use_on_tv_console_router"), Loc(profeatures::EntryNoteKey(hostedProxiesEntry_)));
  cloudProxiesRow_.root.Click([this](auto const&, auto const&) {
    if (profeatures::EntryOpensUpgrade(hostedProxiesEntry_)) {
      w_.OpenProFeatureUpgrade(URNET_PAYWALL_FEATURE_PROXY_PROTOCOL);
      return;
    }
    OpenCloudProxies();
  });
  card.Children().Append(cloudProxiesRow_.root);

  // Uninstall the VPN service (beta spec §3). Last in the group: it is the one
  // machine-level action on a page of preferences. Labels are Adv() ids — the
  // Windows wording of the service row, not linux's systemd one (see the banner
  // in ConnectPage::ApplyServiceSetup) — and the row starts collapsed until a
  // classification proves a service is actually registered; ApplyServiceSetup
  // below is the only writer of that visibility.
  serviceRowHost_ = StackPanel();
  card.Children().Append(serviceRowHost_);
  uninstallServiceButton_ = ButtonRow(
      serviceRowHost_, Adv("svc_service_label", L"VPN service"),
      Adv("svc_uninstall_note_windows",
          L"Remove the Windows service URnetwork uses to carry traffic."),
      Adv("svc_uninstall_action", L"Uninstall"));
  uninstallServiceButton_.Click(
      [this](auto const&, auto const&) { ConfirmUninstallService(); });
  serviceRowHost_.Visibility(Visibility::Collapsed);
}

void SettingsPage::ApplyServiceSetup(urnw::ServiceSetup::Snapshot const& snap) {
  if (!serviceRowHost_) return;  // the section is not built yet
  using State = urnw::ServiceSetup::State;
  const State state = snap.observation.state;
  // Registered in any form — running, stopped, or wearing the wrong version —
  // is the evidence the row needs. Everything else hides it (see the header).
  const bool registered = state == State::Running || state == State::Stopped ||
                          state == State::VersionMismatch;
  serviceRowHost_.Visibility(registered ? Visibility::Visible
                                        : Visibility::Collapsed);
  // Disabled while EITHER elevated verb runs: two UAC prompts in flight is
  // exactly the confusion the one-click design exists to avoid.
  if (uninstallServiceButton_) uninstallServiceButton_.IsEnabled(!snap.busy);
}

void SettingsPage::BuildIdentitySection(Panel const& host) {
  Heading(host, Loc("post_quantum_identity"), hstring{});
  auto card = Card(host);
  TextBlock unused{nullptr};
  auto button = NavRow(card, Loc("provider_identities"), unused);
  button.Click([this](auto const&, auto const&) { ShowIdentitySheet(); });
  Supporting(card, Loc("post_quantum_identity_explanation"));
}

// The community half of ABOUT. The product-updates preference that used to open
// this card is a PREFERENCE and moved to General; what is left is the ways to
// reach the project and the protocol link, which is About material.
void SettingsPage::BuildStayInTouchSection(Panel const& host) {
  Heading(host, Loc("stay_in_touch"), hstring{});
  auto card = Card(host);

  // Both rows are the store's own markdown strings, rendered with the link
  // inline (SetMarkdownLinkText). That keeps the whole shipped sentence - there
  // is no plain-text variant of the DePIN Hub line - and needs no extra "Open"
  // word beside it. Each sits in a pane row so it shares the left edge and the
  // hairline grid with everything above it.
  auto linkRow = [&card](std::wstring const& markdown) {
    TextBlock text;
    SetMarkdownLinkText(text, markdown, 13);
    text.TextWrapping(TextWrapping::Wrap);
    Border box;
    box.Padding(ThicknessHelper::FromLengths(urnw::kit::kPaneInset, 8, urnw::kit::kPaneInset, 8));
    box.BorderBrush(colors::BorderBrush());
    box.BorderThickness(ThicknessHelper::FromLengths(0, 0, 0, 1));
    box.Child(text);
    card.Children().Append(box);
  };
  // The Discord invite is unreachable in some regions, so the support address
  // is offered beside it (support::kStayInTouchLinks).
  for (const auto link : support::kStayInTouchLinks) {
    switch (link) {
      case support::StayInTouchLink::Discord:
        linkRow(Localized("join_the_community_on_discord_https_discord_com"));
        break;
      case support::StayInTouchLink::SupportEmail:
        linkRow(support::SupportEmailMarkdown(Localized("email_support_at")));
        break;
      case support::StayInTouchLink::DePinHub:
        linkRow(Localized("verified_project_on_depin_hub_https_depinhub_io"));
        break;
    }
  }

  // The protocol link, which used to hang off the very bottom of the page under
  // everything else with nothing holding it there.
  HyperlinkButton protocol;
  protocol.Content(winrt::box_value(Loc("uses_ur_protocol")));
  protocol.NavigateUri(winrt::Windows::Foundation::Uri(L"https://ur.xyz"));
  protocol.FontSize(14);
  protocol.Padding(ThicknessHelper::FromLengths(0, 0, 0, 0));
  protocol.VerticalAlignment(VerticalAlignment::Center);
  auto protocolRow = kit::MakePaneRow(40);
  protocolRow.Child(protocol);
  card.Children().Append(protocolRow);
}

// REACHING A HUMAN. The feedback form is one-way; this is the other way, and
// support@ur.io and the Discord invite were already in the store
// (if_the_problem_persists_contact_us_at_support_ur) with no call site
// anywhere in the client. Built TWICE (BuildSections): into Support's pane B
// without a group header - the 40px pane header strip above already carries
// the word, and repeating it read as a stutter on Settings' device pane - and
// into the inline narrow-width host WITH one, because there is no pane header
// naming the section there.
void SettingsPage::BuildSupportContactSection(Panel const& host, bool withGroupHeader) {
  if (withGroupHeader) {
    host.Children().Append(kit::MakePaneGroupHeader(Loc("support")).root);
  }

  // The contact prose, exactly as BuildStayInTouchSection's linkRow: the
  // store's own markdown string rendered with the links inline
  // (SetMarkdownLinkText), so the whole shipped sentence survives and both
  // links are real Hyperlinks in the tab order, in a hairline-bottom row at
  // the pane's 12px inset.
  TextBlock text;
  SetMarkdownLinkText(text, Localized("if_the_problem_persists_contact_us_at_support_ur"), 13);
  text.TextWrapping(TextWrapping::Wrap);
  Border box;
  box.Padding(ThicknessHelper::FromLengths(urnw::kit::kPaneInset, 8, urnw::kit::kPaneInset, 8));
  box.BorderBrush(colors::BorderBrush());
  box.BorderThickness(ThicknessHelper::FromLengths(0, 0, 0, 1));
  box.Child(text);
  host.Children().Append(box);

  // The protocol link as a whole-row chevron button: in pane mode NavRow
  // emits the 44px chevron row, which is what a tappable row is everywhere
  // else in the shell. The URL is the one the card model's HyperlinkButton
  // already navigated to.
  TextBlock unused{nullptr};
  auto row = rows::NavRow(host, Loc("learn_more_protocol_page"), unused);
  row.Click([this](auto const&, auto const&) { OpenProtocolPage(); });
}

void SettingsPage::BuildSubscriptionSection(Panel const& host) {
  auto card = Card(host);
  // The free trial's line (SubscriptionState.h): while the network is in a
  // store's free trial, when it ends and what the store charges then, or that
  // it won't renew. One line in the sdk's words, in a status row that hides
  // while the line is empty (ApplySubscriptionState).
  trialStatusText_ = TextBlock();
  trialStatusText_.FontSize(14);
  trialStatusText_.TextWrapping(TextWrapping::Wrap);
  trialStatusText_.Foreground(colors::MutedBrush());
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
      trialStatusText_, L"acceptance.account.trial-status");
  rows::StatusLine(card, trialStatusText_);

  // The payment failed notice (SubscriptionState.h): a Stripe payment did not
  // go through, a renewal or a free trial's first charge, and Stripe is still
  // retrying it. An in-app notice, never a system notification, in the crypto
  // term notice's shape (CryptoAccountRows): a warning bar the user cannot
  // close, with its actions. Above Manage Subscription, and independent of it:
  // the sdk's state is the notice's only rule, whatever the plan and its store
  // say.
  pastDueNotice_ = InfoBar();
  pastDueNotice_.Severity(InfoBarSeverity::Warning);
  pastDueNotice_.IsClosable(false);
  pastDueNotice_.IsOpen(false);
  pastDueNotice_.Margin(ThicknessHelper::FromLengths(urnw::kit::kPaneInset, 8, urnw::kit::kPaneInset, 8));
  pastDueNotice_.Message(Loc("payment_past_due_notice"));
  // The actions in one row, in substate::PaymentFailedActionsFor's order, so
  // the primary leads: Retry payment while the failing invoice's page is on
  // file, Update payment method, and Pay with crypto while the sdk offers it.
  // ApplyPaymentFailedActions shows the ones the state has; a button never
  // moves, so none ever has two parents.
  pastDueActions_ = StackPanel();
  pastDueActions_.Orientation(winrt::Microsoft::UI::Xaml::Controls::Orientation::Horizontal);
  pastDueActions_.Spacing(8);
  pastDueRetry_ = Button();
  pastDueRetry_.Content(winrt::box_value(Loc("payment_failed_retry")));
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
      pastDueRetry_, L"acceptance.account.payment-failed-retry");
  pastDueRetry_.Click([this](auto const&, auto const&) { OpenRetryPayment(pastDueRetryUrl_); });
  pastDueRetry_.Visibility(Visibility::Collapsed);
  pastDueActions_.Children().Append(pastDueRetry_);
  pastDueUpdate_ = Button();
  pastDueUpdate_.Content(winrt::box_value(Loc("payment_past_due_update_payment")));
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
      pastDueUpdate_, L"acceptance.account.payment-past-due-update");
  pastDueUpdate_.Click([this](auto const&, auto const&) { OpenUpdatePayment(); });
  pastDueActions_.Children().Append(pastDueUpdate_);
  pastDueCrypto_ = Button();
  pastDueCrypto_.Content(winrt::box_value(Loc("payment_failed_pay_with_crypto")));
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
      pastDueCrypto_, L"acceptance.account.payment-failed-crypto");
  pastDueCrypto_.Click([this](auto const&, auto const&) { w_.ShowCryptoPayment(); });
  pastDueCrypto_.Visibility(Visibility::Collapsed);
  pastDueActions_.Children().Append(pastDueCrypto_);
  pastDueNotice_.Content(pastDueActions_);
  // hidden until the sdk's state has the notice (ApplySubscriptionState)
  pastDueNotice_.Visibility(Visibility::Collapsed);
  card.Children().Append(pastDueNotice_);

  // The other-plan notice (SubscriptionState.h): a crypto payment was credited
  // beside another plan. In the same place and shape: once we turned that
  // plan's renewal off, a bar the user can close; while it still renews, a
  // warning the user cannot, with Cancel the other plan (ApplyOtherPlan).
  otherPlanNotice_ = InfoBar();
  otherPlanNotice_.IsOpen(false);
  otherPlanNotice_.Margin(ThicknessHelper::FromLengths(urnw::kit::kPaneInset, 8, urnw::kit::kPaneInset, 8));
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
      otherPlanNotice_, L"acceptance.account.other-plan");
  // Closed by the user (its close button, not ApplyOtherPlan's own closes): the
  // sdk keeps it closed; its state then comes without the notice.
  otherPlanNotice_.Closed([](InfoBar const&, InfoBarClosedEventArgs const& args) {
    if (args.Reason() != InfoBarCloseReason::CloseButton) return;
    Balance().CloseOtherPlanNotice();
  });
  otherPlanCancel_ = Button();
  otherPlanCancel_.Content(winrt::box_value(Loc("other_plan_cancel")));
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
      otherPlanCancel_, L"acceptance.account.other-plan-cancel");
  otherPlanCancel_.Click([this](auto const&, auto const&) { OpenOtherPlan(); });
  otherPlanCancel_.Visibility(Visibility::Collapsed);
  otherPlanNotice_.Content(otherPlanCancel_);
  otherPlanNotice_.Visibility(Visibility::Collapsed);
  card.Children().Append(otherPlanNotice_);

  // Opens the Stripe customer portal in the browser; there is nothing to show
  // beside the label, so the whole row is the affordance.
  TextBlock unused{nullptr};
  manageSubscription_ = NavRow(card, Loc("site_app_manage_subscription"), unused);
  manageSubscription_.Click([this](auto const&, auto const&) { OpenCustomerPortal(); });
  // hidden until the balance shows a Stripe subscription (ApplySubscriptionStore)
  manageSubscription_.Visibility(Visibility::Collapsed);
}

void SettingsPage::ApplySubscriptionStore(std::string const& storeFamily) {
  if (!manageSubscription_) return;
  manageSubscription_.Visibility(urnw::ShowsManageSubscription(storeFamily) ? Visibility::Visible
                                                                            : Visibility::Collapsed);
}

void SettingsPage::ApplySubscriptionState(substate::SubscriptionStateView const& state) {
  // the free trial's line; its row hides while it is empty (rows::StatusLine)
  if (trialStatusText_) {
    trialStatusText_.Text(state.trial ? hstring{substate::TrialStatusText(*state.trial)} : hstring{});
  }
  ApplyOtherPlan(state.otherPlan);
  if (!pastDueNotice_) return;
  const bool notice = state.paymentFailed.has_value();
  if (notice) {
    // the sdk's words: a renewal's, or a free trial's first charge's
    pastDueNotice_.Message(Loc(state.paymentFailed->messageKey));
    ApplyPaymentFailedActions(*state.paymentFailed);
  }
  pastDueNotice_.IsOpen(notice);
  pastDueNotice_.Visibility(notice ? Visibility::Visible : Visibility::Collapsed);
}

void SettingsPage::ApplyOtherPlan(std::optional<substate::OtherPlanView> const& notice) {
  otherPlan_ = notice;
  if (!otherPlanNotice_) return;
  if (notice) {
    otherPlanNotice_.Message(Loc(notice->messageKey));
    otherPlanNotice_.Severity(notice->renewalOff ? InfoBarSeverity::Informational
                                                 : InfoBarSeverity::Warning);
    otherPlanNotice_.IsClosable(notice->renewalOff);
    otherPlanCancel_.Visibility(notice->cancelUrl.empty() ? Visibility::Collapsed : Visibility::Visible);
  }
  otherPlanNotice_.IsOpen(notice.has_value());
  otherPlanNotice_.Visibility(notice ? Visibility::Visible : Visibility::Collapsed);
}

void SettingsPage::ApplyPaymentFailedActions(substate::PaymentFailedView const& notice) {
  pastDueRetryUrl_ = notice.retryUrl;
  bool retry = false;
  bool update = false;
  bool crypto = false;
  for (const substate::PaymentFailedAction action : substate::PaymentFailedActionsFor(notice)) {
    switch (action) {
      case substate::PaymentFailedAction::Retry:
        retry = true;
        break;
      case substate::PaymentFailedAction::UpdatePayment:
        update = true;
        break;
      case substate::PaymentFailedAction::PayWithCrypto:
        crypto = true;
        break;
    }
  }
  pastDueRetry_.Visibility(retry ? Visibility::Visible : Visibility::Collapsed);
  pastDueUpdate_.Visibility(update ? Visibility::Visible : Visibility::Collapsed);
  pastDueCrypto_.Visibility(crypto ? Visibility::Visible : Visibility::Collapsed);
}

void SettingsPage::BuildVersionSection(Panel const& host) {
  // No group header: the pane header strip above already carries this word, and
  // a 28px strip repeating it read as a stutter - the same reason the
  // leaderboard has no panel heading under its destination title.
  auto card = Card(host);
  versionValue_ = CopyVersionRow(card);
  // The build's own stamp (Common/Version.h), distinct from the SDK row above:
  // release tags, the update banner and the VERSIONINFO resource all speak this
  // exact string, so About must show it verbatim. "0.0.0-dev" outside CI is the
  // correct answer, not a bug. Applied here, not in LoadSettings — it is a
  // compile-time constant and needs no round trip. Tapping it opens the release
  // note the app bundles (BuildAppVersionRow).
  BuildAppVersionRow(card);

  // THE UPDATE STATE, next to the version it describes (beta spec §5). The
  // auto-check toggle lives on the General pane; what this pane had no surface
  // for is what that toggle produces — whether THIS build is current. Home's
  // banner only appears when there is something to install, so "am I up to
  // date?" had no answer anywhere in Settings. The value row always leads
  // with the running build (version::kString, the same stamp the row above
  // shows) and appends the last check's outcome; ApplyUpdateCheck is the one
  // writer. The action row's click is the developer screen's own trigger —
  // CheckNow coalesces with a queued or running check, so the button needs no
  // gating. State words go through upd_ ids like the toggle's: the store
  // carries none of the updater's wording (PageContext.h documents the
  // prefix); "Update" and "Check for updates" ARE store keys and come through
  // Loc.
  updateStateValue_ = ValueRow(card, Loc("update"));
  auto checkNow = ButtonRow(
      card, Loc("dev_check_updates"),
      Adv("upd_manual_note",
          L"Runs the release check now; the outcome lands on the row above."),
      Adv("upd_check_now", L"Check now"));
  checkNow.Click([](auto const&, auto const&) { urnw::pages::Updates().CheckNow(); });
  // Replay the standing state into the row just built: these sections build on
  // the first ApplyStrings, and the outcome of the launch check (or a manual
  // check fired before this destination was ever opened) must not be lost to
  // having arrived early. Same bind-then-replay shape as the window's.
  ApplyUpdateCheck(urnw::pages::Updates().Current());
}

// The version row a report of a problem can be copied from: Copy beside the
// value, as the client id row has, and it copies the value the row shows. The
// App version row below it opens the release note with its press.
TextBlock SettingsPage::CopyVersionRow(Panel const& card) {
  Button copy{nullptr};
  TextBlock value = ValueActionRow(card, Loc("version_info"), Loc("copy"), copy);
  copy.Click([this, value](auto const&, auto const&) {
    CopyToClipboard(winrt::to_string(value.Text()));
    snackbar_.Show(Loc("copied"), InfoBarSeverity::Success);
  });
  return value;
}

// THE APP VERSION opens the release note the app bundles, as tapping the
// version in Account does on the other apps: a whole-row button in pane mode
// (NavRow), the stamp as its value. Without a note (ReleaseNotesSheet::Bundled:
// the file is missing or is not the note's shape) it stays the plain value row
// it was, because a row that opens an empty sheet is worse than one that opens
// nothing.
void SettingsPage::BuildAppVersionRow(Panel const& card) {
  const hstring label = Missing("app_version", L"App version");
  if (!urnw::ReleaseNotesSheet::Bundled()) {
    ApplyValue(ValueRow(card, label), urnw::version::kString);
    return;
  }
  TextBlock value{nullptr};
  auto row = NavRow(card, label, value);
  ApplyValue(value, urnw::version::kString);
  // The row's name is its label, and a pane row keeps its value out of the
  // automation tree (kit::MakePaneTwoLineRowButton), so the stamp the plain row
  // let a screen reader read is the row's description, and where the row leads
  // is its help text: release_notes, the store's hint for this row.
  Automation::AutomationProperties::SetFullDescription(row, value.Text());
  Automation::AutomationProperties::SetHelpText(row, Loc("release_notes"));
  row.Click([this](auto const&, auto const&) { ShowReleaseNotesSheet(); });
}

// ---- the update checker (beta spec §5) --------------------------------------

void SettingsPage::ApplyUpdateCheck(UpdateChecker::Snapshot const& snap) {
  using Outcome = UpdateChecker::CheckOutcome;
  if (!updateStateValue_) return;  // the section is not built yet
  // The value ALWAYS leads with the running build — the row is where the build
  // identifies itself — and appends the last check's outcome. Version strings
  // are DATA (release grammar), so composing them around the Adv() state
  // words hides no literal from the store. The state words stay short:
  // ValueRow ellipsizes its value at 260px (SettingsSheets.cpp), and the
  // developer screen's report line carries the long-form version of the same
  // outcome, newest-release tag included.
  std::wstring text = urnw::Widen(urnw::version::kString);
  switch (snap.lastCheck) {
    case Outcome::NeverRan:
      text += L" — " + AdvW("upd_state_not_checked", L"not checked yet");
      break;
    case Outcome::InFlight:
      text += L" — " + AdvW("upd_state_checking", L"checking…");
      break;
    case Outcome::NoUpdate:
      text += L" — " + AdvW("upd_state_current", L"up to date");
      break;
    case Outcome::UpdateFound:
      text += L" — " + AdvW("upd_state_available", L"update available:") + L" v" +
              snap.newestVersion;
      break;
    case Outcome::DevBuild:
      text += L" — " + AdvW("upd_state_dev_build", L"dev build, never self-updates");
      break;
    default:  // Failed
      text += L" — " + AdvW("upd_state_failed", L"check failed");
      break;
  }
  updateStateValue_.Text(hstring{text});
  // ...and the fold-gated copy (BuildVersionFoldSection): one snapshot, both
  // rows, so the two can never disagree about the last check's outcome.
  if (updateStateValueFold_) updateStateValueFold_.Text(hstring{text});
}

// LICENSES: the open source software and data attributions the app ships
// (LicensesPage), opened in Settings' place. The row belongs to About, under
// the version rows - what the app is, then what it is built from.
//
// About is also the first pane to fold (MainWindow::ApplyBreakpoint, < 1400dip),
// and some of these licenses REQUIRE their attribution to be reachable in the
// product (GeoLite2's MaxMind notice), so a second copy of the row waits at the
// foot of General under an About strip of its own. Exactly one of the two is
// visible at any width: ApplyAboutPaneVisible switches them.
void SettingsPage::BuildLicensesRows(Panel const& about, Panel const& general) {
  auto row = [this](Panel const& card) {
    TextBlock unused{nullptr};
    auto button = NavRow(card, Loc("licenses"), unused);
    button.Click([this](auto const&, auto const&) { w_.OpenLicenses(); });
  };
  licensesAboutRow_ = StackPanel();
  about.Children().Append(licensesAboutRow_);
  row(Card(licensesAboutRow_));

  licensesGeneralRow_ = StackPanel();
  general.Children().Append(licensesGeneralRow_);
  Heading(licensesGeneralRow_, Missing("about", L"About"), hstring{});
  row(Card(licensesGeneralRow_));

  ApplyAboutPaneVisible(aboutPaneVisible_);
}

void SettingsPage::ApplyAboutPaneVisible(bool visible) {
  aboutPaneVisible_ = visible;
  // The version rows' fold copy shares this gate: About visible means the
  // primary rows are on screen, About folded means the copy takes over.
  if (versionFoldHost_) {
    versionFoldHost_.Visibility(visible ? Visibility::Collapsed : Visibility::Visible);
  }
  if (!licensesAboutRow_) return;  // the sections are not built yet
  licensesAboutRow_.Visibility(visible ? Visibility::Visible : Visibility::Collapsed);
  licensesGeneralRow_.Visibility(visible ? Visibility::Collapsed : Visibility::Visible);
}

void SettingsPage::BuildDangerSection() {
  auto host = w_.AccountDangerHost();
  // WHOLE-ROW affordances, not a label with a button beside it repeating the
  // same word. Both rows previously read "Sign out [Sign out]".
  TextBlock unused{nullptr};
  auto signOut = NavRow(host, kit::MakeRowGlyph(kSignOutGlyph), Loc("sign_out"), unused);
  signOut.Click([this](auto const& sender, auto const& args) { OnSignOut(sender, args); });
  signOutRow_ = signOut;
  signOutRow_.IsEnabled(!signingOut_);

  // NOT red here. The spec is explicit that a destructive command must not be a
  // bright red control sitting in a default row, and that red belongs to the
  // confirmation context - which for this one is DeleteAccountSheet, where the
  // user types the network name back before the button is enabled at all.
  TextBlock unusedDelete{nullptr};
  deleteAccountButton_ =
      NavRow(host, kit::MakeRowGlyph(kDeleteAccountGlyph), Loc("delete_account_2"), unusedDelete);
  deleteAccountButton_.Click([this](auto const&, auto const&) { ShowDeleteAccountSheet(); });
}

// ---- loads -----------------------------------------------------------------

void SettingsPage::ResetForSignOut() {
  // Identity first: every one of these describes the account that just left.
  // networkName_ is the dangerous one - it is what the delete gate compares
  // against, and networkDelete acts on whatever JWT is current.
  clientId_.clear();
  networkName_.clear();
  deviceName_.clear();
  authTypes_.clear();
  emailSignIn_.clear();
  preferencesLoaded_ = false;

  // Then the visible state, so nothing on screen still claims to describe it.
  ApplyFieldState(clientIdValue_, FieldState::NoSession);
  ApplyFieldState(referralNetworkValue_, FieldState::NoSession);
  ApplyFieldState(deviceNameValue_, FieldState::NoSession);
  ApplyFieldState(deviceSpecValue_, FieldState::NoSession);
  RenderAuthMethods(FieldState::NoSession);
  clientIdCopy_.IsEnabled(false);
  applyingPreference_ = true;
  productUpdates_.IsOn(false);
  applyingPreference_ = false;
  productUpdates_.IsEnabled(false);
  ApplyFieldState(productUpdatesState_, FieldState::NoSession);
  // The product-updates email row: an answer still out is the departed
  // account's and is dropped, and its address leaves the field.
  ++productUpdatesGeneration_;
  productUpdatesChanging_ = false;
  productUpdatesUnconfirmed_.reset();
  productUpdatesView_ = urnet::ProductUpdatesView{};
  productUpdatesEmailShown_ = hstring{};
  EndProductUpdatesPromptVisit();
  if (productUpdatesEmailBlock_) {
    productUpdatesEmail_.Text(hstring{});
    productUpdatesStatus_.Text(hstring{});
    productUpdatesStatus_.Visibility(Visibility::Collapsed);
    productUpdatesResend_.Visibility(Visibility::Collapsed);
    ShowProductUpdatesError(hstring{});
    productUpdatesEmailBlock_.Visibility(Visibility::Collapsed);
  }
  Automation::AutomationProperties::SetFullDescription(productUpdates_, hstring{});
  // The earnings email row goes with the account: signed out, it is not drawn.
  ApplyEarningsEmail();
  // The hotspot proxy's credentials and devices belong to the space that just
  // left. The session's end pushes no session as well; this does not wait for
  // it.
  ApplyProxyDevices(std::nullopt);
}

void SettingsPage::LoadSettings() {
  ApplyLocalDeviceState();
  if (!Sdk().IsLoggedIn()) {
    // No token: nothing here can be fetched, and every field says so rather
    // than sitting on a dash or a spinner that will never resolve. This is the
    // state --preview-ui shows, and the state the owner sees before a login
    // exists on this box.
    ApplyFieldState(referralNetworkValue_, FieldState::NoSession);
    ApplyFieldState(deviceNameValue_, FieldState::NoSession);
    ApplyFieldState(deviceSpecValue_, FieldState::NoSession);
    RenderAuthMethods(FieldState::NoSession);
    productUpdates_.IsEnabled(false);
    ApplyFieldState(productUpdatesState_, FieldState::NoSession);
    ApplyEarningsEmail();
    return;
  }
  LoadNetworkUser();
  LoadDeviceInfo();
  LoadReferral();
  // a refusal answered a change of an earlier visit: this read is the row now
  ShowProductUpdatesError(hstring{});
  LoadPreferences();
  // and the earnings email row beside it, whose read clears its failed line
  Sdk().RefreshEarningsEmail();
}

void SettingsPage::ApplyLocalDeviceState() {
  // The client id is the device's, so it needs a session; the kill switch is
  // NOT - it is persisted in the app LocalState and readable with the tunnel
  // down (SdkHost::CurrentKillSwitch).
  clientId_.clear();
  if (Sdk().hasDevice()) {
    try {
      clientId_ = Sdk().device().getClientId();
    } catch (const std::exception& e) {
      LogWarn("settings: client id read failed: {}", e.what());
    }
  }
  // The client id comes off the DEVICE, so a signed-in user with no service
  // running has no id - and telling them to log in would be a lie.
  if (clientId_.empty()) {
    ApplyFieldState(clientIdValue_,
                    Sdk().IsLoggedIn() ? FieldState::NoDevice : FieldState::NoSession);
  } else {
    ApplyFieldState(clientIdValue_, FieldState::Loaded, winrt::to_hstring(clientId_));
  }
  clientIdCopy_.IsEnabled(!clientId_.empty());

  applyingKillSwitch_ = true;
  // as stored, which the device is restored from: no device read on this
  // thread (SdkHost::StoredKillSwitch)
  killSwitch_.IsOn(Sdk().StoredKillSwitch());
  applyingKillSwitch_ = false;
  ApplyLaunchAtStartup();
  ApplyConnectionReminders();
}

void SettingsPage::ApplyLaunchAtStartup() {
  if (!launchAtStartup_) return;  // the section is not built yet
  applyingLaunchAtStartup_ = true;
  launchAtStartup_.IsOn(urnw::LaunchAtStartupEnabled());
  applyingLaunchAtStartup_ = false;
}

void SettingsPage::ApplyConnectOnLaunch() {
  if (!connectOnLaunch_) return;  // the section is not built yet
  applyingConnectOnLaunch_ = true;
  connectOnLaunch_.IsOn(urnw::pages::ConnectsOnLaunch());
  applyingConnectOnLaunch_ = false;
}

void SettingsPage::TurnOnAutoConnect() {
  const bool launches = urnw::SetLaunchAtStartup(true);
  urnw::pages::SetConnectsOnLaunch(true);
  ApplyLaunchAtStartup();
  ApplyConnectOnLaunch();
  if (!launches) snackbar_.Show(Loc("something_went_wrong"), InfoBarSeverity::Error);
}

void SettingsPage::ApplyConnectionReminders() {
  if (!connectionReminders_) return;  // the section is not built yet
  applyingConnectionReminders_ = true;
  connectionReminders_.IsOn(urnw::pages::ConnectionRemindersEnabled());
  applyingConnectionReminders_ = false;
}

void SettingsPage::OnConnectionRemindersToggled() {
  if (applyingConnectionReminders_) return;  // the read wrote it; do not echo it back
  urnw::pages::SetConnectionRemindersEnabled(connectionReminders_.IsOn());
}

void SettingsPage::LoadNetworkUser() {
  if (!Sdk().IsLoggedIn()) {
    RenderAuthMethods(FieldState::NoSession);
    return;
  }
  RenderAuthMethods(FieldState::Loading);
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().api().getNetworkUser([queue, weak](std::optional<urnet::GetNetworkUserResult> result,
                                           std::optional<std::string> err) {
    // A failure here used to leave "Loading..." on screen for the life of the
    // process, which is indistinguishable from a slow network and is the exact
    // shape of bug this project keeps paying for. It now terminates, visibly.
    std::string error;
    if (result && result->error) error = result->error->message;
    else if (err) error = *err;
    const bool failed = !error.empty() || !result || !result->network_user;
    std::vector<std::string> methods;
    std::string networkName;
    std::string emailSignIn;
    if (!failed) {
      methods = ParseAuthMethods(*result->network_user);
      networkName = result->network_user->network_name;
      // the address an email change replaces (the sdk's NetworkUser.EmailSignIn);
      // a throw must not leave the sdk's callback
      try {
        emailSignIn = urnet::networkUserEmailSignIn(result->network_user);
      } catch (const std::exception& e) {
        LogWarn("settings: the email sign-in could not be read: {}", e.what());
      }
    }
    if (failed) LogWarn("settings: getNetworkUser failed: {}", error);
    queue.TryEnqueue([weak, failed, methods = std::move(methods), networkName,
                      emailSignIn]() mutable {
      auto self = weak.get();
      if (!self) return;
      auto& page = self->settings();
      // a remove whose call failed: said only when the list doesn't show it
      // gone (SignInMethodChange.h)
      if (auto unconfirmed = std::exchange(page.unconfirmedRemove_, std::nullopt)) {
        const bool listed =
            std::find(methods.begin(), methods.end(), *unconfirmed) != methods.end();
        const signinmethod::Words words =
            signinmethod::WordsAfterReread(signinmethod::Change::Remove, !failed, listed);
        if (words.key) page.settingsSnackbar().Show(Loc(words.key), InfoBarSeverity::Warning);
      }
      if (failed) {
        page.authTypes_.clear();
        page.emailSignIn_.clear();
        page.RenderAuthMethods(FieldState::Failed);
        return;
      }
      page.authTypes_ = std::move(methods);
      page.networkName_ = networkName;
      page.emailSignIn_ = emailSignIn;
      page.RenderAuthMethods(page.authTypes_.empty() ? FieldState::Empty : FieldState::Loaded);
    });
  });
}

void SettingsPage::LoadDeviceInfo() {
  // apple SettingsViewModel.fetchDeviceInfo: find THIS client in the network's
  // client list and read its name and spec off it. Without a client id there is
  // nothing to match on, and that is a session problem, not an empty result.
  if (clientId_.empty()) {
    // Same distinction: with a session but no device there is no client id to
    // match this machine against in the network's client list.
    const FieldState state =
        Sdk().IsLoggedIn() ? FieldState::NoDevice : FieldState::NoSession;
    ApplyFieldState(deviceNameValue_, state);
    ApplyFieldState(deviceSpecValue_, state);
    return;
  }
  ApplyFieldState(deviceNameValue_, FieldState::Loading);
  ApplyFieldState(deviceSpecValue_, FieldState::Loading);
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  const std::string clientId = clientId_;
  Sdk().api().getNetworkClients([queue, weak, clientId](
                                    std::optional<urnet::NetworkClientsResult> result,
                                    std::optional<std::string> err) {
    const bool failed = !result || err.has_value();
    if (failed) LogWarn("settings: getNetworkClients failed: {}", err ? *err : std::string());
    std::string name, spec;
    bool found = false;
    if (result && result->clients) {
      for (auto const& info : *result->clients) {
        if (!info.client_id || *info.client_id != clientId) continue;
        name = info.device_name.empty() ? info.description : info.device_name;
        spec = info.device_spec;
        found = true;
        break;
      }
    }
    if (!failed && !found) {
      // The call worked and this client is not in its own network's list. That
      // is not "empty" - it means something is wrong - so say so and log it.
      LogWarn("settings: client {} is not in the network client list", clientId);
    }
    queue.TryEnqueue([weak, failed, found, name, spec] {
      auto self = weak.get();
      if (!self) return;
      auto& page = self->settings();
      if (failed || !found) {
        ApplyFieldState(page.deviceNameValue_, FieldState::Failed);
        ApplyFieldState(page.deviceSpecValue_, FieldState::Failed);
        return;
      }
      page.deviceName_ = name;
      ApplyValue(page.deviceNameValue_, name);
      ApplyValue(page.deviceSpecValue_, spec);
    });
  });
}

void SettingsPage::LoadReferral() {
  // the referral network is the sdk's (ReferralCodeViewController, which the
  // balance store holds): a lookup now, drawn as its snapshot lands (OnReferral)
  if (Sdk().IsLoggedIn()) Balance().RefreshReferralNetwork();
  ApplyReferralNetwork();
}

void SettingsPage::OnReferral() {
  ApplyReferralNetwork();
  if (referralSheet_) referralSheet_->OnReferral();
}

void SettingsPage::ApplyReferralNetwork() {
  if (!Sdk().IsLoggedIn()) {
    ApplyFieldState(referralNetworkValue_, FieldState::NoSession);
    return;
  }
  const std::optional<urnet::ReferralSnapshot> referral = Balance().Referral();
  const std::string state = referral ? referral->referral_network_state : std::string();
  if (state == urnet::ReferralNetworkStateLinked) {
    ApplyValue(referralNetworkValue_, referral->referral_network_name);
  } else if (state == urnet::ReferralNetworkStateNone) {
    ApplyValue(referralNetworkValue_, std::string());  // "None", which is the real answer
  } else if (state == urnet::ReferralNetworkStateFailed) {
    // the lookup did not answer: never "None"
    ApplyFieldState(referralNetworkValue_, FieldState::Failed);
  } else {
    ApplyFieldState(referralNetworkValue_, FieldState::Loading);
  }
}

void SettingsPage::LoadPreferences() {
  // A change of the email row is out: its answer carries the row, and a read
  // answered meanwhile could show the state from before it.
  if (productUpdatesChanging_) return;
  ApplyFieldState(productUpdatesState_, FieldState::Loading);
  const uint64_t generation = ++productUpdatesGeneration_;
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().api().accountPreferencesGet(
      [queue, weak, generation](std::optional<urnet::AccountPreferencesGetResult> result,
                                std::optional<std::string> err) {
        const bool failed = !result || err.has_value();
        if (failed) {
          // The toggle stays disabled, which is honest - we do not know what
          // the server holds, so offering to change it would be a guess - but
          // it now SAYS that rather than looking like it is still loading.
          LogWarn("settings: accountPreferencesGet failed: {}", err ? *err : std::string());
          queue.TryEnqueue([weak, generation] {
            auto self = weak.get();
            if (!self) return;
            auto& page = self->settings();
            if (generation != page.productUpdatesGeneration_) return;
            ApplyFieldState(page.productUpdatesState_, FieldState::Failed);
            page.SettleUnconfirmedProductUpdates(std::nullopt);
            if (page.revealProductUpdates_) page.RevealProductUpdates();
          });
          return;
        }
        // The sdk's row for the answer: the plain tick, or for a network with
        // no email login the tick with its address. An answer the sdk cannot
        // read shows the plain tick it always was.
        std::optional<urnet::ProductUpdatesView> view;
        try {
          view = urnet::newProductUpdatesView(result);
        } catch (const std::exception& e) {
          LogWarn("settings: the product updates row did not read: {}", e.what());
        }
        if (!view) {
          view = urnet::ProductUpdatesView{};
          view->Checked = result->product_updates && *result->product_updates;
        }
        queue.TryEnqueue([weak, generation, view = *view] {
          auto self = weak.get();
          if (!self) return;
          auto& page = self->settings();
          // a newer read, a change or a sign-out since: the answer is stale
          if (generation != page.productUpdatesGeneration_) return;
          page.ApplyProductUpdatesView(view);
          page.SettleUnconfirmedProductUpdates(view.Checked);
          page.productUpdatesState_.Text(L"");  // the toggle itself is the state now
          if (page.revealProductUpdates_) page.RevealProductUpdates();
        });
      });
}

void SettingsPage::RenderAuthMethods(rows::FieldState state) {
  // The panel is on Account's pane (BuildSecuritySection), so these are pane
  // rows whenever this runs. A load renders long after the build put the mode
  // back, and the loaded methods used to come out as card rows there: no fixed
  // height, no hairline, a red Remove, and now no leading mark.
  const PaneModeScope paneMode;
  authMethodsPanel_.Children().Clear();
  if (state != FieldState::Loaded || authTypes_.empty()) {
    // Loading / NoSession / Empty / Failed all get a line that SAYS which one
    // it is. Before this, every one of them rendered "Loading..." forever.
    TextBlock note;
    note.FontSize(12);
    note.TextWrapping(TextWrapping::Wrap);
    ApplyFieldState(note, state == FieldState::Loaded ? FieldState::Empty : state);
    // In a pane the state line has to sit on the pane's grid like everything
    // else: bare, it read as a caption floating above the row below it, with
    // neither the 12px inset nor the hairline the rows around it carry.
    Border box;
    box.Padding(ThicknessHelper::FromLengths(urnw::kit::kPaneInset, 8, urnw::kit::kPaneInset, 8));
    box.BorderBrush(colors::BorderBrush());
    box.BorderThickness(ThicknessHelper::FromLengths(0, 0, 0, 1));
    box.Child(note);
    authMethodsPanel_.Children().Append(box);
    return;
  }
  for (auto const& authType : authTypes_) {
    Button remove;
    remove.Content(winrt::box_value(Loc("remove")));
    // NOT red. The spec is explicit that Remove must not be a bright red control
    // in every default row, and that red belongs to the destructive confirmation
    // context - which for this one is ConfirmRemoveAuth's dialog, where removing
    // the only sign-in method is spelled out.
    //
    // A modal confirm, as apple's SettingsView does it - NOT the two-click arm
    // this used to be. That arm had three faults at once: a double-click armed
    // and committed in a single gesture, it never disarmed, and it offered no
    // way to back out once armed. Removing your only sign-in method locks you
    // out of the network permanently, so the confirmation has to be a distinct
    // deliberate act with an explicit Cancel.
    remove.Click([this, authType](auto const&, auto const&) { ConfirmRemoveAuth(authType); });
    // The email sign-in's verified change (EmailChangeSheet), beside Remove,
    // while the account has an email sign-in to change.
    FrameworkElement trailing = remove;
    if (authType == "email" && !emailSignIn_.empty()) {
      Button change;
      change.Content(winrt::box_value(Loc("email_change")));
      change.Click([this](auto const&, auto const&) { ShowEmailChangeSheet(); });
      StackPanel actions;
      actions.Orientation(Orientation::Horizontal);
      actions.Spacing(8);
      actions.Children().Append(change);
      actions.Children().Append(remove);
      trailing = actions;
    }
    Row(authMethodsPanel_, kit::MakeRowGlyph(kSignInMethodGlyph),
        winrt::to_hstring(AuthMethodLabel(authType)), hstring{}, trailing);
  }
}

// apple SettingsView's confirmationDialog: names the method, defaults to
// Cancel, and commits only on the destructive button.
winrt::fire_and_forget SettingsPage::ConfirmRemoveAuth(std::string authType) {
  if (w_.sheetOpen()) co_return;
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    auto dialog = rows::MakeSheet(self->Content().XamlRoot(), Loc("site_app_login_methods"));
    dialog.PrimaryButtonText(Loc("remove"));
    dialog.CloseButtonText(Loc("cancel"));
    dialog.DefaultButton(ContentDialogButton::Close);  // Enter must not remove
    // WHICH method is going. The auth type is server data, not a UI string.
    TextBlock body;
    body.Text(winrt::to_hstring(AuthMethodLabel(authType)));
    body.FontSize(14);
    body.TextWrapping(TextWrapping::Wrap);
    body.MinWidth(320);
    dialog.Content(body);
    if (co_await dialog.ShowAsync() == ContentDialogResult::Primary) {
      RemoveAuth(authType);
    }
  } catch (...) {
  }
  w_.SetSheetOpen(false);
}

// The uninstall confirmation, in ConfirmRemoveAuth's exact shape: defaults to
// Cancel, Enter must not uninstall, and the destructive word appears only on
// the button that commits. The body says the two things the click will cost —
// the app cannot connect afterwards, and Windows will ask for permission — so
// the UAC prompt that follows is expected rather than alarming.
winrt::fire_and_forget SettingsPage::ConfirmUninstallService() {
  if (w_.sheetOpen()) co_return;
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    auto dialog = rows::MakeSheet(self->Content().XamlRoot(),
                                  Adv("svc_service_label", L"VPN service"));
    dialog.PrimaryButtonText(Adv("svc_uninstall_action", L"Uninstall"));
    dialog.CloseButtonText(Loc("cancel"));
    dialog.DefaultButton(ContentDialogButton::Close);  // Enter must not remove
    TextBlock body;
    body.Text(Adv("svc_uninstall_confirm_windows",
                  L"This stops the URnetwork service and removes it from "
                  L"Windows. The app can't connect until it is set up again. "
                  L"Windows will ask for administrator permission."));
    body.FontSize(14);
    body.TextWrapping(TextWrapping::Wrap);
    body.MinWidth(320);
    dialog.Content(body);
    if (co_await dialog.ShowAsync() == ContentDialogResult::Primary) {
      self->BeginServiceUninstall();
    }
  } catch (...) {
  }
  w_.SetSheetOpen(false);
}

// ---- actions ---------------------------------------------------------------

winrt::fire_and_forget SettingsPage::ShowKillSwitchException() {
  if (w_.sheetOpen()) co_return;
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    auto dialog = rows::MakeSheet(
        self->Content().XamlRoot(),
        Adv("kill_switch_exception", L"Kill switch exception"));
    dialog.CloseButtonText(Loc("got_it"));
    dialog.DefaultButton(ContentDialogButton::Close);
    TextBlock body;
    // the tun captures ::/0 minus the local scopes (net::kTunCaptureV6), so
    // the only public-route exception is SMTP on port 25
    body.Text(Adv(
        "kill_switch_exception_smtp_detail",
        L"While the VPN is connected, IPv6 is routed through URnetwork like "
        L"IPv4. Outbound SMTP on TCP port 25 bypasses the VPN, even when the "
        L"kill switch is on, which may expose your local public IP to those "
        L"mail servers. SMTP on ports 465 and 587 stays in the VPN and must "
        L"establish TLS."));
    body.FontSize(14);
    body.TextWrapping(TextWrapping::Wrap);
    body.MinWidth(320);
    // the safety-rule exception depends on the kill switch, unlike the two
    // above: off, the traffic it names leaves from the local ip; on, all of
    // what the rules refuse is dropped
    TextBlock safetyRules;
    safetyRules.Text(Adv(
        "kill_switch_exception_unrecognized_encrypted",
        L"When the kill switch is off, some traffic that URnetwork safety rules "
        L"keep off the network, such as SSH, FTP and unrecognized encrypted "
        L"protocols, bypasses the VPN and uses your local public IP. Other traffic "
        L"these rules refuse is blocked while you're connected. With the kill "
        L"switch on, all of it is blocked."));
    safetyRules.FontSize(14);
    safetyRules.TextWrapping(TextWrapping::Wrap);
    safetyRules.MinWidth(320);
    StackPanel content;
    content.Spacing(12);
    content.Children().Append(body);
    content.Children().Append(safetyRules);
    dialog.Content(content);
    co_await dialog.ShowAsync();
  } catch (...) {
  }
  w_.SetSheetOpen(false);
}

void SettingsPage::OnKillSwitchToggled() {
  if (applyingKillSwitch_) return;  // the load wrote it; do not echo it back
  const bool wanted = killSwitch_.IsOn();
  // Read it BACK rather than trusting the write. The product-updates toggle
  // already reverts and says so on failure; this is the toggle where a wrong
  // state costs privacy rather than an email, so it gets the stronger check -
  // the value the SDK actually holds now, not the return code alone. The write
  // and the read-back run on SdkHost's write worker, off this thread, and the
  // answer comes back here.
  // Only the last write's answer is shown: an earlier one's is already
  // overtaken by the user's next tap.
  const uint64_t write = ++killSwitchWrites_;
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().SetKillSwitch(wanted, [queue, weak, wanted, write](bool applied, bool actual) {
    queue.TryEnqueue([weak, wanted, write, applied, actual] {
      auto self = weak.get();
      if (!self) return;
      auto& page = self->settings();
      if (write != page.killSwitchWrites_) return;
      // The value the write left, even when it applied: a load that ran while
      // the write was queued showed the value from before it.
      if (page.killSwitch_.IsOn() != actual) {
        page.applyingKillSwitch_ = true;
        page.killSwitch_.IsOn(actual);
        page.applyingKillSwitch_ = false;
      }
      if (applied && actual == wanted) return;
      LogWarn("settings: kill switch did not apply (wanted={} actual={})", wanted, actual);
      page.snackbar_.Show(Loc("something_went_wrong"), InfoBarSeverity::Error);
    });
  });
}

void SettingsPage::OnLaunchAtStartupToggled() {
  if (applyingLaunchAtStartup_) return;  // the read wrote it; do not echo it back
  const bool wanted = launchAtStartup_.IsOn();
  if (urnw::SetLaunchAtStartup(wanted)) return;
  // As macOS does when SMAppService refuses: back to what Windows actually has.
  ApplyLaunchAtStartup();
  snackbar_.Show(Loc("something_went_wrong"), InfoBarSeverity::Error);
}

void SettingsPage::OnProductUpdatesToggled() {
  if (applyingPreference_ || !preferencesLoaded_) return;
  // A network with no email login: the tick goes with an address.
  if (productUpdatesView_.ShowsEmail) {
    OnProductUpdatesEmailToggled(productUpdates_.IsOn());
    return;
  }
  // The plain tick, as it always was.
  const bool allow = productUpdates_.IsOn();
  productUpdates_.IsEnabled(false);

  urnet::AccountPreferencesSetArgs args;
  args.product_updates = allow;
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().api().accountPreferencesUpdate(
      args, [queue, weak, allow](std::optional<urnet::AccountPreferencesSetResult> result,
                                 std::optional<std::string> err) {
        // The plain tick's change is refused only by a transport failure, so a
        // result with no transport error is the whole success test. The
        // failure's kind is read here, on the sdk's thread, never its text.
        const bool ok = !err && result.has_value();
        const apierror::ApiFailure failure = apierror::FailureOf(err);
        const productupdates::TickAnswer answer = productupdates::TickAnswerFor(ok, failure.kind);
        queue.TryEnqueue([weak, ok, allow, answer] {
          auto self = weak.get();
          if (!self) return;
          auto& page = self->settings();
          page.productUpdates_.IsEnabled(true);
          if (ok) {
            page.productUpdatesView_.Checked = allow;
            return;
          }
          // The change may have taken effect (the sdk's kind, never "failed"):
          // the switch stays, the read shows what the server keeps, and the
          // snackbar says it couldn't confirm only if that isn't the change.
          if (answer.reread) {
            page.productUpdatesUnconfirmed_ = allow;
            page.LoadPreferences();
            return;
          }
          // Snap back to what the server still holds, and SAY WHY: a toggle
          // that silently returns to its old position reads as a broken
          // control rather than as a failed write.
          if (answer.snapBack) {
            page.applyingPreference_ = true;
            page.productUpdates_.IsOn(!allow);
            page.applyingPreference_ = false;
          }
          if (answer.lineKey) {
            page.settingsSnackbar().Show(Loc(answer.lineKey), InfoBarSeverity::Error);
          }
        });
      });
}

// ---- the product-updates email row -------------------------------------------
// The sdk holds every rule (sdk product_updates_email.go); these put its view
// on screen and send what the user chose (ProductUpdatesPresentation.h).

// The row for the sdk's view. A network that signs in with an email, and a
// server that predates the email opt-in, keep exactly the plain tick. By value:
// the row as it was is rebuilt from the member itself.
void SettingsPage::ApplyProductUpdatesView(urnet::ProductUpdatesView view) {
  if (!productUpdates_) return;  // the section is not built yet
  productUpdatesView_ = view;
  preferencesLoaded_ = true;
  // Write the value WITHOUT letting the Toggled echo post it straight back
  // (apple AccountPreferencesViewModel's three-flag suppression, minus the
  // flag we do not need).
  applyingPreference_ = true;
  productUpdates_.IsOn(view.Checked);
  applyingPreference_ = false;
  if (!view.ShowsEmail) {
    productUpdatesEmailBlock_.Visibility(Visibility::Collapsed);
    ShowProductUpdatesError(hstring{});
    ApplyProductUpdatesControls();
    return;
  }
  // the address on file, unless the user is typing one while the tick is off
  const bool edited = productUpdatesEmail_.Text() != productUpdatesEmailShown_;
  if (!productupdates::KeepsTypedEmail(view.Checked, edited)) {
    productUpdatesEmailShown_ = winrt::to_hstring(view.Email);
    productUpdatesEmail_.Text(productUpdatesEmailShown_);
  }
  hstring status;
  if (const char* statusKey = productupdates::StatusKeyFor(view.PendingConfirmation, view.Confirmed)) {
    try {
      status = hstring{Format(statusKey, IsolatedAddress(view.Email))};
    } catch (const std::exception& e) {
      LogWarn("settings: the product updates status did not format: {}", e.what());
    }
  }
  const bool statusChanged = status != productUpdatesStatus_.Text();
  productUpdatesStatus_.Text(status);
  productUpdatesStatus_.Visibility(status.empty() ? Visibility::Collapsed : Visibility::Visible);
  productUpdatesEmailBlock_.Visibility(Visibility::Visible);
  ApplyProductUpdatesControls();
  if (statusChanged && !status.empty()) Announce(productUpdatesStatus_);
}

void SettingsPage::ApplyProductUpdatesControls() {
  if (!productUpdates_) return;  // the section is not built yet
  const urnet::ProductUpdatesView& view = productUpdatesView_;
  productUpdates_.IsEnabled(preferencesLoaded_ && !productUpdatesChanging_);
  // to change the address: turn the tick off, edit, and turn it on again
  productUpdatesEmail_.IsReadOnly(!productupdates::EmailEditable(view.Checked, productUpdatesChanging_));
  productUpdatesResend_.Visibility(view.ShowsEmail && view.PendingConfirmation ? Visibility::Visible
                                                                               : Visibility::Collapsed);
  productUpdatesResend_.IsEnabled(!productUpdatesChanging_);
  // the toggle is where the consent is given, so it carries the consent line
  Automation::AutomationProperties::SetFullDescription(
      productUpdates_, view.ShowsEmail ? Loc("product_updates_email_consent") : hstring{});
}

void SettingsPage::OnProductUpdatesEmailToggled(bool on) {
  ShowProductUpdatesError(hstring{});
  if (!on) {
    SendProductUpdatesEmail(false, std::string());
    return;
  }
  // The sdk's rule, which the server applies too: an address, and one that
  // can be. Without one the toggle stays off and the line says what to do.
  const std::string email = Narrow(productUpdatesEmail_.Text());
  const std::string problem = urnet::productUpdatesEmailProblem(email);
  if (!problem.empty()) {
    applyingPreference_ = true;
    productUpdates_.IsOn(false);
    applyingPreference_ = false;
    productUpdatesEmail_.Focus(FocusState::Programmatic);
    ShowProductUpdatesError(OptionalLine(productupdates::ErrorKeyFor(problem)));
    return;
  }
  SendProductUpdatesEmail(true, email);
}

void SettingsPage::OnProductUpdatesEmailEdited() {
  // the user's typing, not a rebuild's: the refusal of the last try goes
  if (productUpdatesEmail_.Text() != productUpdatesEmailShown_) ShowProductUpdatesError(hstring{});
}

void SettingsPage::OnProductUpdatesResend() {
  if (productUpdatesChanging_ || !productUpdatesView_.PendingConfirmation) return;
  ShowProductUpdatesError(hstring{});
  // The address that waits for its confirmation, turned on again: the server
  // sends the link again, as often as it allows (rate_limited otherwise).
  SendProductUpdatesEmail(true, productUpdatesView_.Email);
}

void SettingsPage::SendProductUpdatesEmail(bool checked, std::string const& email) {
  // The consent records the platform and the version and language the app's
  // client events carry (SdkHost's ClientEventQueue), and where it was turned
  // on: Settings, or the prompt during the visit it opened.
  std::optional<urnet::AccountPreferencesSetArgs> args;
  try {
    args = urnet::newProductUpdatesSetArgs(checked, email, productUpdatesSurface_,
                                           urnet::EventPlatformWindows, Sdk().appVersion(),
                                           ClientEventLocale());
  } catch (const std::exception& e) {
    LogWarn("settings: the product updates change could not be made: {}", e.what());
  }
  if (!args) {
    // nothing went: the toggle back where it was, and why
    ApplyProductUpdatesView(productUpdatesView_);
    ShowProductUpdatesError(OptionalLine(productupdates::ErrorKeyFor(productupdates::kErrorFailed)));
    return;
  }
  productUpdatesChanging_ = true;
  const uint64_t generation = ++productUpdatesGeneration_;
  ApplyProductUpdatesControls();
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().api().accountPreferencesUpdate(
      args, [queue, weak, generation, checked](
                std::optional<urnet::AccountPreferencesSetResult> result,
                std::optional<std::string> err) {
        const bool reached = !err && result.has_value();
        // the failure's kind, read here on the sdk's thread; its text is for the log
        const apierror::ApiFailure failure = apierror::FailureOf(err);
        if (!reached) {
          LogWarn("settings: accountPreferencesUpdate failed ({}): {}", failure.kind,
                  err ? *err : std::string("no result"));
        }
        std::string code;
        std::optional<urnet::ProductUpdatesView> view;
        if (reached) {
          try {
            code = urnet::productUpdatesSetResultError(result);
            if (result->preferences) view = urnet::newProductUpdatesView(result->preferences);
          } catch (const std::exception& e) {
            LogWarn("settings: the product updates answer did not read: {}", e.what());
          }
          if (!code.empty()) LogInfo("settings: the product updates change was refused: {}", code);
        }
        const productupdates::ChangeAnswer answer =
            productupdates::AnswerFor(reached, view.has_value(), code, failure.kind);
        queue.TryEnqueue([weak, generation, answer, view, checked] {
          auto self = weak.get();
          if (!self) return;
          auto& page = self->settings();
          // a sign-out since: the answer is the departed account's
          if (generation != page.productUpdatesGeneration_) return;
          page.productUpdatesChanging_ = false;
          switch (answer.rebuild) {
            case productupdates::Rebuild::FromAnswer:
              page.ApplyProductUpdatesView(*view);
              break;
            case productupdates::Rebuild::AsItWas:
              page.ApplyProductUpdatesView(page.productUpdatesView_);
              break;
            case productupdates::Rebuild::Keep:
              page.ApplyProductUpdatesControls();
              break;
          }
          page.ShowProductUpdatesError(OptionalLine(answer.errorKey));
          // the prompt's visit began while the change was out, so no read ran
          if (page.revealProductUpdates_) page.RevealProductUpdates();
          // an unknown outcome: the read below shows what's saved, and drops
          // the line if that is the change
          if (answer.unconfirmed) page.productUpdatesUnconfirmed_ = checked;
          if (answer.reread) page.LoadPreferences();
        });
      });
}

void SettingsPage::SettleUnconfirmedProductUpdates(std::optional<bool> rereadChecked) {
  if (!productUpdatesUnconfirmed_) return;
  const bool requested = *productUpdatesUnconfirmed_;
  productUpdatesUnconfirmed_.reset();
  const bool unconfirmed = productupdates::UnconfirmedAfterReread(requested, rereadChecked);
  if (productUpdatesView_.ShowsEmail) {
    // the email row's line went up with the answer: the read showed the change
    if (!unconfirmed) ShowProductUpdatesError(hstring{});
    return;
  }
  if (unconfirmed) {
    settingsSnackbar().Show(Loc(productupdates::ErrorKeyFor(productupdates::kErrorOutcomeUnknown)),
                            InfoBarSeverity::Warning);
  }
}

void SettingsPage::ShowProductUpdatesError(hstring const& text) {
  if (!productUpdatesError_) return;
  productUpdatesError_.Text(text);
  productUpdatesError_.Visibility(text.empty() ? Visibility::Collapsed : Visibility::Visible);
  if (!text.empty()) Announce(productUpdatesError_);
}

void SettingsPage::BeginProductUpdatesPromptVisit() {
  productUpdatesSurface_ = urnet::ProductUpdatesSurfacePrompt;
  revealProductUpdates_ = true;
}

void SettingsPage::EndProductUpdatesPromptVisit() {
  productUpdatesSurface_ = urnet::ProductUpdatesSurfaceSettings;
  revealProductUpdates_ = false;
}

void SettingsPage::RefreshProductUpdates() {
  if (!built_ || !Sdk().IsLoggedIn()) return;
  // a refusal answered an earlier change: this read is the row now (a
  // change's own re-read keeps its line, and calls LoadPreferences itself)
  ShowProductUpdatesError(hstring{});
  LoadPreferences();
  // and the earnings email row beside it: its unsubscribe link is clicked
  // outside the app too
  Sdk().RefreshEarningsEmail();
}

void SettingsPage::RevealProductUpdates() {
  revealProductUpdates_ = false;
  if (!productUpdatesRows_) return;
  // the field the prompt points to, when it takes an address now
  const bool focusEmail = productUpdatesView_.ShowsEmail &&
                          productupdates::EmailEditable(productUpdatesView_.Checked,
                                                        productUpdatesChanging_);
  // Deferred: the email block may have been shown this tick and has no layout
  // yet, so a bring-into-view now would have nothing to measure.
  auto queue = w_.DispatcherQueue();
  if (!queue) return;
  queue.TryEnqueue([rows = productUpdatesRows_, email = productUpdatesEmail_, focusEmail] {
    rows.StartBringIntoView();
    if (focusEmail) email.Focus(FocusState::Programmatic);
  });
}

// ---- the earnings email row ----------------------------------------------------
// Every rule is the sdk's (sdk earnings_email.go and the account preferences
// view controller); this draws its row and hands it the switch.

void SettingsPage::ApplyEarningsEmail() {
  if (!earningsEmailRows_) return;  // the section is not built yet
  // signed out, no row: the controller closes with the sign-in
  const SdkHost::EarningsEmailRow row =
      Sdk().IsLoggedIn() ? Sdk().EarningsEmail() : SdkHost::EarningsEmailRow{};
  earningsEmailRows_.Visibility(row.view.Shown ? Visibility::Visible : Visibility::Collapsed);
  // the server's setting, never the tap: the switch moves with the answer
  applyingEarningsEmail_ = true;
  earningsEmail_.IsOn(row.view.Checked);
  applyingEarningsEmail_ = false;
  earningsEmail_.IsEnabled(row.view.Shown && !row.view.Updating);
  // The failed line (urnet::EarningsEmailErrorFailed: nothing changed). None
  // for no_email_login, which hides the row (Shown); a code this app has no
  // words for did not save either, as on the product-updates row.
  const bool failed = row.view.Shown && !row.error.empty() &&
                      row.error != urnet::EarningsEmailErrorNoEmailLogin;
  const hstring line = failed ? Loc("product_updates_email_failed") : hstring{};
  if (line == earningsEmailError_.Text()) return;
  earningsEmailError_.Text(line);
  if (!line.empty()) Announce(earningsEmailError_);
}

void SettingsPage::OnEarningsEmailToggled() {
  if (applyingEarningsEmail_) return;  // the row wrote it; not the user's
  Sdk().UpdateEarningsEmail(earningsEmail_.IsOn());
  // drawn again at once: the switch back at the server's setting and held
  // while the change is on its way, or as it was when nothing changes
  ApplyEarningsEmail();
}

void SettingsPage::RemoveAuth(std::string const& authType) {
  if (!Sdk().IsLoggedIn()) return;
  urnet::RemoveAuthArgs args;
  args.auth_type = authType;
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().api().removeAuth(args, [queue, weak, authType](std::optional<urnet::RemoveAuthResult> result,
                                                       std::optional<std::string> err) {
    // the change's failure, read here: the refusal's words, the call's kind
    // (SignInMethodChange.h)
    signinmethod::Failure failure;
    if (result && result->error) {
      failure.refused = true;
      failure.refusalMessage = result->error->message;
      failure.refusalWords = urnet::signInRefusalText(failure.refusalMessage);
    } else if (err) {
      failure.kind = apierror::FailureOf(err).kind;
      failure.callText = *err;
    }
    const bool failed = failure.refused || !failure.kind.empty();
    queue.TryEnqueue([weak, failed, failure, authType] {
      auto self = weak.get();
      if (!self) return;
      auto& page = self->settings();
      if (failed) {
        // apple assigns this to a property nothing renders; here it is said out
        // loud, because "the row is still there" is not a diagnosis.
        const signinmethod::Words words =
            signinmethod::WordsFor(signinmethod::Change::Remove, failure);
        if (words.recheck) {
          // said once the list read again shows whether it went
          page.unconfirmedRemove_ = authType;
        } else if (!words.text.empty()) {
          page.settingsSnackbar().Show(winrt::to_hstring(words.text), InfoBarSeverity::Error);
        } else if (words.key) {
          page.settingsSnackbar().Show(Loc(words.key), InfoBarSeverity::Error);
        }
      }
      page.LoadNetworkUser();  // re-read the list either way
    });
  });
}

winrt::fire_and_forget SettingsPage::OpenCustomerPortal() {
  auto self = w_.get_strong();  // keep the window alive across the call
  if (!Sdk().IsLoggedIn()) {
    // co_return alone made this row a control that swallowed the click and
    // said nothing at all.
    accountSnackbar_.Show(Loc("please_login_to_urnetwork"), InfoBarSeverity::Warning);
    co_return;
  }
  manageSubscription_.IsEnabled(false);

  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  urnet::StripeCreateCustomerPortalArgs args;
  Sdk().api().stripeCreateCustomerPortal(
      args, [queue, weak](std::optional<urnet::StripeCreateCustomerPortalResult> result,
                          std::optional<std::string> err) {
        std::string url;
        if (result && result->url) url = *result->url;
        // the server's refusal in this app's words (PaymentRefusal.h); a
        // failure with no answer from the server by the sdk's kind, never its
        // text (owner decision 5): busy, sign in again, else the generic line
        std::optional<PaymentRefusalText> refusal;
        const char* failureKey = "something_went_wrong";
        if (result && result->error) {
          refusal = PaymentRefusalTextFor(*result->error, "something_went_wrong");
        } else if (err) {
          LogWarn("settings: the customer portal could not be opened: {}", *err);
          if (const char* shared = apierror::SharedKeyFor(apierror::FailureOf(err).kind)) {
            failureKey = shared;
          }
        }
        queue.TryEnqueue([weak, url, refusal, failureKey] {
          auto window = weak.get();
          if (!window) return;
          auto& page = window->settings();
          page.manageSubscription_.IsEnabled(true);
          if (!url.empty()) {
            page.LaunchCustomerPortal(url);
            return;
          }
          if (refusal) {
            page.accountSnackbar_.Show(
                hstring{PaymentRefusalMessage(Localized(refusal->key), Widen(refusal->detail))},
                InfoBarSeverity::Error);
            return;
          }
          page.accountSnackbar_.Show(Loc(failureKey), InfoBarSeverity::Error);
        });
      });
  co_return;
}

winrt::fire_and_forget SettingsPage::LaunchCustomerPortal(std::string url) {
  auto self = w_.get_strong();  // keep the window alive across the launch
  // Await the launcher's verdict: a fire-and-forget launch that failed looked
  // exactly like a portal that opened (UPGRADE.md D5).
  bool launched = false;
  try {
    launched = co_await winrt::Windows::System::Launcher::LaunchUriAsync(
        winrt::Windows::Foundation::Uri(winrt::to_hstring(url)));
  } catch (winrt::hresult_error const& e) {
    LogWarn("settings: customer portal launch failed: {}", urnw::Narrow(std::wstring{e.message()}));
    launched = false;
  } catch (...) {
    launched = false;
  }
  if (launched) co_return;
  LogWarn("settings: the customer portal did not open");
  accountSnackbar_.Show(Loc("site_billing_portal_error"), InfoBarSeverity::Error);
}

winrt::fire_and_forget SettingsPage::OpenUpdatePayment() {
  auto self = w_.get_strong();  // keep the window alive across the call
  // No session to make a code for: the notice shows only signed in, so this
  // is a sign-out racing the click. The bare url, and ur.io asks to sign in.
  if (!Sdk().apiReady() || !Sdk().IsLoggedIn()) {
    LaunchUpdatePayment(pastdue::UpdatePaymentUrl(""));
    co_return;
  }
  pastDueUpdate_.IsEnabled(false);
  otherPlanCancel_.IsEnabled(false);  // it opens the same page (OpenOtherPlan)

  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().api().authCodeCreate(
      pastdue::UpdatePaymentAuthCodeArgs(),
      [queue, weak](std::optional<urnet::AuthCodeCreateResult> result,
                    std::optional<std::string> err) {
        // the code, or "" after any failure: then the url has no code
        const std::string code = pastdue::AuthCodeFromSdk(result, err);
        queue.TryEnqueue([weak, code] {
          auto window = weak.get();
          if (!window) return;
          auto& page = window->settings();
          page.pastDueUpdate_.IsEnabled(true);
          page.otherPlanCancel_.IsEnabled(true);
          if (code.empty()) LogWarn("settings: no auth code for Manage Subscription, opening it without one");
          page.LaunchUpdatePayment(pastdue::UpdatePaymentUrl(code));
        });
      });
  co_return;
}

winrt::fire_and_forget SettingsPage::LaunchUpdatePayment(std::string url) {
  auto self = w_.get_strong();  // keep the window alive across the launch
  // The url can carry a sign-in code: it goes to the launcher and nowhere
  // else, the log included.
  bool launched = false;
  try {
    launched = co_await winrt::Windows::System::Launcher::LaunchUriAsync(
        winrt::Windows::Foundation::Uri(winrt::to_hstring(url)));
  } catch (winrt::hresult_error const& e) {
    LogWarn("settings: Manage Subscription launch failed: {}", urnw::Narrow(std::wstring{e.message()}));
    launched = false;
  } catch (...) {
    launched = false;
  }
  if (launched) co_return;
  LogWarn("settings: Manage Subscription did not open");
  accountSnackbar_.Show(Loc("site_billing_portal_error"), InfoBarSeverity::Error);
}

winrt::fire_and_forget SettingsPage::OpenRetryPayment(std::string url) {
  auto self = w_.get_strong();  // keep the window alive across the launch
  // shown only with a page on file; a state that lost it meanwhile opens nothing
  if (url.empty()) co_return;
  // The url pays the failing invoice: it goes to the launcher and nowhere
  // else, the log included.
  bool launched = false;
  try {
    launched = co_await winrt::Windows::System::Launcher::LaunchUriAsync(
        winrt::Windows::Foundation::Uri(winrt::to_hstring(url)));
  } catch (winrt::hresult_error const& e) {
    LogWarn("settings: Retry payment launch failed: {}", urnw::Narrow(std::wstring{e.message()}));
    launched = false;
  } catch (...) {
    launched = false;
  }
  if (launched) co_return;
  LogWarn("settings: the failing invoice's page did not open");
  accountSnackbar_.Show(Loc("something_went_wrong"), InfoBarSeverity::Error);
}

winrt::fire_and_forget SettingsPage::OpenOtherPlan() {
  auto self = w_.get_strong();  // keep the window alive across the launch
  // the notice as it is at the click: one that lost its page opens nothing
  if (!otherPlan_ || otherPlan_->cancelUrl.empty()) co_return;
  if (otherPlan_->cancelOnUrIo) {
    // signed in, from pastdue::kManageSubscriptionUrl and never this url
    OpenUpdatePayment();
    co_return;
  }
  const std::string url = otherPlan_->cancelUrl;
  bool launched = false;
  try {
    launched = co_await winrt::Windows::System::Launcher::LaunchUriAsync(
        winrt::Windows::Foundation::Uri(winrt::to_hstring(url)));
  } catch (winrt::hresult_error const& e) {
    LogWarn("settings: the other plan's page launch failed: {}", urnw::Narrow(std::wstring{e.message()}));
    launched = false;
  } catch (...) {
    launched = false;
  }
  if (launched) co_return;
  LogWarn("settings: the other plan's page did not open");
  accountSnackbar_.Show(Loc("something_went_wrong"), InfoBarSeverity::Error);
}

void SettingsPage::ApplyHostedProxies(profeatures::HostedProxies const& hostedProxies) {
  hostedProxiesEntry_ = hostedProxies.entry;
  if (!cloudProxiesRow_.note) return;  // the section is not built yet
  const hstring note = Loc(profeatures::EntryNoteKey(hostedProxiesEntry_));
  cloudProxiesRow_.note.Text(note);
  // the note is announced as the row's description
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetFullDescription(
      cloudProxiesRow_.root, note);
}

winrt::fire_and_forget SettingsPage::OpenCloudProxies() {
  auto self = w_.get_strong();  // keep the window alive across the launch
  bool launched = false;
  try {
    launched = co_await winrt::Windows::System::Launcher::LaunchUriAsync(
        winrt::Windows::Foundation::Uri(hstring{cloudproxy::kProxiesUrl}));
  } catch (winrt::hresult_error const& e) {
    LogWarn("settings: cloud proxies launch failed: {}", urnw::Narrow(std::wstring{e.message()}));
    launched = false;
  } catch (...) {
    launched = false;
  }
  if (launched) co_return;
  LogWarn("settings: the cloud proxies page did not open");
  snackbar_.Show(Loc("something_went_wrong"), InfoBarSeverity::Error);
}

winrt::fire_and_forget SettingsPage::OpenProtocolPage() {
  auto self = w_.get_strong();  // keep the window alive across the launch
  bool launched = false;
  try {
    launched = co_await winrt::Windows::System::Launcher::LaunchUriAsync(
        winrt::Windows::Foundation::Uri(L"https://ur.xyz"));
  } catch (winrt::hresult_error const& e) {
    LogWarn("settings: protocol page launch failed: {}", urnw::Narrow(std::wstring{e.message()}));
    launched = false;
  } catch (...) {
    launched = false;
  }
  if (launched) co_return;
  LogWarn("settings: the protocol page did not open");
  snackbar_.Show(Loc("something_went_wrong"), InfoBarSeverity::Error);
}

winrt::fire_and_forget SettingsPage::SaveLogsToFile() {
  auto self = w_.get_strong();
  const auto source = urnw::LogFilePath();
  if (source.empty() || !std::filesystem::exists(source)) {
    snackbar_.Show(Loc("no_log_files_found"), InfoBarSeverity::Warning);
    co_return;
  }
  std::filesystem::path destination;
  try {
    winrt::Windows::Storage::Pickers::FileSavePicker picker;
    // A WinUI 3 desktop picker has no implicit owner window; without this it
    // throws E_ACCESSDENIED rather than opening.
    HWND hwnd{};
    if (auto native = self.try_as<::IWindowNative>()) native->get_WindowHandle(&hwnd);
    if (hwnd) picker.as<::IInitializeWithWindow>()->Initialize(hwnd);
    picker.SuggestedFileName(hstring{source.stem().wstring()});
    auto types = winrt::single_threaded_vector<hstring>({L".log"});
    picker.FileTypeChoices().Insert(Loc("export_logs"), types);

    auto file = co_await picker.PickSaveFileAsync();
    if (!file) co_return;  // cancelled; not a failure
    destination = std::filesystem::path{std::wstring{file.Path()}};
  } catch (const std::exception& e) {
    LogWarn("settings: save logs failed: {}", e.what());
    snackbar_.Show(Loc("something_went_wrong"), InfoBarSeverity::Error);
    co_return;
  } catch (...) {
    LogWarn("settings: save logs failed");
    snackbar_.Show(Loc("something_went_wrong"), InfoBarSeverity::Error);
    co_return;
  }

  // nothing rotates the log, so it can be long: read and masked off the ui thread, and the
  // window is not held there
  auto weak = w_.get_weak();
  auto queue = w_.DispatcherQueue();
  self = nullptr;
  co_await winrt::resume_background();
  bool saved = false;
  try {
    // masked as every platform's export is (LogExport.h); saving over the log itself is refused
    saved = logexport::CopyMasked(source, destination,
                                  [](const std::string& text) { return urnet::maskLogText(text); });
    if (!saved) LogWarn("settings: save logs failed: the log could not be copied");
  } catch (const std::exception& e) {
    LogWarn("settings: save logs failed: {}", e.what());
  }
  queue.TryEnqueue([weak, saved] {
    auto window = weak.get();
    if (!window) return;
    window->settings().snackbar_.Show(Loc(saved ? "save_logs" : "something_went_wrong"),
                                      saved ? InfoBarSeverity::Success : InfoBarSeverity::Error);
  });
}

// Attach the service's logs to a feedback report the server has already
// accepted, identified by its id. Called only from OnSendFeedback, only when
// the user ticked the box - apple's FeedbackView contract. Never a standalone
// affordance: an upload the user did not ask for, correlated with nothing, is
// exfiltration with a friendly label.
//
// SdkHost asks the service first, which uploads its own logs whether or not a
// tunnel runs, and falls back to the DeviceRemote, the only path before the
// service could be asked. It returns at once: the request runs on its own
// thread (App/FeedbackLogUpload.h), never on this one.
//
// Failure is silent by design here and only here: the feedback itself was
// accepted, so telling the user their report failed would be false, and the
// attachment is an extra. It is logged.
void SettingsPage::UploadLogs(std::string const& feedbackId) {
  if (feedbackId.empty()) {
    LogWarn("settings: log attach skipped (no feedback id)");
    return;
  }
  Sdk().UploadFeedbackLogs(feedbackId);
}

// ---- sheets ----------------------------------------------------------------

winrt::fire_and_forget SettingsPage::ShowDeviceNameSheet() {
  if (w_.sheetOpen()) co_return;
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    auto weak = w_.get_weak();
    deviceNameSheet_ = urnw::DeviceNameSheet::Create(
        self->Content().XamlRoot(), Sdk(), deviceName_, [weak](std::string name) {
          auto window = weak.get();
          if (!window) return;
          auto& page = window->settings();
          page.deviceName_ = name;
          ApplyFieldState(page.deviceNameValue_, FieldState::Loaded,
                          winrt::to_hstring(name));
          page.settingsSnackbar().Show(Loc("device_name_updated"), InfoBarSeverity::Success);
        });
    co_await deviceNameSheet_->Dialog().ShowAsync();
  } catch (...) {
  }
  deviceNameSheet_.reset();
  w_.SetSheetOpen(false);
}

winrt::fire_and_forget SettingsPage::ShowAuthCodeSheet() {
  if (w_.sheetOpen()) co_return;
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    authCodeSheet_ = urnw::AuthCodeSheet::Create(self->Content().XamlRoot(), Sdk());
    co_await authCodeSheet_->Dialog().ShowAsync();
  } catch (...) {
  }
  authCodeSheet_.reset();
  w_.SetSheetOpen(false);
}

winrt::fire_and_forget SettingsPage::ShowAddAuthSheet() {
  if (w_.sheetOpen()) co_return;
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    auto weak = w_.get_weak();
    addAuthSheet_ = urnw::AddAuthSheet::Create(self->Content().XamlRoot(), Sdk(), [weak] {
      if (auto window = weak.get()) window->settings().LoadNetworkUser();
    });
    co_await addAuthSheet_->Dialog().ShowAsync();
    // the added line for the method (apple's snackbar, ur.io's done step)
    if (!addAuthSheet_->AddedMessageKey().empty()) {
      snackbar_.Show(Loc(addAuthSheet_->AddedMessageKey()), InfoBarSeverity::Success);
    }
    // an add that may have gone through says to check the list: read it
    // again either way
    LoadNetworkUser();
  } catch (...) {
  }
  addAuthSheet_.reset();
  w_.SetSheetOpen(false);
}

winrt::fire_and_forget SettingsPage::ShowEmailChangeSheet() {
  if (w_.sheetOpen()) co_return;
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    auto weak = w_.get_weak();
    emailChangeSheet_ = urnw::EmailChangeSheet::Create(self->Content().XamlRoot(), Sdk(), [weak] {
      // the new email: the sign-in methods and the profile's auth line
      if (auto window = weak.get()) {
        window->settings().LoadNetworkUser();
        window->account().LoadAccount();
      }
    });
    co_await emailChangeSheet_->Dialog().ShowAsync();
  } catch (...) {
  }
  emailChangeSheet_.reset();
  w_.SetSheetOpen(false);
}

winrt::fire_and_forget SettingsPage::ShowReferralNetworkSheet() {
  if (w_.sheetOpen()) co_return;
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    // the sdk reads the referral network again after a link or an unlink; the
    // row follows the store (OnReferral)
    referralSheet_ = urnw::ReferralNetworkSheet::Create(self->Content().XamlRoot(), Sdk());
    co_await referralSheet_->Dialog().ShowAsync();
  } catch (...) {
  }
  referralSheet_.reset();
  w_.SetSheetOpen(false);
}

winrt::fire_and_forget SettingsPage::ShowBlockedLocationsSheet() {
  if (w_.sheetOpen()) co_return;
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    blockedSheet_ = urnw::BlockedLocationsSheet::Create(self->Content().XamlRoot(), Sdk());
    co_await blockedSheet_->Dialog().ShowAsync();
  } catch (...) {
  }
  blockedSheet_.reset();
  w_.SetSheetOpen(false);
}

winrt::fire_and_forget SettingsPage::ShowExcludedExitLocationsSheet() {
  if (w_.sheetOpen()) co_return;
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    excludedExitSheet_ =
        urnw::ExcludedExitLocationsSheet::Create(self->Content().XamlRoot(), Sdk());
    co_await excludedExitSheet_->Dialog().ShowAsync();
  } catch (...) {
  }
  excludedExitSheet_.reset();
  w_.SetSheetOpen(false);
}

winrt::fire_and_forget SettingsPage::ShowIdentitySheet() {
  if (w_.sheetOpen()) co_return;
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    identitySheet_ = urnw::PostQuantumIdentitySheet::Create(self->Content().XamlRoot(), Sdk());
    co_await identitySheet_->Dialog().ShowAsync();
  } catch (...) {
  }
  identitySheet_.reset();
  w_.SetSheetOpen(false);
}

winrt::fire_and_forget SettingsPage::ShowVlessSheet() {
  if (w_.sheetOpen()) co_return;
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    vlessSheet_ = urnw::VlessSheet::Create(self->Content().XamlRoot(), Sdk());
    co_await vlessSheet_->Dialog().ShowAsync();
  } catch (...) {
  }
  vlessSheet_.reset();
  w_.SetSheetOpen(false);
}

winrt::fire_and_forget SettingsPage::ShowHotspotProxySheet() {
  if (w_.sheetOpen()) co_return;
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    // Waiting for its first snapshot, which the controller opened below pushes
    // (ApplyProxyDevices), and each one after while it shows: nothing is read
    // on this thread. The pushes hop through the dispatcher, so the first runs
    // after the sheet is held here.
    hotspotProxySheet_ = urnw::HotspotProxySheet::Create(self->Content().XamlRoot(), Sdk());
    Sdk().SetProxyDevicesShown(true);
    co_await hotspotProxySheet_->Dialog().ShowAsync();
  } catch (...) {
  }
  Sdk().SetProxyDevicesShown(false);
  hotspotProxySheet_.reset();
  w_.SetSheetOpen(false);
}

void SettingsPage::ApplyProxyDevices(std::optional<SdkHost::ProxyDevicesSnapshot> const& snapshot) {
  if (hotspotProxySheet_) hotspotProxySheet_->Apply(snapshot);
}

void SettingsPage::OpenHotspotProxySheet(std::string const& link) {
  if (w_.sheetOpen() && !hotspotProxySheet_) return;
  Sdk().OpenHotspotProxyLink(link);
  if (!hotspotProxySheet_) ShowHotspotProxySheet();
}

winrt::fire_and_forget SettingsPage::ShowReleaseNotesSheet() {
  if (w_.sheetOpen()) co_return;
  // the row only opens this with a note to show (BuildAppVersionRow)
  auto const* note = urnw::ReleaseNotesSheet::Bundled();
  if (!note) co_return;
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    // the line under the note's title names the running build, exactly as the
    // App version row shows it (BuildAppVersionRow's urnw::version::kString)
    releaseNotesSheet_ = urnw::ReleaseNotesSheet::Create(self->Content().XamlRoot(), *note,
                                                         urnw::version::kString);
    co_await releaseNotesSheet_->Dialog().ShowAsync();
  } catch (...) {
  }
  releaseNotesSheet_.reset();
  w_.SetSheetOpen(false);
}

winrt::fire_and_forget SettingsPage::ShowDeleteAccountSheet() {
  if (w_.sheetOpen()) co_return;
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    // No cached name is handed over: the sheet reads the CURRENT session's own
    // name and refuses to arm without it (SettingsSheets.h).
    deleteSheet_ = urnw::DeleteAccountSheet::Create(self->Content().XamlRoot(), Sdk(), self->HasSidecarPages());
    co_await deleteSheet_->Dialog().ShowAsync();
  } catch (...) {
  }
  // Back up first: the one-tap key's Key screen, before anything is deleted
  const bool backUpFirst = deleteSheet_ && deleteSheet_->BackUpFirstChosen();
  // or the Team that still needs them
  const std::string team = deleteSheet_ ? deleteSheet_->TeamChosen() : std::string();
  const bool current = deleteSheet_ && deleteSheet_->TeamIsCurrent();
  const bool takeOut = deleteSheet_ && deleteSheet_->TakeOutChosen();
  deleteSheet_.reset();
  w_.SetSheetOpen(false);
  if (backUpFirst) self->OpenEarningsKeyScreen();
  if (!team.empty()) self->OpenSidecarTeam(team, current);
  if (takeOut) self->OpenSidecarTakeout();
}

// ---- split tunnel ----------------------------------------------------------

void SettingsPage::OnManageAppSplitTunnel(IInspectable const&, RoutedEventArgs const&) {
  ShowAppRulesSheet();
}

winrt::fire_and_forget SettingsPage::ShowAppRulesSheet() {
  if (w_.sheetOpen()) co_return;  // only one ContentDialog can show at a time
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    appRulesSheet_ = urnw::AppRulesSheet::Create(self->Content().XamlRoot(), Sdk());
    co_await appRulesSheet_->Dialog().ShowAsync();
  } catch (...) {
  }
  appRulesSheet_.reset();
  w_.SetSheetOpen(false);
}

void SettingsPage::ApplyAppSplit() {
  // what the service last reported (SdkHost::CurrentAppSplit), drawn by the
  // model the sheet draws it by (AppSplitPresentation.h)
  const urnw::appsplit::Notice notice = urnw::appsplit::NoticeFor(Sdk().CurrentAppSplit());
  if (appSplitNoteHost_) {
    if (notice.shown) appSplitNote_.Text(Loc(notice.titleKey));
    appSplitNoteHost_.Visibility(notice.shown ? Visibility::Visible : Visibility::Collapsed);
  }
  if (appRulesSheet_) appRulesSheet_->ApplyAvailability();
}

// ---- account ---------------------------------------------------------------

void SettingsPage::OnSignOut(IInspectable const&, RoutedEventArgs const&) {
  // a one-tap Bittensor key that isn't backed up asks first
  urnw::btkeysheets::RequestSignOut(w_.get_strong(), [weak = w_.get_weak()] {
    if (auto self = weak.get()) self->SignOut({.signedOut = [] { Sdk().Logout(); }});
  });
}

void SettingsPage::CloseDeleteSheet() {
  if (deleteSheet_) deleteSheet_->Dismiss();
}

void SettingsPage::SetSigningOut(bool signingOut) {
  signingOut_ = signingOut;
  if (signOutRow_) signOutRow_.IsEnabled(!signingOut);
}

void SettingsPage::ShowPreviewSnackbar() {
  snackbar_.Show(Loc("thanks_for_the_feedback"), InfoBarSeverity::Success);
}

// ---- support ---------------------------------------------------------------

void SettingsPage::PrefillFromCampaign(std::string const& token, int rating,
                                       std::string const& reason) {
  if (1 <= rating && rating <= 5) w_.FeedbackRating().Value(static_cast<double>(rating));
  // the reason goes with the send as the feedback's email reason; the text
  // stays the user's own words (it used to get the raw reason id)
  feedbackEmailReason_ = reason;
  if (token.empty() || !Sdk().IsLoggedIn()) return;
  Sdk().api().onboardingFeedbackToken(
      token, rating, reason,
      [](std::optional<urnet::OnboardingFeedbackTokenResult>, std::optional<std::string> err) {
        if (err) LogWarn("settings: feedback token failed: {}", *err);
      });
}

// Send reads "Sending…" and stays disabled while the request is out; the
// label also names the button for a screen reader. Kept in feedbackSending_ so
// ApplyStrings mid-send keeps the right label.
void SettingsPage::SetFeedbackSending(bool sending) {
  feedbackSending_ = sending;
  ApplyFeedbackSendButton();
}

// The form's rating as the sdk reads it: the RatingControl's value, -1 when
// cleared, which the sdk takes as no rating.
static int64_t FeedbackRatingValue(winrt::URnetwork::implementation::MainWindow& w) {
  return static_cast<int64_t>(w.FeedbackRating().Value());
}

void SettingsPage::ApplyFeedbackSendButton() {
  // Send needs text or a rating (the sdk's rule): an empty form used to send
  // feedback with no text and no stars
  const bool formSendable = urnet::feedbackSendEnabled(
      urnw::Narrow(w_.FeedbackText().Text().c_str()), FeedbackRatingValue(w_));
  const FeedbackSendButton button = FeedbackSendButtonFor(feedbackSending_, formSendable);
  const winrt::hstring label = Loc(button.labelKey);
  w_.SendFeedbackButton().IsEnabled(button.enabled);
  // this pane's Send is a plain-content button (the pane model's, not the old
  // glyph-plus-label panel), so the label IS the content; the explicit name
  // stays so the one way to submit this form is never nameless
  w_.SendFeedbackButton().Content(winrt::box_value(label));
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(
      w_.SendFeedbackButton(), label);
}

void SettingsPage::OnSendFeedback(IInspectable const&, RoutedEventArgs const&) {
  // This had NO session guard at all and reported success unconditionally: a
  // 401 rendered as "Thanks for the feedback!" while nothing had been sent.
  if (!Sdk().IsLoggedIn()) {
    snackbar_.Show(Loc("please_login_to_urnetwork"), InfoBarSeverity::Warning);
    return;
  }
  // The sdk builds what goes out: the text, the rating with no rating as
  // star_count 0 (the server's; the RatingControl's -1 used to go out as is),
  // and the email reason. Nothing, when the form has nothing to send.
  const std::string text = urnw::Narrow(w_.FeedbackText().Text().c_str());
  const std::string sentEmailReason = feedbackEmailReason_;
  const std::optional<urnet::FeedbackSendArgs> args =
      urnet::feedbackSendArgsForForm(text, FeedbackRatingValue(w_), sentEmailReason);
  if (!args) return;
  const bool attachLogs =
      w_.FeedbackIncludeLogs().IsOn();
  const int64_t sentRating = args->star_count;  // for feedback.submitted
  const std::string sentText = text;

  SetFeedbackSending(true);
  // the send is keyed: the sdk retries it for up to a minute, and the form
  // says it is still working after a while (owner decision 8)
  feedbackStillWorking_.Start();
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().api().sendFeedback(
      args, [queue, weak, attachLogs, sentRating, sentText, sentEmailReason](
                std::optional<urnet::FeedbackSendResult> result, std::optional<std::string> err) {
        // The sdk's rule for the answer: accepted is a result and no error
        // (FeedbackSendResult carries only the feedback id), anything else a
        // failure kind. Reporting success unconditionally, as this used to,
        // turned a 401 into "Thanks for the feedback!".
        const std::string errorKind = urnet::feedbackSendErrorKindFor(result, err.value_or(""));
        const bool ok = errorKind.empty();
        // the sdk's kind of the call's failure, read here on the sdk's thread
        // (the feedback's own kind above folds every call failure into one)
        const apierror::ApiFailure failure = apierror::FailureOf(err);
        const FeedbackSendFailure failureLine = FeedbackSendFailureFor(failure.kind);
        if (!ok) {
          LogWarn("settings: sendFeedback failed: {} {} ({})", errorKind, failure.kind,
                  err.value_or(""));
        }
        // The SERVER's feedback id is what ties an upload to the report support
        // will actually read. A client-minted id correlates with nothing.
        std::string feedbackId;
        if (ok && result->feedback_id) feedbackId = *result->feedback_id;
        queue.TryEnqueue([weak, ok, failureLine, attachLogs, feedbackId, sentRating, sentText,
                          sentEmailReason] {
          auto self = weak.get();
          if (!self) return;
          auto& page = self->settings();
          page.SetFeedbackSending(false);
          page.feedbackStillWorking_.Stop();
          if (!ok) {
            // every failure kind reads as the app's own line, never the
            // transport error's text (it used to show it raw)
            page.settingsSnackbar().Show(Loc(failureLine.lineKey),
                                         failureLine.unconfirmed ? InfoBarSeverity::Warning
                                                                 : InfoBarSeverity::Error);
            return;
          }
          // the email's answer went with this feedback; a reason a newer link
          // set meanwhile stays for the next one (the sdk's rule)
          page.feedbackEmailReason_ =
              urnet::feedbackEmailReasonAfterSend(page.feedbackEmailReason_, sentEmailReason);
          if (Sdk().eventsReady()) {
            Sdk().events().FeedbackSubmitted(sentRating, sentEmailReason, sentText);
          }
          page.settingsSnackbar().Show(Loc("thanks_for_the_feedback"),
                                       InfoBarSeverity::Success);
          self->FeedbackText().Text(L"");
          self->FeedbackIncludeLogs().IsOn(false);
          if (attachLogs && !feedbackId.empty()) page.UploadLogs(feedbackId);
        });
      });
}

}  // namespace urnw
