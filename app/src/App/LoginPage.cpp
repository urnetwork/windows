// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "LoginPage.h"

#include <chrono>
#include <cmath>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Windows.System.h>

#include "AppController.h"
#include "BittensorWalletDialogs.h"
#include "ClientLimitNotice.h"  // a sign-in the client limit refused
#include "ConnectionRegionSheet.h"  // RegionLabel: the "Connecting from" control
#include "DialogDismiss.h"
#include "Log.h"
#include "MainWindow.xaml.h"
#include "NewAccountSignIn.h"  // Finish signing in (owner decision 10)
#include "PageContext.h"
#include "SessionLimitNotice.h"  // a sign-in the account's session cap refused
#include "SignInCalls.h"  // a keyed sign-in call's activation rule and code line
#include "SheetFit.h"  // sheetfit: sheets clamp to the window at open time
#include "SubscriptionBalance.h"
#include "Strings.h"
#include "Theme.h"
#include "UrColors.h"
#include "UrComponents.h"
#include "BittensorKeySheets.h"  // the sign-out warning while the key isn't backed up
#include "WalletBridgeRoute.h"
#include "WalletConnect.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace urnw::pages;

namespace urnw {

// winrt::implements makes IInspectable a member typedef of every C++/WinRT
// implementation type, which is why MainWindow could name it unqualified. A
// plain class outside that hierarchy has to bring it in.
using winrt::Windows::Foundation::IInspectable;

namespace {
// a verification code is 6 digits (macOS CreateNetworkVerifyViewModel)
constexpr size_t kVerifyCodeLength = 6;

// The carousel's slot is elastic (LoginPage::ApplyLoginLayout): it never grows
// past the first number, and below the second it is hidden rather than shown
// as a squashed sliver.
constexpr double kCarouselMaxHeight = 200;
constexpr double kCarouselMinHeight = 80;   // hide below this once shown
constexpr double kCarouselShowHeight = 96;  // show again only above this

// A BIP-39 seedphrase is 12 or 24 words; nothing between is valid and the
// server would only reject it (macOS LoginSeedphraseViewModel.isSeedphraseValid).
constexpr size_t kShortSeedphraseWords = 12;
constexpr size_t kLongSeedphraseWords = 24;

// How many whitespace-separated words are in `value`. Counting rather than
// splitting: the phrase itself is a credential and is not copied around here.
size_t CountWords(std::string const& value) {
  size_t count = 0;
  bool inWord = false;
  for (unsigned char c : value) {
    const bool space = (c == ' ' || c == '\t' || c == '\r' || c == '\n');
    if (!space && !inWord) ++count;
    inWord = !space;
  }
  return count;
}

// The SSO / wallet browser round trips share the bridge's ONE callback pair, so a
// fresh click SUPERSEDES the attempt before it, and the SDK ANSWERS the
// superseded attempt with a "superseded by ..." reason (SdkHost::
// CancelPendingWalletFlows). That answer is bookkeeping, not a failure: applying
// it would un-grey the affordances the fresh click just disabled and put the
// reason string on screen as a login error. It is matched on the reason itself
// (bridge::IsSuperseded, the seam WalletPage already uses) rather than on a
// counter of clicks, so a genuine late result - signed in, needs a network, a
// real error - is never dropped along with it.
bool SupersededAnswer(urnw::AuthResult const& result) {
  const bool superseded = !result.ok && bridge::IsSuperseded(result.error);
  // the reason is one of SdkHost's fixed "superseded by ..." literals, never user data
  if (superseded) LogInfo("login: dropped a superseded sign-in answer ({})", result.error);
  return superseded;
}

// What a sign-up step's flow reads of a sign-in answer (SignUpFlow.h). The
// page keeps the answer itself for its words.
signup::Answer AnswerOf(urnw::AuthResult const& r) {
  signup::Answer answer;
  answer.ok = r.ok;
  answer.verificationRequired = r.verification_required;
  answer.registrationPending = r.registrationPending;
  answer.failure = r.failure;
  // the server answered with a refusal: an api failure with no kind
  answer.refused = !r.ok && !r.verification_required && r.apiFailed && !r.failure.Failed();
  return answer;
}
}  // namespace

// The calls of a sign-up step's flow: the page's, over SdkHost.
class LoginPage::SignUpSession final : public signup::Session {
 public:
  SignUpSession(LoginPage& page, signup::Step step) : page_(page), step_(step) {}

  void Submit(std::function<void(signup::Answer)> done) override {
    switch (step_) {
      case signup::Step::Create: page_.SubmitCreate(std::move(done)); return;
      case signup::Step::Verify: page_.SubmitVerify(std::move(done)); return;
      case signup::Step::Instant: page_.SubmitInstant(std::move(done)); return;
    }
  }
  // The create step's kept request as it was sent (SdkHost). The instant
  // step's held form builds the same request again, which the sdk resumes by
  // its bytes; a verify is no sign-up to resume.
  void Resend(std::function<void(signup::Answer)> done) override {
    if (step_ == signup::Step::Create) {
      page_.ResendCreate(std::move(done));
    } else {
      Submit(std::move(done));
    }
  }
  void Register(std::function<void(signup::Answer)> done) override {
    page_.RegisterDevice(step_, std::move(done));
  }
  void Discover(std::function<void(signup::Discovery)> done) override {
    page_.DiscoverSignUp(std::move(done));
  }
  bool SignUpWaits() const override {
    switch (step_) {
      case signup::Step::Create: return Sdk().CreateWaitsFor(page_.CreateIdentity());
      case signup::Step::Instant: return Sdk().WaitingSignUpOf(true).has_value();
      case signup::Step::Verify: return false;
    }
    return false;
  }

