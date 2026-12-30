// The signed-out surface: account discovery, password, create-network, verify,
// password reset, the single sign-on stack (Google, Apple, Microsoft and X as
// the providers the api completes, SsoStack.h), the wallet / auth-code sign-in
// options and the guest-mode sheet. macOS Authenticate/** parity.
//
// Split out of MainWindow.xaml.cpp. The page owns its own state and drives the
// x:Name elements of the login panels through the window reference; MainWindow
// keeps the XAML event handlers (the markup binds to them by name) as one-line
// forwarders, plus the window-level LoginRoot/HomeNav swap.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>

#include "AuthSheets.h"
#include "BrowserSignInSheet.h"
#include "ControlDohSettings.h"
#include "LoginCarousel.h"
#include "SdkHost.h"
#include "SettingsSheets.h"
#include "SignInMethods.h"
#include "SignUpFlow.h"
#include "SsoButton.h"
#include "SsoStack.h"
#include "TeamSignInCard.h"
#include "UrComponents.h"
#include "VlessSheet.h"

namespace winrt::URnetwork::implementation {
struct MainWindow;
}

namespace urnw {

class LoginPage {
 public:
  explicit LoginPage(winrt::URnetwork::implementation::MainWindow& window);
  ~LoginPage();

  // debounce / cooldown timers; separate from the constructor so the window
  // controls the order in which the pages come up
  void Initialize();

  // every label on the sign-in panels, from the shared localization store
  void ApplyStrings();

  // ---- window-level calls ----
  // the flow starts over: a sign-out, a network-server switch. The signed-out
  // notice below goes with it.
  void ResetToInitialStep();
  // Why the app signed out, when the server said another device signed this
  // session out (AuthLogoutNotice.h): the initial step's notice, open until
  // its close button, the flow starting over or a sign-in. The window shows
  // it once, when it takes the notice from AppController.
  void ShowSignedOutNotice(winrt::hstring const& message);
  void HideSignedOutNotice();
  // Raise SdkHost's "nothing is connected, and here is why" on the window-level
  // snackbar. The sentence comes from SdkHost, already composed.
  void ShowModeNotice(winrt::hstring const& message, bool failed);
  // The carousel animates only while the window is on screen AND the flow is on
  // the initial step. A tray app is hidden most of its life, and a slideshow
  // nobody can see is pure wakeups (iOS gates the same timer on
  // presentationActive).
  void SetPresentationActive(bool active);
  // The sign-in screen is the window's surface, or gone with a sign-in: its
  // sign-in services are the sdk's rows (SignInMethods.h), drawn at once. The
  // server is asked which are off only while the window presents the screen, so
  // an app that is signed in, or hidden, asks nothing. A network server that
  // was changed gets rows of its own.
  void ShowSignInMethods(bool shows);
  // Coming back to the window ends a browser sign-in flow from the user's
  // side, but the SSO / wallet flows answer ONLY through the deep-link
  // callback and a closed browser sends nothing - without this the affordances
  // they disabled stayed grey until the app restarted. The SDK attempt is NOT
  // cancelled here: a late completion still lands (SdkHost's on_sso matches
  // the attempt), and a fresh click supersedes it through the SDK's answer
  // semantics, so there is nothing to undo.
  void OnWindowReactivated();
  // --preview-ui=seedphrase (Startup.h). Raise the seedphrase display sheet on
  // the BIP-39 test vector so its word grid, its refusal to be dismissed and
  // its copy button can be looked at without creating a real account — the
  // only way this sheet is otherwise reachable. Confirming does NOT register a
  // device: there is no pending instant account in preview.
  void ShowPreviewSeedphraseSheet();
  // The newly minted phrase, shown once, gating the device registration.
  // Public only because ShowPreviewSeedphraseSheet posts back into it through
  // the window's page accessor.
  winrt::fire_and_forget ShowSeedphraseSheet(std::string seedphrase);
  // The title-bar account menu's identity: avatar initials, the Pro ring, and
  // whether the menu offers "Create account". Pushed from the window's auth
  // relay, which already parses the jwt.
  void ApplyAccountIdentity(std::string const& networkName, bool guest, bool pro,
                            bool signedIn);
  // Surfaces an auth error on whichever step the user is looking at. Takes the
  // RAW string the auth relay carries: the machine tokens it can contain are
  // mapped to their friendly copy here (MapAuthErrorForDisplay), because the
  // relay also replays an error that landed while the window was away, and an
  // unmapped replay used to replace the mapped sentence with the raw token.
  void ShowErrorOnCurrentStep(std::string const& error);
  // The "Connecting from: <region>" control's text for a stored connection
  // region ("" Other / Undisclosed); the picker calls it after each save.
  void ShowConnectingFrom(std::string const& stored);
  // Reads the stored region off the UI thread into the control.
  winrt::fire_and_forget RefreshConnectingFrom();

  // True once, right after this sign-in created a network (sign-up, its
  // verification step, or an instant account): the window shows the
  // onboarding flow for it. An existing account signing in never sets it.
  bool ConsumeNewNetwork();
  // Every create-account and purchase affordance for a legacy guest network
  // (the plan card, the account menu, Get Pro, the upgrade sheet) opens the
  // in-place conversion (GuestConversionSheet): a sign-in is added to THIS
  // network and verified, so its plan and balance stay. Signing out would
  // abandon the network for good (it has no login to come back to).
  // `onClosed(done)` runs once the sheet has closed (done: the sign-in was
  // added and verified), so a purchase entry can continue to its checkout.
  // `codeUserAuth`: a sign-in added before whose code was never entered; the
  // sheet opens on that code.
  winrt::fire_and_forget OpenGuestConversion(std::function<void(bool done)> onClosed = {},
                                             std::string codeUserAuth = {});

  // Sign in with a one-time auth code, exactly as if it had been typed into
  // the auth-code sheet and Sign in pressed. Shared by that sheet (OnUseCode)
  // and the browser sign-in sheet's field: a code the person typed or pasted.
  // No link calls it: this starts by resetting the screen to the initial step,
  // which a link nobody asked for must not do. The code is a credential and is
  // never logged.
  void SignInWithAuthCode(std::string code);
  // Out of this network and in to another of the person's (Team, A3 and TM2). The page
  // says so in the sign-in's place until it is there; one that failed says why on the
  // first step and is not tried again by itself. `done` hears which, on the UI thread.
  void SwitchNetwork(std::string const& byJwt, std::function<void(bool in)> done);
  // The page as the account's sign-in on a device that stays signed in
  // (SdkHost::BeginAccountSignIn): with Back, and without what makes an account or changes
  // the server. `closed(kept)` runs on Back and on a sign-in that was kept; one that
  // wasn't says why here.
  // `whyKey` is the text that says why it is asked.
  void BeginAccountSignIn(const char* whyKey, std::function<void(bool kept)> closed);
  // The page as it is while signed out. `closed` is dropped.
  void EndAccountSignIn();
  // The sign-in through a Team's own provider (TeamSignIn.h) is somewhere else now.
  void RenderTeamSignIn();
  // What came of a sign-in with the Team's credential on this device.
  void OnTeamSignInEnded(AuthResult const& result);