 private:
  LoginPage& page_;
  signup::Step step_;
};

LoginPage::LoginPage(winrt::URnetwork::implementation::MainWindow& window)
    : w_(window),
      createSession_(std::make_unique<SignUpSession>(*this, signup::Step::Create)),
      verifySession_(std::make_unique<SignUpSession>(*this, signup::Step::Verify)),
      instantSession_(std::make_unique<SignUpSession>(*this, signup::Step::Instant)),
      createFlow_(std::make_unique<signup::SignUpFlow>(*createSession_, signup::Step::Create)),
      verifyFlow_(std::make_unique<signup::SignUpFlow>(*verifySession_, signup::Step::Verify)),
      instantFlow_(std::make_unique<signup::SignUpFlow>(*instantSession_, signup::Step::Instant)) {}

LoginPage::~LoginPage() {
  if (resendCooldownTimer_) resendCooldownTimer_.Stop();
  if (rateLimitTimer_) rateLimitTimer_.Stop();
  if (finishSignInTimer_) finishSignInTimer_.Stop();
  if (signUpTimer_) signUpTimer_.Stop();
  if (seedphraseRetry_) seedphraseRetry_.Stop();
  // the create form's referral code field goes with the page
  try {
    CloseBonusEntry();
  } catch (...) {
    // the sdk may already be shutting down at teardown; nothing left to close on
  }
}

void LoginPage::Initialize() {
  auto queue = w_.DispatcherQueue();
  RefreshConnectingFrom();

  // The sign-up network name check is the sdk's (SdkHost::SetCreateNetworkName):
  // it debounces, checks, times out and re-runs a failed check itself. Each
  // change, heard on an sdk thread, redraws the line and the Create button
  // from the state it is in by then.
  Sdk().SetCreateNetworkNameListener([queue, weak = w_.get_weak()] {
    queue.TryEnqueue([weak] {
      if (auto self = weak.get()) {
        self->login().ShowNameCheck();
        self->login().ValidateCreateForm();
      }
    });
  });

  // resend-code hold: re-enable the resend button after the sdk's hold, the
  // same on every app (urnet::defaultVerifyResendSettings)
  resendCooldownTimer_ = queue.CreateTimer();
  const auto resend = urnet::defaultVerifyResendSettings();
  resendCooldownTimer_.Interval(
      std::chrono::milliseconds(resend ? resend->resend_hold_millis : 0));
  resendCooldownTimer_.IsRepeating(false);
  resendCooldownTimer_.Tick([weak = w_.get_weak()](auto const&, auto const&) {
    if (auto self = weak.get()) self->ResendCodeButton().IsEnabled(true);
  });

  // the sign-up steps' controls while a call runs or a wait holds Continue
  signUpTimer_ = queue.CreateTimer();
  signUpTimer_.Interval(std::chrono::seconds(1));
  signUpTimer_.IsRepeating(true);
  signUpTimer_.Tick([weak = w_.get_weak()](auto const&, auto const&) {
    if (auto self = weak.get()) {
      self->login().RefreshSignUpControls();
      self->login().StartSignUpTimer();
    }
  });

  // rate-limit countdown on the verify and reset steps
  rateLimitTimer_ = queue.CreateTimer();
  rateLimitTimer_.Interval(std::chrono::seconds(1));
  rateLimitTimer_.IsRepeating(true);
  rateLimitTimer_.Tick([weak = w_.get_weak()](auto const&, auto const&) {
    if (auto self = weak.get()) self->login().RefreshRateLimits();
  });

  // Finish signing in's hold after in_progress or retry_shortly: drawn again
  // when it ends
  finishSignInTimer_ = queue.CreateTimer();
  finishSignInTimer_.IsRepeating(false);
  finishSignInTimer_.Tick([weak = w_.get_weak()](auto const&, auto const&) {
    if (auto self = weak.get()) self->login().RenderFinishSignIn();
  });

  w_.AccountSignInBackButton().Click([weak = w_.get_weak()](auto const&, auto const&) {
    auto self = weak.get();
    if (!self) return;
    if (const auto closed = self->login().accountSignInClosed_) closed(false);
  });

  // window-level acknowledgements (the account menu's referral copy)
  snackbar_ = std::make_unique<urnw::kit::Snackbar>(w_.AccountSnackbar(), queue);

  // The signed-out notice's own close button takes its slot too, so the
  // column ApplyLoginLayout measures keeps no gap for a closed bar.
  w_.LoginNotice().Closed([weak = w_.get_weak()](auto const&, auto const&) {
    if (auto self = weak.get()) self->LoginNotice().Visibility(Visibility::Collapsed);
  });

  // the hero carousel; ApplyStrings has already run, so paint its first slide
  carousel_ = std::make_unique<urnw::LoginCarousel>(w_.LoginCarouselHost(), queue);
  carousel_->ApplyStrings();

  // Keep the sign-in affordances on screen (see ApplyLoginLayout). Both hooks
  // are needed: the ScrollViewer tells us how much room there is, and the panel
  // tells us how much the content wants — which changes with the window WIDTH
  // as the terms sentence and the error line re-wrap, not only with its height.
  w_.LoginRoot().SizeChanged([weak = w_.get_weak()](auto const&, auto const&) {
    if (auto self = weak.get()) self->login().ApplyLoginLayout();
  });
  w_.LoginPanel().SizeChanged([weak = w_.get_weak()](auto const&, auto const&) {
    if (auto self = weak.get()) self->login().ApplyLoginLayout();
  });
  ApplyLoginLayout();
  // a new account's saved sign-in found at launch (owner decision 10)
  RenderFinishSignIn();
  InitializeTeamSignIn();
}

// THE THREE AFFORDANCES THE OWNER ASKED FOR BY NAME — Sign in with Seedphrase,
// Create Instant Account and Change Network API — MUST BE REACHABLE WITHOUT
// SCROLLING. They are the last three things on the initial step, so they are
// the first three things a too-tall column loses, and the carousel's fixed
// 200px slot was enough on its own to lose all three: at the ~480x760 default
// and still at 1300x800, they sat below the fold.
//
// The fix is an order of precedence rather than a magic number. The affordances
// are content and get their height first; the carousel is the hero and takes
// whatever is left, down to nothing. Everything is measured, so it holds at
// window sizes nobody tried — which matters here because the shell PERSISTS
// window placement, so "correct at the default" is not correct.
void LoginPage::ApplyLoginLayout() {
  auto root = w_.LoginRoot();
  auto panel = w_.LoginPanel();
  auto host = w_.LoginCarouselHost();
  if (!root || !panel || !host) return;
  // Only the initial step owns this panel; the later steps collapse it.
  if (panel.Visibility() != Visibility::Visible) return;
  if (inLayoutPass_) return;  // re-entrancy: setting a height raises SizeChanged

  const double viewport =
      root.ViewportHeight() > 0 ? root.ViewportHeight() : root.ActualHeight();
  if (viewport <= 0) return;

  // What the column needs WITHOUT the hero, from the children's DESIRED sizes
  // and NOT from panel.ActualHeight() - host.ActualHeight().
  //
  // The ActualHeight form is the obvious one and it is a layout cycle: both
  // terms move while the pass this runs inside is still settling, so `rest`
  // jittered, `want` jittered with it, and every SizeChanged set a new height
  // that provoked the next. XAML caught it exactly as it should —
  // "Layout cycle detected. Layout could not complete." — and took the process
  // with it on the first resize. Desired sizes of the OTHER children do not
  // depend on what the hero's height is, so this converges in one pass.
  const double spacing = panel.Spacing();
  double rest = 0;
  int visibleOthers = 0;
  for (auto const& child : panel.Children()) {
    auto element = child.try_as<FrameworkElement>();
    if (!element || element.Visibility() != Visibility::Visible) continue;
    if (element == host.try_as<FrameworkElement>()) continue;
    rest += element.DesiredSize().Height;
    ++visibleOthers;
  }
  if (visibleOthers == 0 || rest <= 0) return;  // nothing measured yet

  const double margins = panel.Margin().Top + panel.Margin().Bottom;
  const double hostMargins = host.Margin().Top + host.Margin().Bottom;
  // gaps between the others, plus the one the hero would add
  const double gaps = spacing * visibleOthers;
  double want = viewport - rest - gaps - margins - hostMargins;
  if (want < 0) want = 0;
  if (want > kCarouselMaxHeight) want = kCarouselMaxHeight;

  // A sliver of globe with a headline crushed on top of it is worse than no
  // hero at all, so below the floor it goes away entirely — collapsing it, not
  // just zeroing it, because a Grid does not clip and a zero-height slot would
  // spill its headline over the field below. Hysteresis between the two
  // thresholds: hiding the slot also removes its StackPanel gap, which gives
  // `want` back more than the gap is worth and would otherwise flap.
  const bool showing = host.Visibility() == Visibility::Visible;
  const bool show = !accountSignInClosed_ &&
                    (showing ? (want >= kCarouselMinHeight) : (want >= kCarouselShowHeight));

  inLayoutPass_ = true;
  if (showing != show) host.Visibility(show ? Visibility::Visible : Visibility::Collapsed);
  // Epsilon, so an unchanged answer does not write the property at all.
  if (show && std::abs(host.Height() - want) > 0.5) host.Height(want);
  inLayoutPass_ = false;
  UpdateCarouselRunning();
}

void LoginPage::SetPresentationActive(bool active) {
  // Off the screen, the sign-in screen's opening is over. The next one's rows
  // are drawn now, while nobody looks, and ask the server once it shows.
  if (presentationActive_ && !active) signInMethods_.Close();
  presentationActive_ = active;
  UpdateCarouselRunning();
  ShowSignInMethods(signInShows_);
}

void LoginPage::ShowSignInMethods(bool shows) {
  signInShows_ = shows;
  if (!shows) {
    signInMethods_.Close();
    return;
  }
  signInMethods_.Follow(Sdk(), [queue = w_.DispatcherQueue(), weak = w_.get_weak()] {
    queue.TryEnqueue([weak] {
      if (auto self = weak.get()) self->login().RenderSsoStack();
    });
  });
  if (presentationActive_) signInMethods_.Start();
  RenderSsoStack();
}

// Only the initial step shows the carousel; the later steps collapse the whole
// panel, and a short window collapses the slot itself (ApplyLoginLayout). In
// any of those cases the timer would be animating a tree nobody can see.
void LoginPage::UpdateCarouselRunning() {
  if (!carousel_) return;
  const bool slotVisible = w_.LoginCarouselHost() &&
                           w_.LoginCarouselHost().Visibility() == Visibility::Visible;
  carousel_->SetActive(presentationActive_ && loginStep_ == LoginStep::Initial &&
                       slotVisible);
}

// ---- strings ---------------------------------------------------------------

void LoginPage::ApplyStrings() {
  // sign in — initial. The login stack rule every app follows (ur.io
  // ConnectDialog is the reference): the full-width pills (the single sign-on
  // stack, Google, Apple, Microsoft and X, then Create Instant Account), then
  // the other ways in as square icon tiles four per row, then a bare centred
  // "or" and the email / phone field with its URTextInputLabel above it. The
  // stack is the sdk's default until the screen shows (ShowSignInMethods); its
  // buttons carry their own labels and names (SsoButton).
  for (auto& button : ssoButtons_) button.ApplyStrings();
  RenderSsoStack();
  w_.InstantAccountButton().Content(LocBox("create_instant_account"));
  w_.AccountSignInBackButton().Content(LocBox("back"));
  w_.AccountSignInHeading().Text(Loc("account_sign_in_title"));
  w_.AccountSignInText().Text(Loc(accountSignInWhyKey_));
  // The tiles carry a one-word caption; the sentence each stands for is their
  // UIA name (ApplySignInAutomationNames). Secret key is the seedphrase sign-in
  // (macOS LoginSeedphrase); Auth code is SdkHost::LoginWithCode.
  w_.SeedphraseTileText().Text(Loc("login_tile_secret_key"));
  w_.AuthCodeButtonText().Text(Loc("auth_code"));
  w_.BittensorSignInText().Text(Loc("bittensor"));
  w_.SolanaSignInText().Text(Loc("solana"));
  w_.OrDivider().Text(Loc("or"));
  w_.EmailLabel().Text(Loc("user_auth_label"));
  w_.EmailBox().PlaceholderText(Loc("user_auth_input_placeholder"));
  w_.GetStartedButton().Content(LocBox("get_started"));
  // bottom-left, quiet text: sign in through the browser with a pasted code
  // (OnSignInWithBrowser), or point the client at another network API
  w_.BrowserSignInLink().Content(
      winrt::box_value(Adv("adv_sign_in_browser", L"Sign in with browser")));
  w_.NetworkServerLink().Content(LocBox("change_network_api"));
  // where an earlier sign-in left something on this computer (LeftDataPane.h)
  w_.LeftDataLink().Content(LocBox("left_data_erase"));
  // optional: where the user connects from, which only picks how the app
  // reaches URnetwork (ConnectionRegion.h); the picker is the window's
  ShowConnectingFrom(connectingFrom_);
  // MainWindow calls ApplyStrings BEFORE Initialize, so on the first pass there
  // is no carousel yet; Initialize paints it once it exists.
  if (carousel_) carousel_->ApplyStrings();

  ApplySignInAutomationNames();

  // sign in — seedphrase step
  w_.SeedphraseBackButton().Content(LocBox("back"));
  w_.SeedphraseHeading().Text(Loc("sign_in_with_seedphrase"));
  w_.SeedphraseBox().PlaceholderText(Loc("seedphrase_paste_hint"));
  w_.SeedphraseSubmitButton().Content(LocBox("sign_in"));

  // sign in — instant account step
  w_.InstantBackButton().Content(LocBox("back"));
  w_.InstantHeading().Text(Loc("create_instant_account"));
  w_.InstantExplanationText().Text(Loc("instant_account_explainer"));
  urnw::SetTermsMarkerText(w_.InstantTermsText(), urnw::Localized("terms_checkbox"), 12);
  w_.InstantProductUpdatesCheck().Content(LocBox("periodic_product_updates"));
  // after SetTermsMarkerText: it is the inlines that call built which get put
  // back into the content view (see PairTermsLabel)
  urnw::PairTermsLabel(w_.InstantTermsCheck(), w_.InstantTermsText());
  w_.InstantCreateButton().Content(LocBox("create_account_2"));

  // sign in — password step
  w_.PasswordBackButton().Content(LocBox("back"));
  w_.PasswordHeading().Text(Loc("its_nice_to_see_you_again"));
  w_.PasswordBox().Header(LocBox("password_label"));
  w_.SignInButton().Content(LocBox("sign_in"));
  w_.ForgotPasswordLabel().Text(Loc("forgot_password"));
  w_.ForgotResetButton().Content(LocBox("reset_it"));

  // sign in — create network step
  w_.CreateBackButton().Content(LocBox("back"));
  w_.CreateHeading().Text(Loc("join_urnetwork"));
  w_.WalletCreateNote().Text(Loc("wallet_needs_network"));
  w_.CreateNameBox().Header(LocBox("network_name_label"));
  w_.CreateNameBox().PlaceholderText(Loc("enter_a_name_for_your_network"));
  w_.CreateNameStatusText().Text(Loc("network_name_length_error"));
  w_.CreatePasswordBox().Header(LocBox("password_label"));
  w_.CreatePasswordHint().Text(Loc("password_must_be_at_least_12_characters_long"));
  // tappable terms / privacy links inside the checkbox label
  urnw::SetTermsMarkerText(w_.TermsText(), urnw::Localized("terms_checkbox"), 12);
  w_.ProductUpdatesCheck().Content(LocBox("periodic_product_updates"));
  urnw::PairTermsLabel(w_.TermsCheck(), w_.TermsText());
  w_.BonusCodeBox().Header(LocBox("bonus_referral_code_label"));
  w_.BonusCodeBox().PlaceholderText(Loc("enter_a_bonus_referral_code"));
  w_.CreateButton().Content(LocBox("continue_txt"));

  // sign in — verify step
  w_.VerifyBackButton().Content(LocBox("back"));
  w_.VerifyHeading().Text(Loc("login_verify_header"));
  w_.VerifyExplanationText().Text(Loc("verify_explanation"));
  w_.VerifyCodeBox().Header(LocBox("verify_input_label"));
  w_.VerifyButton().Content(LocBox("verify"));
  w_.DontSeeItLabel().Text(Loc("dont_see_it"));
  w_.ResendCodeButton().Content(LocBox("resend_verify_code"));

  // sign in — password reset step
  w_.ResetBackButton().Content(LocBox("back"));
  w_.ResetHeading().Text(Loc("forgot_password"));
  w_.ResetSpamNote().Text(Loc("you_may_need_to_your_check_spam_folder_or"));
  w_.SendResetButton().Content(LocBox("send_reset_link_2"));
}

// The tiles' content is an icon over a caption, not a string, so
// ContentControl derives NO name from it and UIA announced each as an unnamed
// button. A tile's caption is deliberately one word ("Bittensor"); the name is
// the whole sentence. The single sign-on pills name themselves (SsoButton).
void LoginPage::ApplySignInAutomationNames() {
  Automation::AutomationProperties::SetName(w_.SeedphraseSignInButton(),
                                            Loc("sign_in_with_seedphrase"));
  Automation::AutomationProperties::SetName(w_.AuthCodeButton(),
                                            Loc("auth_code_login_button_text"));
  Automation::AutomationProperties::SetName(w_.BittensorSignInButton(),
                                            Loc("bittensor_sign_in"));
  Automation::AutomationProperties::SetName(w_.SolanaSignInButton(),
                                            Loc("solana_sign_in"));
}

// ---- window-level calls ----------------------------------------------------

// "This app is not carrying traffic, and here is why." The message is composed
// by SdkHost and is already a complete sentence in the app's own words — it is
// NOT from the localization store, which is why nothing is looked up here and
// why this adds no new store key.
void LoginPage::ShowModeNotice(hstring const& message, bool failed) {
  if (!snackbar_ || message.empty()) return;
  snackbar_->Show(message, failed ? InfoBarSeverity::Error
                                  : InfoBarSeverity::Informational);
}

void LoginPage::ResetToInitialStep() {
  // Anything that resets the flow — a sign-out, a network-server switch —
  // must not leave a seedphrase behind in the field for the next person at
  // this machine, or for anything reading the UIA tree.
  ClearSeedphraseField();
  // nor an earlier sign-out's notice: the window shows this sign-out's after
  // the reset, and a server switch has none
  HideSignedOutNotice();
  // the sign-up steps start over: their calls' late answers are SdkHost's
  createFlow_->Reset();
  verifyFlow_->Reset();
  instantFlow_->Reset();
  DropWaitingSeedphrase();
  ShowLoginStep(LoginStep::Initial);
  // a server switch is another space, with its own connection region
  RefreshConnectingFrom();
}

// An InfoBar at the top of the initial step, in the page's Informational
// notice style. Collapsed while closed (MainWindow.xaml), so the hero keeps
// the height ApplyLoginLayout gives it; opening it makes the column taller,
// and the panel's SizeChanged takes that from the hero.
void LoginPage::ShowSignedOutNotice(hstring const& message) {
  auto notice = w_.LoginNotice();
  notice.Severity(InfoBarSeverity::Informational);
  notice.Message(message);
  notice.Visibility(Visibility::Visible);
  notice.IsOpen(true);
}

void LoginPage::HideSignedOutNotice() {
  auto notice = w_.LoginNotice();
  notice.IsOpen(false);
  notice.Visibility(Visibility::Collapsed);
}

// ---- the account's sign-in on a device that stays signed in -----------------

void LoginPage::BeginAccountSignIn(const char* whyKey, std::function<void(bool kept)> closed) {
  accountSignInClosed_ = std::move(closed);
  accountSignInWhyKey_ = whyKey;
  w_.AccountSignInText().Text(Loc(whyKey));
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().BeginAccountSignIn([queue, weak](std::string outcome) {
    queue.TryEnqueue([weak, outcome = std::move(outcome)] {
      if (auto self = weak.get()) self->login().OnAccountSignIn(outcome);
    });
  });
  urnw::App().teamSignIn().SetScreen(true);
  SetInitialLoginError(hstring());
  ResetToInitialStep();
  w_.AccountSignInBackButton().Focus(FocusState::Programmatic);
}

void LoginPage::EndAccountSignIn() {
  if (!accountSignInClosed_) return;
  accountSignInClosed_ = nullptr;
  // the device stays signed in, so nothing of an attempt stays
  if (Sdk().IsLoggedIn()) urnw::App().teamSignIn().SetScreen(false);
  Sdk().EndAccountSignIn();
  // one that was in the browser answers nothing any more
  if (walletSignInInFlight_) {
    walletSignInInFlight_ = false;
    SetWalletSignInEnabled(true);
  }
  SetInitialLoginError(hstring());
  ResetToInitialStep();
}

void LoginPage::OnAccountSignIn(std::string const& outcome) {
  if (!accountSignInClosed_) return;
  if (outcome == urnet::AccountSignInKept) {
    const auto closed = accountSignInClosed_;
    closed(true);
    return;
  }
  ShowLoginErrorFor(loginStep_, Loc(outcome == urnet::AccountSignInOtherAccount
                                        ? "account_sign_in_other_account"
                                        : "account_sign_in_not_kept"));
}

// ---- Finish signing in (owner decision 10) ----------------------------------

void LoginPage::RenderFinishSignIn() {
  const bool offer =
      !accountSignInClosed_ &&
      newaccount::OffersFinishSigningIn(Sdk().HasUnregisteredSignIn(), Sdk().IsLoggedIn());
  w_.FinishSignInPanel().Visibility(offer ? Visibility::Visible : Visibility::Collapsed);
  if (!offer) {
    finishSignInError_ = hstring();
    return;
  }
  w_.FinishSignInText().Text(Loc(newaccount::kFinishSigningInNoticeKey));
  w_.FinishSignInButton().Content(winrt::box_value(Loc(newaccount::kFinishSigningInKey)));
  const auto now = std::chrono::steady_clock::now();
  w_.FinishSignInButton().IsEnabled(!finishingSignIn_ && finishSignInGate_.IsOpen(now));
  w_.FinishSignInErrorText().Text(finishSignInError_);
  w_.FinishSignInErrorText().Visibility(finishSignInError_.empty() ? Visibility::Collapsed
                                                                  : Visibility::Visible);
}

void LoginPage::OnFinishSignIn(IInspectable const&, RoutedEventArgs const&) {
  if (finishingSignIn_ || !finishSignInGate_.IsOpen(std::chrono::steady_clock::now())) return;
  finishingSignIn_ = true;
  finishSignInError_ = hstring();
  // a new account's sign-in goes on to onboarding, as its sign-up would have:
  // armed before the call, since the signed-in state can reach the window
  // ahead of this answer (NewAccountSignIn.h)
  const bool onboards = newaccount::OnboardsAfterFinish(Sdk().UnregisteredSignInIsNewAccount());
  if (onboards) newNetworkPending_ = true;
  RenderFinishSignIn();
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  // only the client step, with the kept token: never the sign-up again
  Sdk().RetryRegistration([queue, weak, onboards](urnw::AuthResult r) {
    queue.TryEnqueue([weak, r, onboards] {
      auto self = weak.get();
      if (!self) return;
      auto& page = self->login();
      page.finishingSignIn_ = false;
      if (!r.ok && onboards) page.newNetworkPending_ = false;
      if (!r.ok) {
        // by the sdk's kind of the client step's failure, else a refusal's
        // words with the client step's line, never the call's text
        const auto now = std::chrono::steady_clock::now();
        page.finishSignInGate_.Note(r.failure, now);
        const char* key = newaccount::FinishLineKey(r.failure.kind);
        page.finishSignInError_ =
            *key ? Loc(key)
                 : page.SignInFailureLine(r.error, r.refusalText, Loc(newaccount::kClientFailedKey),
                                          r.signInFailureKind);
        if (const int64_t wait = page.finishSignInGate_.RemainingMillis(now); wait > 0) {
          page.finishSignInTimer_.Interval(std::chrono::milliseconds(wait));
          page.finishSignInTimer_.Start();
        }
      }
      // signed in: the auth state relay swaps the panel for the home view
      page.RenderFinishSignIn();
    });
  });
}

// The one place the credential field is emptied, so every caller gets the same
// treatment. TextBox has no "zero the backing buffer" API — the hstring it
// holds is immutable and refcounted — so replacing the value is the whole of
// what is available here.
void LoginPage::ClearSeedphraseField() {
  if (w_.SeedphraseBox()) w_.SeedphraseBox().Text(L"");
}

void LoginPage::ShowErrorOnCurrentStep(std::string const& error) {
  ShowLoginErrorFor(loginStep_, MapAuthErrorForDisplay(error));
  w_.NoteReachFailure(error);
}

void LoginPage::ShowConnectingFrom(std::string const& stored) {
  connectingFrom_ = stored;
  const hstring text{std::wstring{urnw::Localized(urnw::connection_region::kConnectingFromKey)} +
                     L": " + std::wstring{urnw::RegionLabel(stored)} + L" \u25BE"};
  w_.ConnectingFromLink().Content(winrt::box_value(text));
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(w_.ConnectingFromLink(),
                                                                       text);
}

winrt::fire_and_forget LoginPage::RefreshConnectingFrom() {
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  urnw::SdkHost* const sdk = &Sdk();
  co_await winrt::resume_background();
  const std::string stored = sdk->GetIngressCountryCode().value_or("");
  queue.TryEnqueue([weak, stored] {
    if (auto self = weak.get()) self->login().ShowConnectingFrom(stored);
  });
}

bool LoginPage::ConsumeNewNetwork() {
  const bool pending = newNetworkPending_;
  newNetworkPending_ = false;
  verifyIsNewNetwork_ = false;
  return pending;
}

winrt::fire_and_forget LoginPage::OpenGuestConversion(std::function<void(bool done)> onClosed,
                                                      std::string codeUserAuth) {
  if (w_.sheetOpen()) co_return;  // only one ContentDialog can show at a time
  auto self = w_.get_strong();

  auto weak = w_.get_weak();
  auto done = std::make_shared<bool>(false);
  guestConversionSheet_ = urnw::GuestConversionSheet::Create(
      self->Content().XamlRoot(), Sdk(), Balance(), [weak, done] {
        *done = true;
        if (auto self = weak.get()) {
          self->login().snackbar_->Show(Loc("sign_in_method_added_successfully"),
                                        InfoBarSeverity::Success);
        }
      },
      codeUserAuth);
  w_.SetSheetOpen(true);
  try {
    co_await guestConversionSheet_->Dialog().ShowAsync();
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("guest conversion sheet: {} (0x{:08x})",
                   urnw::Narrow(std::wstring{e.message()}),
                   static_cast<uint32_t>(e.code()));
  } catch (std::exception const& e) {
    urnw::LogError("guest conversion sheet: {}", e.what());
  }
  w_.SetSheetOpen(false);
  self->login().guestConversionSheet_.reset();
  // after the sheet gate is released: the continuation may open the checkout
  if (onClosed) onClosed(*done);
}

// ---- sign-in flow ----------------------------------------------------------
// macOS Authenticate/** parity: the initial step discovers the account for a
// user auth (authLogin), then routes to the password, create-network or verify
// step. The wallet buttons and the auth-code login stay on the initial step.

void LoginPage::ShowLoginStep(LoginStep step) {
  // the password from a sign-up is held for its code step alone
  if (loginStep_ == LoginStep::Verify && step != LoginStep::Verify) Sdk().DropSignUpPassword();
  loginStep_ = step;
  const bool switching = switchingNetwork_ && step == LoginStep::Initial;
  w_.NetworkSwitchPanel().Visibility(switching ? Visibility::Visible : Visibility::Collapsed);
  w_.LoginPanel().Visibility(step == LoginStep::Initial && !switching ? Visibility::Visible
                                                                      : Visibility::Collapsed);
  w_.PasswordPanel().Visibility(step == LoginStep::Password ? Visibility::Visible
                                                            : Visibility::Collapsed);
  w_.CreatePanel().Visibility(step == LoginStep::Create ? Visibility::Visible
                                                        : Visibility::Collapsed);
  w_.VerifyPanel().Visibility(step == LoginStep::Verify ? Visibility::Visible
                                                        : Visibility::Collapsed);
  w_.ResetPanel().Visibility(step == LoginStep::Reset ? Visibility::Visible
                                                      : Visibility::Collapsed);
  w_.SeedphrasePanel().Visibility(step == LoginStep::Seedphrase ? Visibility::Visible
                                                                : Visibility::Collapsed);
  w_.InstantPanel().Visibility(step == LoginStep::Instant ? Visibility::Visible
                                                          : Visibility::Collapsed);
  w_.TeamSignInPanel().Visibility(step == LoginStep::Team ? Visibility::Visible
                                                          : Visibility::Collapsed);
  UpdateCarouselRunning();
  const bool account = static_cast<bool>(accountSignInClosed_);
  w_.AccountSignInHead().Visibility(account ? Visibility::Visible : Visibility::Collapsed);
  for (const FrameworkElement& other :
       {w_.InstantAccountButton().as<FrameworkElement>(), w_.NetworkServerLink().as<FrameworkElement>()}) {
    other.Visibility(account ? Visibility::Collapsed : Visibility::Visible);
  }
  if (step == LoginStep::Initial) ApplyLoginLayout();
  // a kept token whose client step never went through: Finish signing in
  if (step == LoginStep::Initial) RenderFinishSignIn();
  // the create form's referral code field lives while the form shows
  if (step != LoginStep::Create) CloseBonusEntry();
  RenderTeamSignIn();
}

// The initial step shows android's URInlineErrorText - a line of Red400 body
// text under the buttons - rather than an InfoBar. The later steps still use
// InfoBars; they are not part of the login-parity port.
void LoginPage::SetInitialLoginError(hstring const& message) {
  if (message.empty()) {
    w_.LoginErrorText().Text(L"");
    w_.LoginErrorText().Visibility(Visibility::Collapsed);
    return;
  }
  w_.LoginErrorText().Text(message);
  w_.LoginErrorText().Visibility(Visibility::Visible);
  // the fact, never the text: an error can carry server words
  LogInfo("login: sign-in error line shown on the initial step");
  // The line sits under Get started — below the fold at compact heights, and a
  // sign-in error the user cannot see reads as "nothing happened" (measured: a
  // failed browser sso return at 500x600 showed no trace of why). Deferred to
  // the next tick (ProviderLocationsSheet's selection scroll is the same
  // shape) AND forced through a layout first: the line was made visible THIS
  // tick, so its bounds do not exist until the pending layout runs — a bare
  // StartBringIntoView, synchronous or enqueued ahead of that pass, has
  // nothing to measure and does nothing (measured: UIA reported the set line
  // off-screen with no rect at exactly this size).
  if (auto queue = w_.DispatcherQueue()) {
    // Weak, like every sibling tick in this file: a late completion on a queue
    // that is draining at quit must find nothing and do nothing (the tray-quit
    // crash was exactly that), and an exception that reaches XAML ends the
    // process - a failed scroll must never become one.
    queue.TryEnqueue([weak = w_.get_weak()] {
      auto self = weak.get();
      if (!self) return;
      try {
        auto line = self->LoginErrorText();
        line.UpdateLayout();
        line.StartBringIntoView();
      } catch (winrt::hresult_error const& e) {
        LogWarn("login: could not scroll the error line into view: {}",
                urnw::Narrow(std::wstring{e.message()}));
      }
    });
  }
}

void LoginPage::ShowLoginErrorFor(LoginStep step, hstring const& message) {
  auto show = [&message](InfoBar const& bar) {
    bar.Severity(InfoBarSeverity::Error);
    bar.Message(message);
    bar.IsOpen(true);
  };
  // the seedphrase / instant steps use android's URInlineErrorText, like the
  // initial step, rather than an InfoBar
  auto showInline = [&message](TextBlock const& line) {
    line.Text(message);
    line.Visibility(message.empty() ? Visibility::Collapsed : Visibility::Visible);
  };
  switch (step) {
    case LoginStep::Password: show(w_.PasswordError()); break;
    case LoginStep::Create: show(w_.CreateError()); break;
    case LoginStep::Verify: show(w_.VerifyInfo()); break;
    case LoginStep::Reset: show(w_.ResetInfo()); break;
    case LoginStep::Seedphrase: showInline(w_.SeedphraseErrorText()); break;
    case LoginStep::Instant: showInline(w_.InstantErrorText()); break;
    default: SetInitialLoginError(message); break;
  }
}

// Get started is enabled by the sdk's one rule for the field on every app
// (urnet::classifyUserAuth): an email address, a phone number, or a phone
// number in a format the login does not send, for which it says how to write
// it. Empty or other text keeps it disabled. The app's own rule (an "@", or 7
// digits) enabled it for "abc", and then Get started did nothing.
std::string LoginPage::TypedUserAuth() const {
  return TrimWhitespace(urnw::Narrow(w_.EmailBox().Text().c_str()));
}

void LoginPage::UpdateGetStartedEnabled() {
  const std::string value = TrimWhitespace(urnw::Narrow(w_.EmailBox().Text().c_str()));
  const auto classification = urnet::classifyUserAuth(value);
  w_.GetStartedButton().IsEnabled(classification && classification->can_continue &&
                                  !discoveringLogin_);
}

void LoginPage::OnUserAuthChanged(IInspectable const&, TextChangedEventArgs const&) {
  UpdateGetStartedEnabled();
  SetInitialLoginError(hstring());
  RenderTeamSignIn();
}

void LoginPage::OnGetStarted(IInspectable const&, RoutedEventArgs const&) {
  const std::string userAuth = TrimWhitespace(urnw::Narrow(w_.EmailBox().Text().c_str()));
  const auto classification = urnet::classifyUserAuth(userAuth);
  if (discoveringLogin_ || !classification || !classification->can_continue) return;
  if (classification->continue_shows_phone_format) {
    // a phone number in a format the login does not send, such as
    // "(555) 123-4567": say how to write it instead of sending it
    SetInitialLoginError(Loc("user_auth_phone_format"));
    return;
  }
  discoveringLogin_ = true;
  w_.GetStartedButton().IsEnabled(false);
  SetInitialLoginError(hstring());
  // beside the usual next step, which doesn't wait for it
  urnw::App().teamSignIn().Look(userAuth);

  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().StartLogin(userAuth, [queue, weak](urnw::LoginRouting routing) {
    queue.TryEnqueue([weak, routing = std::move(routing)] {
      if (auto self = weak.get()) self->login().ApplyLoginRouting(routing);
    });
  });
}

void LoginPage::ApplyLoginRouting(urnw::LoginRouting const& routing) {
  discoveringLogin_ = false;
  UpdateGetStartedEnabled();
  switch (routing.route) {
    case urnw::LoginRoute::Login:
      // the auth state relay swaps the panel for the home view
      break;
    case urnw::LoginRoute::Password:
      loginUserAuth_ = routing.userAuth;
      w_.PasswordEmailText().Text(H(loginUserAuth_));
      w_.PasswordBox().Password(L"");
      w_.PasswordError().IsOpen(false);
      ShowLoginStep(LoginStep::Password);
      w_.PasswordBox().Focus(FocusState::Programmatic);
      break;
    case urnw::LoginRoute::Create:
      EnterCreateStep(routing.userAuth, CreateMode::Password);
      break;
    case urnw::LoginRoute::Verify:
      EnterVerifyStep(routing.userAuth);
      break;
    case urnw::LoginRoute::IncorrectAuth:
      // the account exists under another sign-in method
      ShowLoginErrorFor(LoginStep::Initial,
                        hstring{urnw::Format("login_error_auth_allowed",
                                             urnw::Widen(routing.authAllowed))});
      break;
    case urnw::LoginRoute::Error:
    default:
      // the server's words for a refusal, else this step's line, never the
      // call's own error (SignInFailureLine)
      ShowLoginErrorFor(LoginStep::Initial,
                        SignInFailureLine(routing.error, routing.refusalText,
                                          Loc("there_was_an_error_logging_in"),
                                          routing.signInFailureKind));
      w_.NoteReachFailure(routing.error);
      break;
  }
}

void LoginPage::OnLoginBack(IInspectable const& sender, RoutedEventArgs const&) {
  IInspectable tagValue{nullptr};
  if (auto element = sender.try_as<FrameworkElement>()) tagValue = element.Tag();
  const auto tag = winrt::unbox_value_or<hstring>(tagValue, L"initial");
  ShowLoginStep(tag == L"password" && !loginUserAuth_.empty() ? LoginStep::Password
                                                              : LoginStep::Initial);
}

void LoginPage::OnPasswordKeyDown(IInspectable const&,
                                  Input::KeyRoutedEventArgs const& args) {
  if (args.Key() == winrt::Windows::System::VirtualKey::Enter) {
    OnSignIn(nullptr, nullptr);
  }
}

void LoginPage::OnSignIn(IInspectable const&, RoutedEventArgs const&) {
  const std::string password = urnw::Narrow(w_.PasswordBox().Password().c_str());
  if (loginUserAuth_.empty() || password.empty()) return;
  w_.PasswordError().IsOpen(false);
  w_.SignInButton().IsEnabled(false);

  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().LoginWithPassword(loginUserAuth_, password, [queue, weak](urnw::AuthResult r) {
    queue.TryEnqueue([weak, r] {
      auto self = weak.get();
      if (!self) return;
      self->SignInButton().IsEnabled(true);
      auto& page = self->login();
      if (r.verification_required) {
        // the account still needs its code — route into the verify step
        // instead of dead-ending on an info bar
        page.EnterVerifyStep(page.loginUserAuth_);
        if (!page.ShowVerifySendError(r.verify_send)) {
          self->VerifyInfo().Severity(InfoBarSeverity::Informational);
          self->VerifyInfo().Message(Loc("verification_code_sent"));
          self->VerifyInfo().IsOpen(true);
        }
      } else if (!r.ok && !r.error.empty()) {
        // the words the relay showed on this step just before
        // (SdkHost::RelayErrorOf): the server's for a wrong password, else
        // this step's line, never the call's own error
        page.ShowLoginErrorFor(LoginStep::Password,
                               page.SignInFailureLine(r.error, r.refusalText,
                                                      Loc("there_was_an_error_logging_in"),
                                                      r.signInFailureKind));
        self->NoteReachFailure(r.error);
      }
    });
  });
}

void LoginPage::OnForgotPassword(IInspectable const&, RoutedEventArgs const&) {
  if (loginUserAuth_.empty()) return;
  w_.ResetEmailText().Text(H(loginUserAuth_));
  w_.ResetInfo().IsOpen(false);
  w_.SendResetButton().IsEnabled(true);
  ShowLoginStep(LoginStep::Reset);
  // a rate limit from an earlier send for this account still holds; it is
  // shown again with the minutes left
  if (resetRateLimitUserAuth_ != loginUserAuth_) resetRateLimit_.Clear();
  const auto now = urnw::ResendCooldown::Clock::now();
  if (resetRateLimit_.Armed() && !resetRateLimit_.CanSend(now)) {
    resetRateLimitText_ =
        hstring{urnw::Plural("reset_link_rate_limited", resetRateLimit_.Minutes(now))};
    ShowLoginErrorFor(LoginStep::Reset, resetRateLimitText_);
  }
  RefreshRateLimits();
}

void LoginPage::OnSendResetLink(IInspectable const&, RoutedEventArgs const&) {
  if (sendingReset_ || loginUserAuth_.empty()) return;
  sendingReset_ = true;
  w_.SendResetButton().IsEnabled(false);
  w_.ResetInfo().IsOpen(false);

  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().SendPasswordResetLink(loginUserAuth_, [queue, weak](urnw::VerifySendNotice notice) {
    queue.TryEnqueue([weak, notice] {
      auto self = weak.get();
      if (!self) return;
      auto& page = self->login();
      page.sendingReset_ = false;
      self->SendResetButton().IsEnabled(true);
      if (page.ShowPasswordResetError(notice)) return;
      self->ResetInfo().Severity(InfoBarSeverity::Success);
      // "Reset link sent to" + the address it went to (the address is data)
      self->ResetInfo().Message(hstring{urnw::Localized("reset_link_sent_to") + L" " +
                                        urnw::Widen(page.loginUserAuth_)});
      self->ResetInfo().IsOpen(true);
    });
  });
}

bool LoginPage::ShowPasswordResetError(urnw::VerifySendNotice const& notice) {
  const auto now = urnw::ResendCooldown::Clock::now();
  resetRateLimit_.Start(notice, now);
  resetRateLimitUserAuth_ = loginUserAuth_;
  hstring message;
  switch (notice.kind) {
    case urnw::VerifySendNoticeKind::Sent:
      return false;
    case urnw::VerifySendNoticeKind::RateLimited:
      message = hstring{urnw::Plural(urnw::PasswordResetNoticeKey(notice), notice.minutes)};
      break;
    case urnw::VerifySendNoticeKind::SendFailed:
      message = Loc(urnw::PasswordResetNoticeKey(notice));
      break;
    case urnw::VerifySendNoticeKind::ServerMessage:
      message = H(notice.message);
      break;
  }
  ShowLoginErrorFor(LoginStep::Reset, message);
  resetRateLimitText_ = message;
  if (resetRateLimit_.Armed()) {
    w_.SendResetButton().IsEnabled(false);
    StartRateLimitTimer();
  }
  return true;
}

// ---- create network (sign-up) ----

void LoginPage::EnterCreateStep(std::string const& userAuth, CreateMode mode,
                                std::string const& suggestedName) {
  // a sign-in that has no account isn't this device's
  if (accountSignInClosed_) {
    ShowLoginStep(LoginStep::Initial);
    ShowLoginErrorFor(LoginStep::Initial, Loc("account_sign_in_other_account"));
    return;
  }
  loginUserAuth_ = userAuth;
  createMode_ = mode;
  // a new create step's flow, for this identity
  createFlow_->Reset();
  createAnswer_ = urnw::AuthResult{};
  // wallet auth and an SSO id token are the same shape on this step: the
  // credential is already held by SdkHost, so all the form collects is a
  // network name and the terms consent.
  const bool walletMode = (mode == CreateMode::Wallet || mode == CreateMode::AuthJwt);
  // wallet mode: the wallet signature is the credential — name + terms only.
  w_.WalletCreateNote().Visibility(walletMode ? Visibility::Visible : Visibility::Collapsed);
  w_.CreateEmailText().Text(H(userAuth));
  w_.CreateEmailText().Visibility(mode == CreateMode::Password ? Visibility::Visible
                                                               : Visibility::Collapsed);
  w_.CreatePasswordBox().Visibility(walletMode ? Visibility::Collapsed : Visibility::Visible);
  w_.CreatePasswordHint().Visibility(walletMode ? Visibility::Collapsed : Visibility::Visible);
  w_.BonusAppliedChip().Visibility(Visibility::Collapsed);

  w_.CreateNameBox().Text(H(suggestedName));
  w_.CreatePasswordBox().Password(L"");
  w_.TermsCheck().IsChecked(false);
  w_.BonusCodeBox().Text(L"");
  w_.BonusStatusText().Text(L"");
  // the form starts over: a name checked on an earlier visit is checked again
  Sdk().SetCreateNetworkName(std::string());
  // A new X account's sign-up starts with the server's name for it (its
  // handle, or the closest free name): checked at once, as a typed name is,
  // and still the person's to change. The field's own edit, raised later,
  // reports the same name, which keeps its check.
  if (!suggestedName.empty()) Sdk().SetCreateNetworkName(suggestedName);
  ShowNameCheck();
  // a fresh form: a new referral code field, empty
  OpenBonusEntry();
  w_.CreateError().IsOpen(false);
  createFlow_->Open();
  if (createFlow_->FormHeld()) ShowWaitingCreateForm();
  ShowLoginStep(LoginStep::Create);
  RenderCreateStep();
  w_.CreateNameBox().Focus(FocusState::Programmatic);
}

void LoginPage::OnCreateNameChanged(IInspectable const&, TextChangedEventArgs const&) {
  w_.CreateError().IsOpen(false);
  // the sdk trims the name, debounces its check, and drops a check in flight
  // when the name changed
  Sdk().SetCreateNetworkName(urnw::Narrow(w_.CreateNameBox().Text().c_str()));
  ShowNameCheck();
  ValidateCreateForm();
}

// The sdk's name check, drawn with this app's strings (sdk network_name_check.go
// decides the state).
void LoginPage::ShowNameCheck() {
  auto const line = w_.CreateNameStatusText();
  const std::string state = Sdk().CreateNetworkNameCheck().state;
  if (state == urnet::NetworkNameCheckStateChecking) {
    kit::ApplySupportingText(line, hstring(), kit::ValidationState::Validating);
  } else if (state == urnet::NetworkNameCheckStateFailed) {
    // not a verdict on the name: Create stays usable (the server validates the
    // name at create) while the sdk re-runs the check
    kit::ApplySupportingText(line, Loc("network_name_check_failed"),
                             kit::ValidationState::NotChecked);
  } else if (state == urnet::NetworkNameCheckStateAvailable) {
    kit::ApplySupportingText(line, Loc("nice_this_network_name_is_available"),
                             kit::ValidationState::Valid);
  } else if (state == urnet::NetworkNameCheckStateUnavailable) {
    kit::ApplySupportingText(line, Loc("network_name_taken"), kit::ValidationState::Invalid);
  } else {
    // empty or too short
    kit::ApplySupportingText(line, Loc("network_name_length_error"),
                             kit::ValidationState::NotChecked);
  }
}

void LoginPage::OnCreatePasswordChanged(IInspectable const&, RoutedEventArgs const&) {
  w_.CreateError().IsOpen(false);
  ValidateCreateForm();
}

void LoginPage::OnTermsChanged(IInspectable const&, RoutedEventArgs const&) {
  w_.CreateError().IsOpen(false);
  ValidateCreateForm();
}

void LoginPage::OnBonusCodeChanged(IInspectable const&, TextChangedEventArgs const&) {
  // every edit goes to the sdk, which normalizes the code, waits out its check
  // delay, checks it online and drops a stale answer; the line follows its
  // snapshot (ApplyBonusEntry)
  if (bonusEntry_) bonusEntry_.setCode(urnw::Narrow(w_.BonusCodeBox().Text().c_str()));
}

void LoginPage::OnBonusCodeKeyDown(IInspectable const&, Input::KeyRoutedEventArgs const& args) {
  // Enter checks the code now, without waiting out the check delay, as Done
  // does on the other apps
  if (args.Key() == winrt::Windows::System::VirtualKey::Enter && bonusEntry_) {
    bonusEntry_.checkNow();
  }
}

void LoginPage::OpenBonusEntry() {
  CloseBonusEntry();
  // the check needs no session (the form has none yet), only the Api
  if (!Sdk().apiReady()) return;
  const uint32_t generation = bonusEntryGeneration_;
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  try {
    bonusEntry_ = urnet::newReferralCodeEntry(Sdk().api());
    bonusEntrySub_ = bonusEntry_.addListener(
        [queue, weak, generation](std::optional<urnet::ReferralCodeEntrySnapshot> entry) {
          // an sdk thread: only marshal
          if (!entry) return;
          queue.TryEnqueue([weak, generation, entry = std::move(*entry)] {
            auto self = weak.get();
            if (!self) return;
            auto& page = self->login();
            if (generation != page.bonusEntryGeneration_) return;  // a closed form's
            page.ApplyBonusEntry(entry);
          });
        });
  } catch (std::exception const& e) {
    LogWarn("login: the referral code field did not open: {}", e.what());
    CloseBonusEntry();
  }
}

void LoginPage::CloseBonusEntry() {
  ++bonusEntryGeneration_;  // a snapshot already queued for it is dropped
  bonusEntrySub_ = urnet::Sub{};
  if (bonusEntry_) bonusEntry_.close();
  bonusEntry_ = urnet::ReferralCodeEntry{};
}

void LoginPage::ApplyBonusEntry(urnet::ReferralCodeEntrySnapshot const& entry) {
  auto const line = w_.BonusStatusText();
  if (entry.verdict == urnet::ReferralCodeVerdictValid) {
    // referral royalty: the gold king-frog chip replaces the supporting line
    // (the same moment android/apple celebrate with the royal welcome)
    w_.BonusAppliedText().Text(Loc("referral_bonus_applied_2"));
    w_.BonusAppliedChip().Visibility(Visibility::Visible);
    line.Visibility(Visibility::Collapsed);
    return;
  }
  w_.BonusAppliedChip().Visibility(Visibility::Collapsed);
  line.Visibility(Visibility::Visible);
  if (entry.verdict == urnet::ReferralCodeVerdictCapped) {
    kit::ApplySupportingText(line, Loc("referral_code_capped"), kit::ValidationState::Invalid);
  } else if (entry.verdict == urnet::ReferralCodeVerdictInvalid) {
    kit::ApplySupportingText(line, Loc("invalid_referral_code"), kit::ValidationState::Invalid);
  } else if (entry.verdict == urnet::ReferralCodeVerdictCheckFailed) {
    // no verdict: the code still goes with create, where the server checks it,
    // so the line is a neutral note and not an error
    kit::ApplySupportingText(line, Loc("referral_code_check_failed"),
                             kit::ValidationState::NotChecked);
  } else {
    // unchecked (an empty field, or a code waiting out the check delay) or
    // checking: nothing to say yet
    kit::ApplySupportingText(line, hstring(), kit::ValidationState::NotChecked);
  }
}

void LoginPage::ValidateCreateForm() {
  const std::string password = urnw::Narrow(w_.CreatePasswordBox().Password().c_str());
  const bool passwordOk = createMode_ == CreateMode::Wallet ||
                          createMode_ == CreateMode::AuthJwt ||
                          // 12 characters, by the sdk's one rule on every app
                          urnet::passwordLongEnough(password);
  const bool termsOk = w_.TermsCheck().IsChecked() && w_.TermsCheck().IsChecked().Value();
  // a held form was sent already: its flow decides alone
  const bool formOk = createFlow_->FormHeld() ||
                      (Sdk().CreateNetworkNameCheck().allows_create && passwordOk && termsOk);
  w_.CreateButton().IsEnabled(formOk && createFlow_->CanContinue());
}

void LoginPage::OnCreateNetwork(IInspectable const&, RoutedEventArgs const&) {
  if (!createFlow_->CanContinue()) return;
  w_.CreateError().IsOpen(false);
  createFlow_->Continue();
  RenderCreateStep();
}

void LoginPage::SubmitCreate(std::function<void(signup::Answer)> done) {
  const std::string networkName =
      TrimWhitespace(urnw::Narrow(w_.CreateNameBox().Text().c_str()));
  const std::string password = urnw::Narrow(w_.CreatePasswordBox().Password().c_str());

  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  // every create is a new network, and a new network gets the onboarding flow
  auto answered = [queue, weak, done = std::move(done)](urnw::AuthResult r) {
    queue.TryEnqueue([weak, r, done] {
      auto self = weak.get();
      if (!self) return;
      auto& page = self->login();
      page.createAnswer_ = r;
      if (done) done(AnswerOf(r));
      if (r.verification_required) {
        page.verifyIsNewNetwork_ = true;
        page.EnterVerifyStep(page.loginUserAuth_);
        page.ShowVerifySendError(r.verify_send);
      } else if (!r.ok && !r.error.empty()) {
        self->NoteReachFailure(r.error);
      } else if (r.ok) {
        page.newNetworkPending_ = true;
      }
      // success: the auth state relay swaps the panel for the home view
      page.RenderCreateStep();
    });
  };

  // the marketing opt-out rides on the create call (absent = opted in)
  const bool productUpdates = w_.ProductUpdatesCheck().IsChecked() &&
                              w_.ProductUpdatesCheck().IsChecked().Value();
  Sdk().SetProductUpdatesOptOut(!productUpdates);

  urnw::CreateNetworkParams params;
  params.networkName = networkName;
  params.terms = w_.TermsCheck().IsChecked() && w_.TermsCheck().IsChecked().Value();
  if (createMode_ == CreateMode::Wallet) {
    params.useWalletAuth = true;
  } else if (createMode_ == CreateMode::AuthJwt) {
    params.useAuthJwt = true;
  } else {
    params.userAuth = loginUserAuth_;
    params.password = password;
  }
  // The code network create carries is the sdk's (create_code): the typed
  // code, normalized, unless its check said it is invalid or capped. A code
  // still waiting out its check, or whose check failed, goes along; the server
  // checks it again. Only a passed check used to send it, so a code submitted
  // within the check delay, or whose check failed, made an unreferred network.
  if (bonusEntry_) {
    if (const auto entry = bonusEntry_.getSnapshot(); entry && !entry->create_code.empty()) {
      params.referralCode = entry->create_code;
    }
  }
  Sdk().CreateNetwork(params, std::move(answered));
}

void LoginPage::RenderCreateStep() {
  const auto& flow = *createFlow_;
  RefreshSignUpControls();
  switch (flow.GetLine()) {
    case signup::Line::None: w_.CreateError().IsOpen(false); break;
    case signup::Line::AnswerWords: {
      // the server's words for a refusal (a single sign-on's, or its
      // provider's line), else this step's line (SignInFailureLine): the
      // device's once the network exists, never "error creating"
      const hstring generic = flow.GetState() == signup::State::Registering
                                  ? Loc(signup::LineKey(flow.GetStep(), signup::Line::DeviceFailed))
                                  : Loc("error_creating_network");
      if (createAnswer_.error.empty()) {
        w_.CreateError().IsOpen(false);
      } else {
        ShowLoginErrorFor(LoginStep::Create,
                          SignInFailureLine(createAnswer_.error, createAnswer_.refusalText, generic,
                                            createAnswer_.signInFailureKind));
      }
      break;
    }
    default:
      ShowLoginErrorFor(LoginStep::Create, Loc(signup::LineKey(flow.GetStep(), flow.GetLine())));
      break;
  }
  StartSignUpTimer();
}

void LoginPage::ResendCreate(std::function<void(signup::Answer)> done) {
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().ResendCreateNetwork([queue, weak, done = std::move(done)](urnw::AuthResult r) {
    queue.TryEnqueue([weak, r, done] {
      auto self = weak.get();
      if (!self) return;
      auto& page = self->login();
      page.createAnswer_ = r;
      if (done) done(AnswerOf(r));
      if (r.verification_required) {
        page.verifyIsNewNetwork_ = true;
        page.EnterVerifyStep(page.loginUserAuth_);
        page.ShowVerifySendError(r.verify_send);
      } else if (!r.ok && !r.error.empty()) {
        self->NoteReachFailure(r.error);
      } else if (r.ok) {
        page.newNetworkPending_ = true;
      }
      page.RenderCreateStep();
    });
  });
}

void LoginPage::RegisterDevice(signup::Step step, std::function<void(signup::Answer)> done) {
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  auto answered = [queue, weak, step, done = std::move(done)](urnw::AuthResult r) {
    queue.TryEnqueue([weak, step, r, done] {
      auto self = weak.get();
      if (!self) return;
      auto& page = self->login();
      switch (step) {
        case signup::Step::Create: page.createAnswer_ = r; break;
        case signup::Step::Verify:
          page.verifyAnswer_ = r;
          if (r.ok) self->SetSignUpPasswordRetired(page.passwordRetired_);
          break;
        case signup::Step::Instant:
          page.instantAnswerError_ = r.error;
          page.instantAnswerRefusalText_ = r.refusalText;
          page.instantAnswerSignInFailureKind_ = r.signInFailureKind;
          break;
      }
      if (done) done(AnswerOf(r));
      // the network this step made signs in: it gets the onboarding flow
      if (r.ok && (step != signup::Step::Verify || page.verifyIsNewNetwork_)) {
        page.verifyIsNewNetwork_ = false;
        page.newNetworkPending_ = true;
      }
      // success: the auth state relay swaps the panel for the home view
      switch (step) {
        case signup::Step::Create: page.RenderCreateStep(); break;
        case signup::Step::Verify: page.RenderVerifyStep(); break;
        case signup::Step::Instant: page.RenderInstantStep(); break;
      }
    });
  };
  if (step == signup::Step::Instant && std::exchange(instantConfirmPending_, false)) {
    Sdk().ConfirmInstantAccount(std::move(answered));
  } else {
    Sdk().RetryRegistration(std::move(answered));
  }
}

void LoginPage::DiscoverSignUp(std::function<void(signup::Discovery)> done) {
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().DiscoverKeptSignUp([queue, weak, done = std::move(done)](signup::Discovery discovery) {
    queue.TryEnqueue([weak, discovery, done] {
      auto self = weak.get();
      if (!self) return;
      if (done) done(discovery);
      self->login().ApplyCreateDiscovery(discovery);
    });
  });
}

void LoginPage::ApplyCreateDiscovery(signup::Discovery discovery) {
  switch (discovery) {
    case signup::Discovery::SignedIn:
      // the first copy's account: the auth state relay swaps the panel
      newNetworkPending_ = true;
      return;
    case signup::Discovery::SignIn:
      // the account exists: its sign-in, saying it may be the one just made
      if (createMode_ == CreateMode::Password && !loginUserAuth_.empty()) {
        w_.PasswordEmailText().Text(H(loginUserAuth_));
        w_.PasswordBox().Password(L"");
        ShowLoginStep(LoginStep::Password);
        w_.PasswordError().Severity(InfoBarSeverity::Informational);
        w_.PasswordError().Message(Loc(signup::LineKey(signup::Step::Create,
                                                       signup::Line::AccountMayExist)));
        w_.PasswordError().IsOpen(true);
        w_.PasswordBox().Focus(FocusState::Programmatic);
      } else {
        ShowLoginStep(LoginStep::Initial);
        SetInitialLoginError(Loc(signup::LineKey(signup::Step::Create,
                                                 signup::Line::AccountMayExist)));
      }
      return;
    case signup::Discovery::WalletSignInAgain:
      // the create spent the wallet's signature: sign in with it again
      ShowLoginStep(LoginStep::Initial);
      SetInitialLoginError(Loc(signup::LineKey(signup::Step::Create,
                                               signup::Line::WalletSignInAgain)));
      return;
    case signup::Discovery::NoAccount:
    case signup::Discovery::Failed:
    case signup::Discovery::None:
      RenderCreateStep();
      return;
  }
}

urnw::CreateNetworkParams LoginPage::CreateIdentity() const {
  urnw::CreateNetworkParams params;
  params.useWalletAuth = createMode_ == CreateMode::Wallet;
  params.useAuthJwt = createMode_ == CreateMode::AuthJwt;
  if (createMode_ == CreateMode::Password) params.userAuth = loginUserAuth_;
  return params;
}

void LoginPage::ShowWaitingCreateForm() {
  const auto waiting = Sdk().WaitingSignUpOf(false);
  if (!waiting) return;
  // what was sent, for the person to see; Continue resends the kept request
  // itself, whatever the fields show
  w_.CreateNameBox().Text(H(waiting->networkName));
  w_.TermsCheck().IsChecked(true);
  w_.ProductUpdatesCheck().IsChecked(waiting->productUpdates);
  w_.BonusCodeBox().Text(H(waiting->referralCode));
}

void LoginPage::ShowWaitingInstantForm() {
  const auto waiting = Sdk().WaitingSignUpOf(true);
  if (!waiting) return;
  // the tick it was sent with: another would be another sign-up, and another
  // account (owner decision 7)
  w_.InstantTermsCheck().IsChecked(true);
  w_.InstantProductUpdatesCheck().IsChecked(waiting->productUpdates);
}

void LoginPage::RefreshSignUpControls() {
  // the create form's fields, held to a request that was sent
  const bool createHeld = createFlow_->FormHeld();
  w_.CreateNameBox().IsEnabled(!createHeld);
  w_.CreatePasswordBox().IsEnabled(!createHeld);
  w_.TermsCheck().IsEnabled(!createHeld);
  w_.ProductUpdatesCheck().IsEnabled(!createHeld);
  w_.BonusCodeBox().IsEnabled(!createHeld);
  ValidateCreateForm();
  const std::string code = TrimWhitespace(urnw::Narrow(w_.VerifyCodeBox().Text().c_str()));
  w_.VerifyButton().IsEnabled(verifyFlow_->CanContinue() &&
                              (verifyFlow_->FormHeld() || code.size() == kVerifyCodeLength));
  RenderInstantControls();
  RenderSignUpProgress(*createFlow_, createCallStartedAt_, w_.CreateProgress(),
                       w_.CreateStillWorkingText());
  RenderSignUpProgress(*instantFlow_, instantCallStartedAt_, w_.InstantProgress(),
                       w_.InstantStillWorkingText());
}

void LoginPage::RenderSignUpProgress(
    signup::SignUpFlow const& flow, std::optional<std::chrono::steady_clock::time_point>& startedAt,
    StackPanel const& progress, TextBlock const& stillWorking) {
  if (!flow.Running()) {
    startedAt.reset();
    progress.Visibility(Visibility::Collapsed);
    stillWorking.Text(hstring());
    return;
  }
  const auto now = std::chrono::steady_clock::now();
  if (!startedAt) startedAt = now;
  progress.Visibility(Visibility::Visible);
  stillWorking.Text(apierror::ShowStillWorking(true, *startedAt, now, progressSettings_)
                        ? Loc(apierror::kStillWorkingKey)
                        : hstring());
}

void LoginPage::StartSignUpTimer() {
  if (!signUpTimer_) return;
  const auto busy = [](signup::SignUpFlow const& flow) {
    return flow.Running() || flow.WaitMillis() > 0 ||
           flow.GetState() == signup::State::Waiting;
  };
  if (busy(*createFlow_) || busy(*verifyFlow_) || busy(*instantFlow_)) {
    if (!signUpTimer_.IsRunning()) signUpTimer_.Start();
  } else {
    signUpTimer_.Stop();
  }
}

// ---- verify code ----

void LoginPage::EnterVerifyStep(std::string const& userAuth) {
  loginUserAuth_ = userAuth;
  // "You've got mail" for an email auth; "Check your phone" for a number, by
  // the field's one rule (urnet::classifyUserAuth)
  const auto classification = urnet::classifyUserAuth(userAuth);
  w_.VerifyHeading().Text(classification && classification->kind == urnet::UserAuthKindEmail
                              ? Loc("login_verify_header")
                              : Loc("login_verify_check_phone"));
  // a new verify step's flow, for the account the code is for
  verifyFlow_->Reset();
  verifyAnswer_ = urnw::AuthResult{};
  passwordRetired_ = false;
  w_.VerifyCodeBox().Text(L"");
  w_.VerifyButton().IsEnabled(false);
  w_.VerifyInfo().IsOpen(false);
  w_.ResendCodeButton().IsEnabled(true);
  verifyRateLimit_.Clear();
  ShowLoginStep(LoginStep::Verify);
  w_.VerifyCodeBox().Focus(FocusState::Programmatic);
}

void LoginPage::OnVerifyCodeChanged(IInspectable const&, TextChangedEventArgs const&) {
  const std::string code = TrimWhitespace(urnw::Narrow(w_.VerifyCodeBox().Text().c_str()));
  // typing dismisses a stale verdict; a programmatic clear must not close the
  // "code sent" info bar that was just raised
  if (!code.empty()) w_.VerifyInfo().IsOpen(false);
  w_.VerifyButton().IsEnabled(verifyFlow_->CanContinue() &&
                              (verifyFlow_->FormHeld() || code.size() == kVerifyCodeLength));
  // a full code submits itself (macOS parity)
  if (code.size() == kVerifyCodeLength && verifyFlow_->CanContinue() &&
      verifyFlow_->GetState() == signup::State::Form) {
    SubmitVerifyCode();
  }
}

void LoginPage::OnVerifySubmit(IInspectable const&, RoutedEventArgs const&) {
  SubmitVerifyCode();
}

void LoginPage::SubmitVerifyCode() {
  const std::string code = TrimWhitespace(urnw::Narrow(w_.VerifyCodeBox().Text().c_str()));
  if (!verifyFlow_->CanContinue() || loginUserAuth_.empty()) return;
  if (!verifyFlow_->FormHeld() && code.size() != kVerifyCodeLength) return;
  verifyFlow_->Continue();
  RenderVerifyStep();
}

void LoginPage::SubmitVerify(std::function<void(signup::Answer)> done) {
  const std::string code = TrimWhitespace(urnw::Narrow(w_.VerifyCodeBox().Text().c_str()));
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  // a code after a sign-up verifies a new account (NewAccountSignIn.h)
  const bool newAccount = verifyIsNewNetwork_;
  Sdk().VerifyCode(loginUserAuth_, code, [queue, weak, done = std::move(done)](urnw::AuthResult r) {
    queue.TryEnqueue([weak, r, done] {
      auto self = weak.get();
      if (!self) return;
      auto& page = self->login();
      page.verifyAnswer_ = r;
      page.passwordRetired_ = r.passwordRetired;
      if (r.ok) self->SetSignUpPasswordRetired(page.passwordRetired_);
      if (done) done(AnswerOf(r));
      if (!r.ok) {
        // clear the entered code so retyping can resubmit (macOS parity)
        self->VerifyCodeBox().Text(L"");
      } else if (page.verifyIsNewNetwork_) {
        page.verifyIsNewNetwork_ = false;
        page.newNetworkPending_ = true;
      }
      // success: the auth state relay swaps the panel for the home view
      page.RenderVerifyStep();
    });
  }, newAccount);
}

void LoginPage::RenderVerifyStep() {
  const auto& flow = *verifyFlow_;
  const std::string code = TrimWhitespace(urnw::Narrow(w_.VerifyCodeBox().Text().c_str()));
  w_.VerifyButton().IsEnabled(flow.CanContinue() &&
                              (flow.FormHeld() || code.size() == kVerifyCodeLength));
  auto const& r = verifyAnswer_;
  switch (flow.GetLine()) {
    case signup::Line::None: break;
    case signup::Line::AnswerWords: {
      // A sign-in the session cap or the client limit refused after the
      // code says what to do instead: the code was right, and "invalid"
      // would send the user to retype it. Otherwise the sdk's kind of the
      // failed verify (urnet::verifyRefusalKindForError) in this app's
      // words: a refused code; a code that was not checked, and why (monitor
      // alert 202, the lines ur.io's verify screen uses): too many tries (a
      // 429), no answer, or a busy server (a 503); or any other failure.
      // Never the server's English. Once the code made the network, only
      // this device's step failed.
      const bool token = urnw::sessionlimit::SignInRefusalKey(r.error) != nullptr;
      const bool registering = flow.GetState() == signup::State::Registering;
      ShowLoginErrorFor(
          LoginStep::Verify,
          token ? MapAuthErrorForDisplay(r.error)
          : registering ? Loc(signup::LineKey(flow.GetStep(), signup::Line::DeviceFailed))
          : r.verifyRefusalKind == urnet::VerifyRefusalKindCode ? Loc("verify_input_invalid")
          : r.verifyRefusalKind == urnet::VerifyRefusalKindTooManyTries ? Loc("account_too_many_tries")
          : r.verifyRefusalKind == urnet::VerifyRefusalKindUnreachable ? Loc("site_payment_error_network")
          : r.verifyRefusalKind == urnet::VerifyRefusalKindBusy ? Loc("api_error_busy")
                                                                : Loc("there_was_an_error_logging_in"));
      break;
    }
    default:
      ShowLoginErrorFor(LoginStep::Verify, Loc(signup::LineKey(flow.GetStep(), flow.GetLine())));
      break;
  }
  StartSignUpTimer();
}

void LoginPage::OnResendCode(IInspectable const&, RoutedEventArgs const&) {
  if (loginUserAuth_.empty()) return;
  w_.ResendCodeButton().IsEnabled(false);
  w_.VerifyInfo().IsOpen(false);

  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().ResendVerifyCode(loginUserAuth_, [queue, weak](urnw::VerifySendNotice notice) {
    queue.TryEnqueue([weak, notice] {
      auto self = weak.get();
      if (!self) return;
      auto& page = self->login();
      if (page.ShowVerifySendError(notice)) {
        // a rate limit keeps Resend off until its retry time
        self->ResendCodeButton().IsEnabled(!page.verifyRateLimit_.Armed());
        return;
      }
      self->VerifyInfo().Severity(InfoBarSeverity::Success);
      self->VerifyInfo().Message(Loc("verification_code_sent"));
      self->VerifyInfo().IsOpen(true);
      // the sdk's hold before another resend (urnet::defaultVerifyResendSettings)
      if (page.resendCooldownTimer_) page.resendCooldownTimer_.Start();
    });
  });
}

bool LoginPage::ShowVerifySendError(urnw::VerifySendNotice const& notice) {
  verifyRateLimit_.Start(notice, urnw::ResendCooldown::Clock::now());
  hstring message;
  switch (notice.kind) {
    case urnw::VerifySendNoticeKind::Sent:
      return false;
    case urnw::VerifySendNoticeKind::RateLimited:
      message = hstring{urnw::Plural(urnw::VerifySendNoticeKey(notice), notice.minutes)};
      break;
    case urnw::VerifySendNoticeKind::SendFailed:
      message = Loc(urnw::VerifySendNoticeKey(notice));
      break;
    case urnw::VerifySendNoticeKind::ServerMessage:
      message = H(notice.message);
      break;
  }
  ShowLoginErrorFor(LoginStep::Verify, message);
  verifyRateLimitText_ = message;
  if (verifyRateLimit_.Armed()) {
    w_.ResendCodeButton().IsEnabled(false);
    StartRateLimitTimer();
  }
  return true;
}

void LoginPage::StartRateLimitTimer() {
  if (rateLimitTimer_ && !rateLimitTimer_.IsRunning()) rateLimitTimer_.Start();
}

void LoginPage::RefreshRateLimits() {
  const auto now = urnw::ResendCooldown::Clock::now();
  // the notice shows the minutes left; once the retry time has passed it
  // closes and the control comes back
  auto refresh = [now](urnw::ResendCooldown& rateLimit, hstring& shown, InfoBar const& info,
                       Button const& send, std::string_view key) {
    if (!rateLimit.Armed()) return;
    // another verdict (a wrong code) may have replaced the rate-limit line
    const bool ownsInfo = info.IsOpen() && info.Message() == shown;
    if (rateLimit.CanSend(now)) {
      rateLimit.Clear();
      if (ownsInfo) info.IsOpen(false);
      send.IsEnabled(true);
      return;
    }
    send.IsEnabled(false);
    if (ownsInfo) {
      shown = hstring{urnw::Plural(key, rateLimit.Minutes(now))};
      info.Message(shown);
    }
  };
  refresh(verifyRateLimit_, verifyRateLimitText_, w_.VerifyInfo(), w_.ResendCodeButton(),
          "verify_code_rate_limited");
  refresh(resetRateLimit_, resetRateLimitText_, w_.ResetInfo(), w_.SendResetButton(),
          "reset_link_rate_limited");
  if (!verifyRateLimit_.Armed() && !resetRateLimit_.Armed() && rateLimitTimer_) {
    rateLimitTimer_.Stop();
  }
}

// ---- auth code login ----

// android presents AuthCodeLoginSheet - a modal with its own field - instead of
// an inline box on the login screen. A ContentDialog is the desktop equivalent.
winrt::fire_and_forget LoginPage::OnUseCode(IInspectable const&, RoutedEventArgs const&) {
  if (w_.sheetOpen()) co_return;  // only one ContentDialog can show at a time
  auto self = w_.get_strong();    // keeps the window — and so this page — alive
  SetInitialLoginError(hstring());

  TextBox field;
  field.PlaceholderText(Loc("auth_code"));
  if (auto style = Application::Current()
                       .Resources()
                       .TryLookup(winrt::box_value(L"UrTextInputStyle"))
                       .try_as<Style>()) {
    field.Style(style);
  }

  ContentDialog dialog;
  dialog.XamlRoot(self->Content().XamlRoot());
  theme::Track(dialog);
  dismiss::CloseOnDismiss(dialog);
  dialog.Title(winrt::box_value(Loc("auth_code_login_sheet_header")));
  dialog.Content(field);
  dialog.PrimaryButtonText(Loc("auth_code_login_button_text"));
  dialog.CloseButtonText(Loc("cancel"));
  dialog.DefaultButton(ContentDialogButton::Primary);

  w_.SetSheetOpen(true);
  ContentDialogResult result{ContentDialogResult::None};
  try {
    result = co_await dialog.ShowAsync();
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("auth code sheet: {} (0x{:08x})",
                   urnw::Narrow(std::wstring{e.message()}),
                   static_cast<uint32_t>(e.code()));
  } catch (std::exception const& e) {
    urnw::LogError("auth code sheet: {}", e.what());
  }
  w_.SetSheetOpen(false);
  if (result != ContentDialogResult::Primary) co_return;

  SignInWithAuthCode(urnw::Narrow(field.Text().c_str()));
}

// The submit half of the auth-code sheet, shared with the browser sign-in
// sheet's field: every path that holds a one-time code the person entered
// ends here (a deep link never does). The SDK applies the auth state on
// success and the auth-state relay swaps the panel for the home view; a failure
// surfaces on the initial step, so make sure that is the step on screen (a
// no-op for the sheets, which only open from it).
void LoginPage::SignInWithAuthCode(std::string code) {
  code = TrimWhitespace(code);
  if (code.empty()) return;
  ResetToInitialStep();

  SetWalletSignInEnabled(false);
  walletSignInInFlight_ = true;
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().LoginWithCode(code, [queue, weak](urnw::AuthResult r) {
    queue.TryEnqueue([weak, r] {
      auto self = weak.get();
      if (!self) return;
      auto& page = self->login();
      page.walletSignInInFlight_ = false;
      page.SetWalletSignInEnabled(true);
      if (!r.ok && !r.error.empty()) {
        // the sdk's kind of the call's failure (SignInCalls.h), else the
        // server's words for a refused code, else the code's line
        // (SignInFailureLine)
        if (const char* key = signin::CodeSignInFailureKey(r.failure.kind)) {
          page.ShowLoginErrorFor(LoginStep::Initial, Loc(key));
        } else {
          page.ShowLoginErrorFor(LoginStep::Initial,
                                 page.SignInFailureLine(r.error, r.refusalText,
                                                      Loc("auth_code_error"),
                                                      r.signInFailureKind));
        }
        self->NoteReachFailure(r.error);
      }
    });
  });
}

void LoginPage::SwitchNetwork(std::string const& byJwt, std::function<void(bool in)> done) {
  if (switchingNetwork_ || byJwt.empty()) return;
  switchingNetwork_ = true;
  w_.NetworkSwitchText().Text(Loc("team_network_switch"));
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().SwitchNetwork(byJwt, [queue, weak, done = std::move(done)](urnw::AuthResult r) {
    queue.TryEnqueue([weak, r, done] {
      auto self = weak.get();
      if (!self) return;
      auto& page = self->login();
      page.switchingNetwork_ = false;
      if (done) done(r.ok);
      if (r.ok) return;  // the auth state relay swaps the page for the home view
      // with Finish signing in where only this device's client step failed
      page.ShowLoginStep(LoginStep::Initial);
      const char* key = signin::CodeSignInFailureKey(r.failure.kind);
      page.ShowLoginErrorFor(LoginStep::Initial,
                             key ? Loc(key)
                                 : page.SignInFailureLine(r.error, r.refusalText,
                                                          Loc(newaccount::kClientFailedKey), r.signInFailureKind));
      self->NoteReachFailure(r.error);
    });
  });
}

// ---- sign in with browser (the browser sign-in sheet) ----------------------
// Google through the system browser is blocked upstream for now (the production api vault
// lacks sign_in_oauth, so its callback answers error=not_configured), Apple is NOT blocked (its
// callback needs no vault config and the Services ID does carry the api's callback url; a real
// Apple sign-in completed end to end on 2026-10-09), and a provider token can never be forwarded
// to a local page: the providers pin their redirect uris to ur.io, and /auth/login pins the
// accepted token audiences to URnetwork's own client ids. So what works for every provider is
// the api's one-time auth codes (/auth/code-login): sign in at ur.io in the real browser, where
// password managers and existing Google / Apple sessions live, then hand the app a code from any
// signed-in surface (Account -> Create auth code).
winrt::fire_and_forget LoginPage::OnSignInWithBrowser(IInspectable const&,
                                                      RoutedEventArgs const&) {
  SetInitialLoginError(hstring());
  return ShowBrowserSignInSheet();
}

winrt::fire_and_forget LoginPage::ShowBrowserSignInSheet() {
  if (w_.sheetOpen()) co_return;  // only one ContentDialog can show at a time
  auto self = w_.get_strong();    // keeps the window — and so this page — alive
  w_.SetSheetOpen(true);
  std::string pasted;
  try {
    browserSignInSheet_ = urnw::BrowserSignInSheet::Create(self->Content().XamlRoot());
    co_await browserSignInSheet_->Dialog().ShowAsync();
    pasted = browserSignInSheet_->TakePastedCode();
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("browser sign-in sheet: {} (0x{:08x})", urnw::Narrow(std::wstring{e.message()}),
                   static_cast<uint32_t>(e.code()));
  } catch (std::exception const& e) {
    urnw::LogError("browser sign-in sheet: {}", e.what());
  }
  browserSignInSheet_.reset();
  w_.SetSheetOpen(false);
  // Sign in closed the sheet on the code in its field.
  if (!pasted.empty()) SignInWithAuthCode(std::move(pasted));
}

// ---- wallet sign in ------------------------------------------------------
// Both wallets sign in through the ur.io/wallet-connect browser bridge (desktop
// wallets are browser extensions): the bridge drives the wallet and returns via
// the urnetwork:// scheme, which protocol activation routes back into SdkHost
// (main.cpp -> App::OnLaunched -> AppController::HandleDeepLink). `done` fires on
// an SDK thread, so hop to the UI thread before touching the panel.

// Bittensor asks which wallet first (Talisman, TAO.com or WalletConnect), and
// every wallet continues in the browser through the bridge.
void LoginPage::OnSignInWithBittensor(IInspectable const&, RoutedEventArgs const&) {
  SetInitialLoginError(hstring());
  auto weak = w_.get_weak();
  ChooseBittensorWallet(w_.get_strong(), [weak](std::string walletId) {
    auto self = weak.get();
    if (!self || walletId.empty()) return;
    auto& page = self->login();
    // armed only once a wallet was CHOSEN: a cancelled chooser starts nothing, so
    // it must not leave the pills greyed waiting for a return that cannot come
    page.SetWalletSignInEnabled(false);
    page.walletSignInInFlight_ = true;
    auto queue = self->DispatcherQueue();
    Sdk().SignInWithBittensor(walletId, [queue, weak](urnw::AuthResult r) {
      queue.TryEnqueue([weak, r] {
        auto self = weak.get();
        // a newer click superseded this attempt: the newer flow owns the page
        if (!self || SupersededAnswer(r)) return;
        self->login().ApplyWalletSignInResult(r);
      });
    });
  });
}

// android shows ONE "Sign in with Solana" button and lets Mobile Wallet Adapter
// put up the wallet picker. The browser bridge has no such picker - it needs the
// provider baked into the deeplink it opens - so ask here, which keeps the
// button list identical to android's and still lets the user choose.
winrt::fire_and_forget LoginPage::OnSignInWithSolana(IInspectable const&,
                                                     RoutedEventArgs const&) {
  if (w_.sheetOpen()) co_return;  // only one ContentDialog can show at a time
  auto self = w_.get_strong();
  SetInitialLoginError(hstring());

  ContentDialog dialog;
  dialog.XamlRoot(self->Content().XamlRoot());
  theme::Track(dialog);
  dismiss::CloseOnDismiss(dialog);
  dialog.Title(winrt::box_value(Loc("solana_sign_in")));
  dialog.PrimaryButtonText(Loc("phantom"));
  dialog.SecondaryButtonText(Loc("solflare"));
  dialog.CloseButtonText(Loc("cancel"));
  dialog.DefaultButton(ContentDialogButton::Primary);

  w_.SetSheetOpen(true);
  ContentDialogResult result{ContentDialogResult::None};
  try {
    result = co_await dialog.ShowAsync();
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("solana wallet picker: {} (0x{:08x})",
                   urnw::Narrow(std::wstring{e.message()}),
                   static_cast<uint32_t>(e.code()));
  } catch (std::exception const& e) {
    urnw::LogError("solana wallet picker: {}", e.what());
  }
  w_.SetSheetOpen(false);
  if (result == ContentDialogResult::None) co_return;

  const auto provider = (result == ContentDialogResult::Secondary)
                            ? urnw::WalletConnect::Provider::Solflare
                            : urnw::WalletConnect::Provider::Phantom;
  SetWalletSignInEnabled(false);
  walletSignInInFlight_ = true;
  auto queue = self->DispatcherQueue();
  auto weak = self->get_weak();
  Sdk().SignInWithSolana(provider, [queue, weak](urnw::AuthResult r) {
    queue.TryEnqueue([weak, r] {
      auto self = weak.get();
      // as above: a superseded attempt's answer must not touch the page
      if (!self || SupersededAnswer(r)) return;
      self->login().ApplyWalletSignInResult(r);
    });
  });
}

// android disables every sign-in affordance while any one of them is in
// flight (isLoginInProgress), not just the wallet pair
void LoginPage::SetWalletSignInEnabled(bool enabled) {
  w_.BittensorSignInButton().IsEnabled(enabled);
  w_.SolanaSignInButton().IsEnabled(enabled);
  w_.AuthCodeButton().IsEnabled(enabled);
  // the single sign-on stack, which a rebuild keeps (RenderSsoStack); a flow
  // over takes its spinner with it
  ssoEnabled_ = enabled;
  if (enabled) ssoInFlight_.reset();
  for (auto& button : ssoButtons_) {
    button.Root().IsEnabled(enabled);
    if (enabled) button.SetInFlight(false);
  }
  w_.SeedphraseSignInButton().IsEnabled(enabled);
  w_.InstantAccountButton().IsEnabled(enabled);
  w_.BrowserSignInLink().IsEnabled(enabled);
  // NOT a flat `IsEnabled(enabled)`: Get started also depends on the field
  // having something in it, and writing true here re-enabled it over an empty
  // box every time another sign-in method finished.
  if (enabled) {
    UpdateGetStartedEnabled();
  } else {
    w_.GetStartedButton().IsEnabled(false);
  }
}

void LoginPage::ApplyWalletSignInResult(urnw::AuthResult const& result) {
  walletSignInInFlight_ = false;
  SetWalletSignInEnabled(true);
  // the wallet authenticated but has no network yet: finish sign-up with a
  // network name + terms; the retained wallet auth is the credential
  if (result.wallet_needs_network) {
    EnterCreateStep(std::string(), CreateMode::Wallet);
    return;
  }
  // the same shape for an SSO identity, with the retained id token instead,
  // and X's name for the new network in the name field
  if (result.auth_needs_network) {
    EnterCreateStep(std::string(), CreateMode::AuthJwt, result.network_name);
    return;
  }
  // on success ApplyAuthState swaps the panel for the home view; only an error
  // needs to be surfaced here
  if (result.ok || result.error.empty()) return;
  // an api call's failure in the sdk's words (SignInFailureLine); a failure of
  // the wallet's or the browser's own flow in the words it carries
  ShowLoginErrorFor(LoginStep::Initial,
                    result.apiFailed
                        ? SignInFailureLine(result.error, result.refusalText,
                                            Loc("there_was_an_error_logging_in"),
                                            result.signInFailureKind)
                        : MapAuthErrorForDisplay(result.error));
}

// The same bridge error reaches the screen through TWO channels: this flow's
// own callback (ApplyWalletSignInResult) and the auth-state relay
// (ApplyAuthState -> ShowErrorOnCurrentStep), which also delivers an error that
// landed while the window was away (AppController::ReconcileWindowPresentation
// replays it once, until a presented window has shown it). Both go through here
// so the two can never disagree — before they shared the mapping, the raw token
// flashed on the failure itself and the next replay replaced the mapped
// sentence with it for good. Every other step's own answer shows its error
// through here too: the relay shows a registration's refusal first, and the
// step's answer lands after it.
hstring LoginPage::MapAuthErrorForDisplay(std::string const& error) {
  if (error == "not_configured") {
    return Adv("adv_sso_not_configured",
               L"Provider sign-in isn't available on this network yet — use "
               L"email or browser sign-in");
  }
  // the account's cap of active sessions refused this sign-in (SdkHost's token,
  // SessionLimitNotice.h): sign out sessions on a device that is signed in. Or
  // the network's client limit refused this device
  // (SdkHost::RegisterNetworkClient): what to do for the plan, as the connect
  // screen's notice says it.
  if (const char* key = urnw::sessionlimit::SignInRefusalKey(error)) {
    return hstring{urnw::clientlimit::MessageText(key)};
  }
  // a wallet challenge whose call failed, by its kind (SignInCalls.h)
  if (const char* key = signin::WalletChallengeFailureKey(error)) {
    return Loc(key);
  }
  return H(error);
}

// The line for a failed sign-in call's kind (urnet::signInFailureKindForError):
// too many tries for the api's attempt limit or the edge's own (a 429), could
// not connect for no answer, busy for a 503; nullptr for any other kind, which
// keeps the step's own line. The api's attempt limit read as the step's
// generic line, so a person tried again on every device and each try was
// refused and counted again (support inbox 10236). No line tells whether an
// account exists.
static const char* SignInFailureKindKey(std::string const& kind) {
  if (kind == urnet::SignInFailureKindTooManyTries) return "account_too_many_tries";
  if (kind == urnet::SignInFailureKindUnreachable) return "site_payment_error_network";
  if (kind == urnet::SignInFailureKindBusy) return "api_error_busy";
  return nullptr;
}

hstring LoginPage::SignInFailureLine(std::string const& error, std::string const& refusalText,
                                     hstring const& generic,
                                     std::string const& signInFailureKind) {
  if (error == "not_configured" || urnw::sessionlimit::SignInRefusalKey(error)) {
    return MapAuthErrorForDisplay(error);
  }
  if (!refusalText.empty()) return H(refusalText);
  if (const char* key = SignInFailureKindKey(signInFailureKind)) return Loc(key);
  return generic;
}

// The SSO / wallet browser flows re-enable the affordances only from their
// deep-link callback, and a browser the user closed sends nothing - until the
// app restarted, the buttons then stayed grey. Coming back to the window is
// the flow being over from the user's side: re-enable the affordances, but
// leave the SDK attempt ARMED. A late completion still lands (on_sso matches
// the attempt's state and nonce) and a fresh click supersedes the attempt
// through the SDK's answer semantics; there is no reliable "browser closed"
// signal, so canceling here would only risk killing a flow still legitimately
// open in another tab.
void LoginPage::OnWindowReactivated() {
  // ...but not while the flow's keyed sign-in call runs: the browser came
  // back, and the call may still answer (SignInCalls.h)
  if (!signin::ReenableOnActivation(walletSignInInFlight_, Sdk().KeyedSignInInFlight())) return;
  walletSignInInFlight_ = false;
  SetWalletSignInEnabled(true);
}

// ---- Sign in with Google / Apple / Microsoft / X (the provider's web flow) --
// None has a native desktop flow here, so each opens a sign-in page in the
// default browser: Google's and Apple's own with the api's callback as the
// redirect, Microsoft's and X's through the api's start endpoint; the api
// returns the identity token on urnetwork://oauth/<provider>, which protocol
// activation routes back into SdkHost (SdkHost::SignInWithSso checks the
// attempt's state and nonce before authLogin, through the sdk's attempt for
// Microsoft and X). All this page does is disable the sign-in affordances
// while that is happening, with the clicked button's spinner, and surface
// whatever comes back: SdkHost answers a cancel on Microsoft's or X's page
// with no error, so nothing shows, and its other refusals in the store's
// words.

void LoginPage::StartSsoSignIn(sso::Provider provider) {
  if (signInMethods_.Off(provider)) {
    SetInitialLoginError(kit::SsoOffLine(provider));
    return;
  }
  SetInitialLoginError(hstring());
  SetWalletSignInEnabled(false);
  walletSignInInFlight_ = true;
  // the clicked button's spinner, until the flow answers or the window comes
  // back (SetWalletSignInEnabled(true) takes it)
  ssoInFlight_ = provider;
  for (auto& button : ssoButtons_) button.SetInFlight(button.provider() == provider);
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().SignInWithSso(std::string(sso::MethodName(provider)), [queue, weak](urnw::AuthResult r) {
    queue.TryEnqueue([weak, r] {
      // ApplyWalletSignInResult already handles "authenticated but no network
      // yet" for both credentials and re-enables the buttons. A stale answer
      // (a click superseded this attempt while its browser tab was open) is
      // dropped instead - see SupersededAnswer.
      auto self = weak.get();
      if (!self || SupersededAnswer(r)) return;
      self->login().ApplyWalletSignInResult(r);
    });
  });
}

// ---- the single sign-on stack (SsoStack.h) ----------------------------------

void LoginPage::RenderSsoStack() {
  const std::vector<sso::Row> rows = signInMethods_.Rows();
  auto panel = w_.SsoStackPanel();
  // a stack with none of them: no row, and no gap for one
  panel.Visibility(rows.empty() ? Visibility::Collapsed : Visibility::Visible);
  bool unchanged = rows.size() == ssoButtons_.size();
  for (size_t i = 0; unchanged && i < rows.size(); ++i) {
    unchanged = ssoButtons_[i].provider() == rows[i].provider;
  }
  if (!unchanged) {
    panel.Children().Clear();
    ssoButtons_.clear();
    for (sso::Provider provider : sso::ProvidersOf(rows)) {
      kit::SsoButton button(provider);
      button.Root().Click([weak = w_.get_weak(), provider](auto const&, auto const&) {
        if (auto self = weak.get()) self->login().StartSsoSignIn(provider);
      });
      button.Root().IsEnabled(ssoEnabled_);
      button.SetInFlight(ssoInFlight_ == provider);
      panel.Children().Append(button.Root());
      ssoButtons_.push_back(button);
    }
  }
  // the server's answer only greys a button, or lights it again, in its place
  for (size_t i = 0; i < rows.size(); ++i) ssoButtons_[i].SetOff(rows[i].off);
}

// ---- Sign in with a seedphrase (macOS LoginSeedphraseView) -----------------

void LoginPage::OnSignInWithSeedphrase(IInspectable const&, RoutedEventArgs const&) {
  SetInitialLoginError(hstring());
  ClearSeedphraseField();
  w_.SeedphraseErrorText().Visibility(Visibility::Collapsed);
  seedphraseLoggingIn_ = false;
  ValidateSeedphrase();
  ShowLoginStep(LoginStep::Seedphrase);
  w_.SeedphraseBox().Focus(FocusState::Programmatic);
}

void LoginPage::OnSeedphraseChanged(IInspectable const&, TextChangedEventArgs const&) {
  w_.SeedphraseErrorText().Visibility(Visibility::Collapsed);
  ValidateSeedphrase();
}

void LoginPage::ValidateSeedphrase() {
  const size_t words = CountWords(urnw::Narrow(w_.SeedphraseBox().Text().c_str()));
  const bool valid = (words == kShortSeedphraseWords || words == kLongSeedphraseWords);
  w_.SeedphraseSubmitButton().IsEnabled(valid && !seedphraseLoggingIn_);

  auto const line = w_.SeedphraseWordCountText();
  if (words == 0) {
    // nothing typed yet: no verdict to give
    kit::ApplySupportingText(line, hstring(), kit::ValidationState::NotChecked);
  } else if (valid) {
    kit::ApplySupportingText(line, hstring(), kit::ValidationState::Valid);
  } else {
    // The count is the whole diagnostic — "invalid seedphrase" would not tell
    // anyone that they pasted 23 words.
    kit::ApplySupportingText(
        line, hstring{urnw::Plural("seedphrase_word_count_warning", static_cast<int64_t>(words))},
        kit::ValidationState::Invalid);
  }
}

void LoginPage::OnSeedphraseSubmit(IInspectable const&, RoutedEventArgs const&) {
  // The phrase leaves the box, goes to the SDK and is not retained here.
  const std::string phrase = urnw::Narrow(w_.SeedphraseBox().Text().c_str());
  const size_t words = CountWords(phrase);
  if (seedphraseLoggingIn_ ||
      (words != kShortSeedphraseWords && words != kLongSeedphraseWords)) {
    return;
  }
  seedphraseLoggingIn_ = true;
  w_.SeedphraseSubmitButton().IsEnabled(false);
  w_.SeedphraseErrorText().Visibility(Visibility::Collapsed);
  // CLEAR THE FIELD NOW, not on the next entry to this step. A TextBox holds
  // its value for any process that asks UIA for it — read back verbatim from
  // an unrelated unprivileged process as `Edit id='SeedphraseBox' VALUE=[...]`,
  // and writable through the same pattern. A successful sign-in never returns
  // to this step, so "cleared on re-entry" meant "never cleared". The cost is
  // that a rejected phrase has to be pasted again; a credential sitting in an
  // automation-readable control is not a trade worth making.
  ClearSeedphraseField();

  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().LoginWithSeedphrase(phrase, [queue, weak](urnw::AuthResult r) {
    queue.TryEnqueue([weak, r] {
      auto self = weak.get();
      if (!self) return;
      auto& page = self->login();
      page.seedphraseLoggingIn_ = false;
      page.ValidateSeedphrase();
      if (!r.ok) {
        // the server's words for a refused phrase, else this step's line
        // (SignInFailureLine)
        page.ShowLoginErrorFor(LoginStep::Seedphrase,
                               page.SignInFailureLine(r.error, r.refusalText,
                                                      Loc("seedphrase_login_failed"),
                                                      r.signInFailureKind));
      }
      // success: the auth state relay swaps the panel for the home view
    });
  });
}

// ---- Create an instant account (macOS CreateNetworkInstantView) -------------
// networkCreate with nothing but the terms consent mints a network whose only
// credential is a seedphrase. The seedphrase sheet is shown BEFORE the device
// is registered (SdkHost::CreateInstantAccount / ConfirmInstantAccount), so a
// dismissed sheet cannot leave a signed-in account nobody can ever recover.

void LoginPage::OnCreateInstantAccount(IInspectable const&, RoutedEventArgs const&) {
  if (!waitingSeedphrase_.empty()) return;  // the last account's shows first
  SetInitialLoginError(hstring());
  w_.InstantTermsCheck().IsChecked(false);
  w_.InstantTermsCheck().IsEnabled(true);
  w_.InstantErrorText().Visibility(Visibility::Collapsed);
  instantFlow_->Reset();
  instantFlow_->Open();
  if (instantFlow_->FormHeld()) ShowWaitingInstantForm();
  ShowLoginStep(LoginStep::Instant);
  RenderInstantStep();
}

void LoginPage::OnInstantTermsChanged(IInspectable const&, RoutedEventArgs const&) {
  w_.InstantErrorText().Visibility(Visibility::Collapsed);
  RenderInstantControls();
}

void LoginPage::OnCreateInstantSubmit(IInspectable const&, RoutedEventArgs const&) {
  const bool agreed =
      w_.InstantTermsCheck().IsChecked() && w_.InstantTermsCheck().IsChecked().Value();
  if (!instantFlow_->CanContinue() || !agreed || !Sdk().apiReady()) return;
  w_.InstantErrorText().Visibility(Visibility::Collapsed);
  instantFlow_->Continue();
  RenderInstantStep();
}

void LoginPage::SubmitInstant(std::function<void(signup::Answer)> done) {
  // the marketing opt-out rides on the create call (absent = opted in)
  const bool productUpdates = w_.InstantProductUpdatesCheck().IsChecked() &&
                              w_.InstantProductUpdatesCheck().IsChecked().Value();
  Sdk().SetProductUpdatesOptOut(!productUpdates);

  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().CreateInstantAccount([queue, weak, done = std::move(done)](urnw::SdkHost::InstantAccount account) {
    // `mutable`: the captured account carries the credential, and this lambda
    // is the last thing holding it once the sheet has taken its own copy.
    queue.TryEnqueue([weak, done, account = std::move(account)]() mutable {
      auto self = weak.get();
      if (!self) return;
      auto& page = self->login();
      page.instantAnswerError_ = account.error;
      page.instantAnswerRefusalText_ = account.refusalText;
      page.instantAnswerSignInFailureKind_ = account.signInFailureKind;
      signup::Answer answer;
      answer.phrase = account.ok;
      answer.failure = account.failure;
      answer.refused = !account.ok && !account.failure.Failed();
      if (done) done(answer);
      if (account.ok) page.ShowSeedphraseSheet(account.seedphrase);
      account.seedphrase.assign(account.seedphrase.size(), '\0');
      account.seedphrase.clear();
      page.RenderInstantStep();
    });
  });
}

void LoginPage::RenderInstantControls() {
  const auto& flow = *instantFlow_;
  const bool held = flow.FormHeld();
  w_.InstantTermsCheck().IsEnabled(!held && !flow.Running());
  w_.InstantProductUpdatesCheck().IsEnabled(!held && !flow.Running());
  const bool agreed =
      w_.InstantTermsCheck().IsChecked() && w_.InstantTermsCheck().IsChecked().Value();
  w_.InstantCreateButton().IsEnabled((agreed || held) && flow.CanContinue());
}

void LoginPage::RenderInstantStep() {
  const auto& flow = *instantFlow_;
  RefreshSignUpControls();
  switch (flow.GetLine()) {
    case signup::Line::None: break;
    case signup::Line::AnswerWords: {
      // the server's words for a refusal, else this step's line
      // (SignInFailureLine): the device's once the account exists
      const hstring generic = flow.GetState() == signup::State::Registering
                                  ? Loc(signup::LineKey(flow.GetStep(), signup::Line::DeviceFailed))
                                  : Loc("instant_account_failed");
      ShowLoginErrorFor(LoginStep::Instant,
                        SignInFailureLine(instantAnswerError_, instantAnswerRefusalText_, generic,
                                          instantAnswerSignInFailureKind_));
      break;
    }
    default:
      ShowLoginErrorFor(LoginStep::Instant, Loc(signup::LineKey(flow.GetStep(), flow.GetLine())));
      break;
  }
  StartSignUpTimer();
}

void LoginPage::ShowPreviewSeedphraseSheet() {
  // EnterPreviewUi runs while the window is still being set up: the content
  // exists but is not in a tree yet, so Content().XamlRoot() is NULL and
  // ContentDialog::ShowAsync throws "This element does not have a XamlRoot"
  // — into the catch in ShowSeedphraseSheet, which is why the sheet silently
  // never appeared. Posting to the dispatcher was not enough; the root is
  // attached at Loaded, so wait for that. (The real path opens from a button
  // click long after load and never sees this.)
  //
  // The phrase is the all-"abandon" vector from BIP-39's own test suite,
  // ending in "about": it is printed in the specification, every wallet
  // library ships it as a fixture, and it secures nothing anywhere. It is not
  // a credential and there is nothing here to leak.
  static constexpr const char* kTestVector =
      "abandon abandon abandon abandon abandon abandon abandon abandon "
      "abandon abandon abandon about";

  auto root = w_.Content().try_as<FrameworkElement>();
  if (root && !w_.Content().XamlRoot()) {
    auto token = std::make_shared<winrt::event_token>();
    // the sender is `root`: a handler holding root would own its own element
    *token = root.Loaded([weak = w_.get_weak(), token](IInspectable const& sender, auto const&) {
      sender.as<FrameworkElement>().Loaded(*token);  // once
      if (auto self = weak.get()) self->login().ShowSeedphraseSheet(kTestVector);
    });
    return;
  }
  ShowSeedphraseSheet(kTestVector);
}

void LoginPage::WaitForSheet(std::string seedphrase) {
  waitingSeedphrase_ = std::move(seedphrase);
  if (!seedphraseRetry_) {
    seedphraseRetry_ = w_.DispatcherQueue().CreateTimer();
    seedphraseRetry_.Interval(std::chrono::seconds(1));
    seedphraseRetry_.IsRepeating(false);
    seedphraseRetry_.Tick([weak = w_.get_weak()](auto const&, auto const&) {
      auto self = weak.get();
      if (!self) return;
      auto& page = self->login();
      if (page.waitingSeedphrase_.empty()) return;
      page.ShowSeedphraseSheet(std::exchange(page.waitingSeedphrase_, std::string()));
    });
  }
  seedphraseRetry_.Stop();
  seedphraseRetry_.Start();
}

void LoginPage::DropWaitingSeedphrase() {
  if (seedphraseRetry_) seedphraseRetry_.Stop();
  waitingSeedphrase_.assign(waitingSeedphrase_.size(), '\0');
  waitingSeedphrase_.clear();
}

winrt::fire_and_forget LoginPage::ShowSeedphraseSheet(std::string seedphrase) {
  if (w_.sheetOpen()) {
    // the account exists, and this is its only sign-in
    WaitForSheet(std::move(seedphrase));
    co_return;
  }
  auto self = w_.get_strong();
  auto weak = w_.get_weak();
  w_.SetSheetOpen(true);
  // shared, not a captured local: the confirm callback fires while this
  // coroutine is suspended inside ShowAsync, and a reference into a coroutine
  // frame is exactly the kind of lifetime nobody should have to reason about.
  auto confirmed = std::make_shared<bool>(false);
  try {
    seedphraseSheet_ = urnw::SeedphraseDisplaySheet::Create(
        self->Content().XamlRoot(), seedphrase,
        [weak] {
          if (auto self = weak.get()) {
            self->login().snackbar_->Show(Loc("seedphrase_copied_to_clipboard"),
                                          InfoBarSeverity::Success);
          }
        },
        [confirmed, weak] {
          *confirmed = true;
          // Only now does a session exist. The auth-state relay swaps the
          // panel for the home view when registration lands, and the instant
          // network is new: it gets the onboarding flow.
          if (auto self = weak.get()) {
            self->login().newNetworkPending_ = true;
            self->login().instantConfirmPending_ = true;
            self->login().instantFlow_->ConfirmPhrase();
            self->login().RenderInstantStep();
          }
        });
    co_await seedphraseSheet_->Dialog().ShowAsync();
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("seedphrase sheet: {} (0x{:08x})", urnw::Narrow(std::wstring{e.message()}),
                   static_cast<uint32_t>(e.code()));
  } catch (std::exception const& e) {
    urnw::LogError("seedphrase sheet: {}", e.what());
  }
  seedphraseSheet_.reset();
  w_.SetSheetOpen(false);
  // The phrase was passed in by value; this frame is the app's last copy of it
  // outside the sheet, which is already gone.
  seedphrase.assign(seedphrase.size(), '\0');
  seedphrase.clear();
  if (!*confirmed) {
    // The sheet went away without a confirmation. The sheet itself now refuses
    // Esc (SeedphraseDisplaySheet's Closing handler), so this is the residual
    // path only — a torn-down XamlRoot, or a ShowAsync that threw. Drop the
    // pending jwt AND SAY SO: the account is gone, and the previous silence
    // dumped the user back onto the Instant panel with the terms still ticked
    // and no clue that anything had happened.
    Sdk().DiscardInstantAccount();
    instantAnswerError_ = "the recovery phrase sheet closed unconfirmed";
    instantAnswerRefusalText_.clear();
    instantAnswerSignInFailureKind_.clear();
    instantFlow_->PhraseLost();
    RenderInstantStep();
  }
}

// ---- Change Network API (iOS NetworkServerSheet) ---------------------------

winrt::fire_and_forget LoginPage::OnChangeNetworkServer(IInspectable const&,
                                                        RoutedEventArgs const&) {
  if (w_.sheetOpen()) co_return;  // only one ContentDialog can show at a time
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  bool openVless = false;
  bool openControlDoh = false;
  try {
    networkServerSheet_ =
        urnw::NetworkServerSheet::Create(self->Content().XamlRoot(), Sdk());
    co_await networkServerSheet_->Dialog().ShowAsync();
    openVless = networkServerSheet_->VlessRequested();
    openControlDoh = networkServerSheet_->ControlDohRequested();
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("network server sheet: {} (0x{:08x})",
                   urnw::Narrow(std::wstring{e.message()}),
                   static_cast<uint32_t>(e.code()));
  } catch (std::exception const& e) {
    urnw::LogError("network server sheet: {}", e.what());
  }
  // a switch talks to another api, which lists its own providers
  const bool switched = networkServerSheet_ && networkServerSheet_->Switched();
  networkServerSheet_.reset();
  if (switched) urnw::App().teamSignIn().Restart();
  // The sheet's VLESS button: the VLESS sheet in its place, for the space that
  // is active now, still under the one-sheet gate. A hide to the tray closes
  // the network sheet without the request, so it never opens one behind it.
  if (openVless) {
    try {
      vlessSheet_ = urnw::VlessSheet::Create(self->Content().XamlRoot(), Sdk());
      co_await vlessSheet_->Dialog().ShowAsync();
    } catch (winrt::hresult_error const& e) {
      urnw::LogError("vless sheet: {} (0x{:08x})", urnw::Narrow(std::wstring{e.message()}),
                     static_cast<uint32_t>(e.code()));
    } catch (std::exception const& e) {
      urnw::LogError("vless sheet: {}", e.what());
    }
    vlessSheet_.reset();
  }
  // Its bootstrap DNS-over-HTTPS servers button, the same way: a sign-in on a
  // network that blocks the built-in servers needs these saved first.
  if (openControlDoh) {
    try {
      controlDohSheet_ = urnw::ControlDohSheet::Create(self->Content().XamlRoot(), Sdk());
      co_await controlDohSheet_->Dialog().ShowAsync();
    } catch (winrt::hresult_error const& e) {
      urnw::LogError("control doh sheet: {} (0x{:08x})", urnw::Narrow(std::wstring{e.message()}),
                     static_cast<uint32_t>(e.code()));
    } catch (std::exception const& e) {
      urnw::LogError("control doh sheet: {}", e.what());
    }
    controlDohSheet_.reset();
  }
  w_.SetSheetOpen(false);
  // A switch re-derives the Api and the LocalState, so the flow starts over on
  // whatever the new server says about this client, with that server's sign-in
  // services: the screen shows them, so that server is asked which are off.
  // Without a switch nothing starts over: an account that is being made goes on,
  // and its phrase, which waits for this sheet to go, shows next.
  ShowSignInMethods(signInShows_);
  if (switched) ResetToInitialStep();
}

// ---- Account menu (iOS Shared/Views/AccountMenu.swift) ----------------------

void LoginPage::ApplyAccountIdentity(std::string const& networkName, bool guest, bool pro,
                                     bool signedIn) {
  // The avatar only exists for a session: signed out there is no identity to
  // show and no action in the menu that would make sense.
  w_.AccountMenuButton().Visibility(signedIn ? Visibility::Visible : Visibility::Collapsed);
  if (!signedIn) return;
  // The button's content is an avatar with no text, so like the terms
  // checkboxes it had NO accessible name and did not appear in the UIA tree at
  // all — it named the destination it opens, and nothing announced it.
  Automation::AutomationProperties::SetName(w_.AccountMenuButton(), Loc("account"));
  // PersonPicture derives its initials from DisplayName; a guest has no
  // network name to derive from and gets the store's word for it.
  w_.AccountAvatar().DisplayName(networkName.empty() ? Loc("guest") : H(networkName));
  w_.AccountProRing().Stroke(urnw::colors::ProGoldBrush());
  w_.AccountProRing().Visibility(pro ? Visibility::Visible : Visibility::Collapsed);
  accountGuest_ = guest;
  accountNetworkName_ = networkName;
}

void LoginPage::OnAccountMenu(IInspectable const&, RoutedEventArgs const&) {
  auto weak = w_.get_weak();
  urnw::AccountMenuActions actions;
  // the jwt claim is gone after a refresh; the balance carries the server's
  // guest (no login method)
  const bool guest = accountGuest_ || Balance().Current().guest;
  if (guest) {
    actions.onCreateAccount = [weak] {
      if (auto self = weak.get()) self->login().OpenGuestConversion();
    };
  }
  // a one-tap Bittensor key that isn't backed up asks first
  actions.onSignOut = [weak] {
    auto self = weak.get();
    if (!self) return;
    urnw::btkeysheets::RequestSignOut(self, [weak] {
      if (auto self = weak.get()) self->SignOut({.signedOut = [] { Sdk().Logout(); }});
    });
  };
  actions.onShared = [weak] {
    if (auto self = weak.get()) {
      self->login().snackbar_->Show(Loc("bonus_referral_code_copied_to_clipboard"),
                                    InfoBarSeverity::Success);
    }
  };
  urnw::ShowAccountMenu(w_.AccountMenuButton(), Sdk(), accountNetworkName_, guest,
                        std::move(actions));
}

}  // namespace urnw