  // ---- XAML event handlers (forwarded from MainWindow) ----
  void OnGetStarted(winrt::Windows::Foundation::IInspectable const&,
                    winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnSignIn(winrt::Windows::Foundation::IInspectable const&,
                winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnPasswordKeyDown(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const&);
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
  winrt::fire_and_forget OnUseCode(winrt::Windows::Foundation::IInspectable const&,
                                   winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnSignInWithBittensor(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  winrt::fire_and_forget OnSignInWithSolana(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // gates Get started on a non-empty field (iOS/android parity)
  void OnUserAuthChanged(winrt::Windows::Foundation::IInspectable const&,
                         winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
  // seedphrase sign-in step
  void OnSignInWithSeedphrase(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnSeedphraseChanged(winrt::Windows::Foundation::IInspectable const&,
                           winrt::Microsoft::UI::Xaml::Controls::TextChangedEventArgs const&);
  void OnSeedphraseSubmit(winrt::Windows::Foundation::IInspectable const&,
                          winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // instant (seedphrase-only) account step
  void OnCreateInstantAccount(winrt::Windows::Foundation::IInspectable const&,
                              winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnInstantTermsChanged(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  void OnCreateInstantSubmit(winrt::Windows::Foundation::IInspectable const&,
                             winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // The initial step's Finish signing in (owner decision 10): a network token
  // SdkHost keeps (a new account's saved sign-in, or this run's client step
  // that failed) runs its client step alone (SdkHost::RetryRegistration).
  void OnFinishSignIn(winrt::Windows::Foundation::IInspectable const&,
                      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the bottom-left "Change Network API" affordance, and the VLESS sheet its
  // VLESS button opens in its place
  winrt::fire_and_forget OnChangeNetworkServer(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the bottom-left "Sign in with browser" affordance: the browser sign-in sheet
  // (ShowBrowserSignInSheet)
  winrt::fire_and_forget OnSignInWithBrowser(
      winrt::Windows::Foundation::IInspectable const&,
      winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);
  // the title-bar avatar
  void OnAccountMenu(winrt::Windows::Foundation::IInspectable const&,
                     winrt::Microsoft::UI::Xaml::RoutedEventArgs const&);

 private:
  // Team: a Team's admin lets the person in first, or their own sign-in waits for the link
  enum class LoginStep { Initial, Password, Create, Verify, Reset, Seedphrase, Instant, Team };
  // What the create step submits: a fresh network with email + password, or one
  // with the retained wallet auth or SSO id token.
  enum class CreateMode { Password, Wallet, AuthJwt };

  void ShowLoginStep(LoginStep step);
  // ---- a Team's own provider (TeamSignInCard.cpp) ----
  void InitializeTeamSignIn();
  void RenderTeamStep(teamsignin::View const& view);
  std::unique_ptr<TeamSignInCard> teamCard_;
  LoginStep stepBeforeTeam_ = LoginStep::Initial;
  // the provider's account waits for one of the person's own
  bool teamLinks_ = false;
  // the address or number in the first step's field
  std::string TypedUserAuth() const;
  void OnAccountSignIn(std::string const& outcome);
  // while the page asks for the account's sign-in
  std::function<void(bool kept)> accountSignInClosed_;
  const char* accountSignInWhyKey_ = "account_sign_in_body";
  // The initial step's Finish signing in, shown while SdkHost keeps a token
  // whose client step never went through and the app is signed out
  // (newaccount::OffersFinishSigningIn), with the line of its last failure.
  void RenderFinishSignIn();
  void ApplyLoginRouting(urnw::LoginRouting const& routing);
  // `suggestedName` is the name the name field starts with: the server's for a
  // new X account (AuthResult::network_name), "" otherwise. It stays editable.
  void EnterCreateStep(std::string const& userAuth, CreateMode mode,
                       std::string const& suggestedName = std::string());
  void EnterVerifyStep(std::string const& userAuth);
  void ShowLoginErrorFor(LoginStep step, winrt::hstring const& message);
  // A code the server did not send, on the verify step; false when it was sent
  // (the caller says so, or not, as before).
  bool ShowVerifySendError(urnw::VerifySendNotice const& notice);
  // A reset link the server did not send, on the reset step; false when it was
  // sent.
  bool ShowPasswordResetError(urnw::VerifySendNotice const& notice);
  // Counts the rate-limit notices down and turns Resend / Send back on once
  // the retry time has passed (rateLimitTimer_ tick).
  void RefreshRateLimits();
  void StartRateLimitTimer();
  // the initial step's URInlineErrorText; empty message hides it
  void SetInitialLoginError(winrt::hstring const& message);
  // Get started is enabled only for a non-empty field with no discovery in
  // flight; several paths re-enable the sign-in affordances and all of them go
  // through here rather than writing `true`.
  void UpdateGetStartedEnabled();
  void ShowNameCheck();        // the name's supporting line for the sdk's name check
  // The create form's referral code field is the sdk's urnet::ReferralCodeEntry
  // (owner 2026-12-08: "Fix now, through the SDK"): one per create form,
  // opened as the form opens (EnterCreateStep) and closed when it goes away
  // (another step, or the page).
  void OpenBonusEntry();
  void CloseBonusEntry();
  // the entry's snapshot, on the UI thread: the chip or the line its verdict says
  void ApplyBonusEntry(urnet::ReferralCodeEntrySnapshot const& entry);
  void ValidateCreateForm();   // gates the Continue button
  void SubmitVerifyCode();
  // ---- the sign-up steps' flows (SignUpFlow.h) ----
  // The calls of a step's flow, over SdkHost, each answered on the UI thread
  // (defined in LoginPage.cpp).
  class SignUpSession;
  // The step's own call, from its form, answering its flow: networkCreate with
  // the create form, authVerify with the typed code, networkCreate for an
  // instant account.
  void SubmitCreate(std::function<void(signup::Answer)> done);
  void SubmitVerify(std::function<void(signup::Answer)> done);
  void SubmitInstant(std::function<void(signup::Answer)> done);
  // The create step's kept request, sent again as it was (SdkHost::
  // ResendCreateNetwork), answering its flow.
  void ResendCreate(std::function<void(signup::Answer)> done);
  // A step's client step alone: the instant account's first, after its phrase
  // (ConfirmInstantAccount), else the kept sign-in's (RetryRegistration).
  void RegisterDevice(signup::Step step, std::function<void(signup::Answer)> done);
  // The create step's discovery sign-in (SdkHost::DiscoverKeptSignUp), and
  // where it takes the page: a sign-in step with the notice, the wallet's
  // sign-in, or back to the form.
  void DiscoverSignUp(std::function<void(signup::Discovery)> done);
  void ApplyCreateDiscovery(signup::Discovery discovery);
  // the identity the create step signs up (SdkHost::CreateWaitsFor)
  urnw::CreateNetworkParams CreateIdentity() const;
  // The form a waiting sign-up sent, drawn back from what the sdk holds
  // (SdkHost::WaitingSignUpOf), as the step opens with its form held.
  void ShowWaitingCreateForm();
  void ShowWaitingInstantForm();
  // The sign-up steps' controls again while a call runs or a wait holds
  // Continue (signUpTimer_), never their lines.
  void RefreshSignUpControls();
  void StartSignUpTimer();
  // A step's progress while its flow's call runs: the ring, and "Still
  // working" once it has run DefaultKeyedCallProgressSettings' while (owner
  // decision 8; windows audit WIN-13). No timer here ends the call: the sdk's
  // deadline does.
  void RenderSignUpProgress(signup::SignUpFlow const& flow,
                            std::optional<std::chrono::steady_clock::time_point>& startedAt,
                            winrt::Microsoft::UI::Xaml::Controls::StackPanel const& progress,
                            winrt::Microsoft::UI::Xaml::Controls::TextBlock const& stillWorking);
  // Draw a step from its flow and the last answer: the controls the flow holds
  // or allows, and the line it says.
  void RenderCreateStep();
  void RenderVerifyStep();
  void RenderInstantStep();
  // the instant step's controls alone, as its form changes
  void RenderInstantControls();
  void SetWalletSignInEnabled(bool enabled);
  void ApplyWalletSignInResult(urnw::AuthResult const& result);
  // The one place bridge error tokens become display copy. Google's web flow
  // answers error=not_configured while the production api vault lacks
  // sign_in_oauth; the raw token reads as a broken app on the login screen.
  // Every other error passes through as-is.
  winrt::hstring MapAuthErrorForDisplay(std::string const& error);
  // A failed sign-in step's line, by the sdk's one rule for a failed
  // sign-in's words on every app (urnet::signInErrorText, which SdkHost
  // applies into refusalText): the machine tokens' words
  // (MapAuthErrorForDisplay), else the server's words for its refusal, else
  // the line for a failed call's sign-in kind (`signInFailureKind`,
  // AuthResult::signInFailureKind: too many tries, could not connect, busy),
  // else the step's own `generic` line. `error`, Go's words or a raw response
  // body, is never shown.
  winrt::hstring SignInFailureLine(std::string const& error, std::string const& refusalText,
                                   winrt::hstring const& generic,
                                   std::string const& signInFailureKind);
  // Google, Apple, Microsoft or X, a button of the single sign-on stack: open
  // the provider's sign-in page and wait for the api's
  // urnetwork://oauth/<provider> answer, with the button's spinner in its
  // logo's place. A service the server switched off opens nothing: the error
  // line says so, and what to do instead.
  void StartSsoSignIn(sso::Provider provider);
  // ---- the single sign-on stack (SsoStack.h) ----
  // The stack's buttons for the sdk's rows (SignInMethods.h), in its order,
  // with the enabled and in-flight state they had, a service that is off
  // greyed; unchanged buttons are kept.
  void RenderSsoStack();
  // seedphrase step: word count -> the warning line + the submit gate
  void ValidateSeedphrase();
  // Empty the seedphrase field. It is UIA-readable (and writable) by any
  // process for as long as it holds anything, so nothing may leave a phrase
  // sitting in it.
  void ClearSeedphraseField();
  // The browser sign-in sheet (BrowserSignInSheet.h). Holds the single-sheet gate for as
  // long as the sheet shows, and signs in with the code the person pasted into its field
  // once the sheet is gone.
  winrt::fire_and_forget ShowBrowserSignInSheet();
  // Give the sign-in affordances their height FIRST and the hero carousel
  // whatever is left, so Sign in with Seedphrase / Create Instant Account /
  // Change Network API are never pushed below the fold. Re-run on every size
  // change of the scroll viewport or the column.
  void ApplyLoginLayout();
  // run the carousel only when it is on the initial step, on screen, and its
  // slot has not been collapsed by the layout above
  void UpdateCarouselRunning();
  // Name the icon-plus-text pills and the icon tiles for UIA: their content is
  // a panel, not a string, so ContentControl derives no name from it, and a
  // tile's caption is a short word where the name should be the sentence.
  void ApplySignInAutomationNames();

  winrt::URnetwork::implementation::MainWindow& w_;

  // sign-in flow state (UI thread only)
  LoginStep loginStep_ = LoginStep::Initial;
  // guards ApplyLoginLayout against the SizeChanged its own writes raise
  bool inLayoutPass_ = false;
  std::string loginUserAuth_;      // the echoed user auth driving the current step
  bool discoveringLogin_ = false;  // authLogin discovery in flight
  CreateMode createMode_ = CreateMode::Password;  // what the create step submits
  bool newNetworkPending_ = false;  // see ConsumeNewNetwork
  bool verifyIsNewNetwork_ = false;  // the verify step follows a sign-up
  // the code ended the password from the sign-up; kept across the tries of
  // this device's own step, whose answers don't know it
  bool passwordRetired_ = false;
  bool sendingReset_ = false;
  // Every SetWalletSignInEnabled(false) call arms this: those attempts (the
  // SSO / wallet browser round trips, the auth code) re-enable the affordances
  // only from their SDK callback, and a browser the user closed never delivers
  // one. OnWindowReactivated is the re-enable of last resort for exactly this
  // state, so no other path may set it.
  bool walletSignInInFlight_ = false;
  // SwitchNetwork's sign-in is on its way
  bool switchingNetwork_ = false;
  // The sign-in services offered and which are off; open while the sign-in
  // screen is the window's surface (ShowSignInMethods).
  SignInMethods signInMethods_;
  bool signInShows_ = false;
  // The single sign-on stack's buttons, in the order shown.
  std::vector<kit::SsoButton> ssoButtons_;
  // the stack's enabled state (SetWalletSignInEnabled) and the provider whose
  // flow is in flight, which a rebuilt stack keeps
  bool ssoEnabled_ = true;
  std::optional<sso::Provider> ssoInFlight_;
  // the create form's referral code field: the sdk normalizes the code,
  // debounces and checks it, and decides what network create carries; none
  // while no create form shows. The generation drops a closed field's late
  // snapshots.
  urnet::ReferralCodeEntry bonusEntry_;
  urnet::Sub bonusEntrySub_;
  uint32_t bonusEntryGeneration_ = 0;
  // resend-code hold (the sdk's, urnet::defaultVerifyResendSettings)
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer resendCooldownTimer_{nullptr};
  // after the server refused a code / reset link for too many attempts:
  // Resend / Send stay off until the retry time, with a 1s tick counting the
  // notice down
  urnw::ResendCooldown verifyRateLimit_;
  urnw::ResendCooldown resetRateLimit_;
  std::string resetRateLimitUserAuth_;  // the account resetRateLimit_ is for
  // the rate-limit line last shown, so the tick only rewrites its own notice
  winrt::hstring verifyRateLimitText_;
  winrt::hstring resetRateLimitText_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer rateLimitTimer_{nullptr};

  // seedphrase / instant-account step state (UI thread only)
  bool seedphraseLoggingIn_ = false;
  // Finish signing in (RenderFinishSignIn): its client step runs, the line its
  // last failure left, the hold after in_progress or retry_shortly, and the
  // one-shot tick that draws it again when the hold ends
  bool finishingSignIn_ = false;
  winrt::hstring finishSignInError_;
  apierror::RetryGate finishSignInGate_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer finishSignInTimer_{nullptr};
  // The sign-up steps' flows and their sessions, made with the page; UI thread
  // only. The last answer of each step's call is kept for the page's words
  // (SignInFailureLine); the instant one without its phrase.
  std::unique_ptr<SignUpSession> createSession_;
  std::unique_ptr<SignUpSession> verifySession_;
  std::unique_ptr<SignUpSession> instantSession_;
  std::unique_ptr<signup::SignUpFlow> createFlow_;
  std::unique_ptr<signup::SignUpFlow> verifyFlow_;
  std::unique_ptr<signup::SignUpFlow> instantFlow_;
  urnw::AuthResult createAnswer_;
  urnw::AuthResult verifyAnswer_;
  std::string instantAnswerError_;
  std::string instantAnswerRefusalText_;
  std::string instantAnswerSignInFailureKind_;
  // the phrase sheet was confirmed: the instant step's next client step is
  // the confirm's (ConfirmInstantAccount), every later one a retry
  bool instantConfirmPending_ = false;
  // a 1 s tick while a sign-up step's call runs or a wait holds its Continue
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer signUpTimer_{nullptr};
  // when the create and instant steps' running calls started, for "Still
  // working"
  std::optional<std::chrono::steady_clock::time_point> createCallStartedAt_;
  std::optional<std::chrono::steady_clock::time_point> instantCallStartedAt_;
  apierror::KeyedCallProgressSettings progressSettings_ = apierror::DefaultKeyedCallProgressSettings();
  // what the title-bar account menu should offer (pushed by ApplyAccountIdentity)
  bool accountGuest_ = false;
  std::string accountNetworkName_;
  std::unique_ptr<urnw::LoginCarousel> carousel_;
  bool presentationActive_ = false;
  std::shared_ptr<urnw::SeedphraseDisplaySheet> seedphraseSheet_;
  // a new account's phrase while another sheet holds the window (the crash
  // question's, say): ShowSeedphraseSheet again in a moment
  void WaitForSheet(std::string seedphrase);
  void DropWaitingSeedphrase();
  std::string waitingSeedphrase_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer seedphraseRetry_{nullptr};
  std::shared_ptr<urnw::BrowserSignInSheet> browserSignInSheet_;
  std::shared_ptr<urnw::NetworkServerSheet> networkServerSheet_;
  std::shared_ptr<urnw::VlessSheet> vlessSheet_;
  std::shared_ptr<urnw::ControlDohSheet> controlDohSheet_;
  // the stored connection region the "Connecting from" control shows
  std::string connectingFrom_;
  std::shared_ptr<urnw::GuestConversionSheet> guestConversionSheet_;
  // "Seedphrase copied" / "Referral link copied" acknowledgements
  std::unique_ptr<urnw::kit::Snackbar> snackbar_;
};

}  // namespace urnw
