// The sign-up steps' flow, apart from their controls: the create step (an
// email or phone with a password, a sign-in provider's identity, or a wallet),
// the verify step that may follow it, and the instant (recovery-phrase) step.
// It decides what the step's primary button sends, what the step says about
// an answer, when the form is held to what was sent, and when a new attempt
// waits. LoginPage drives it on the UI thread through a Session over SdkHost;
// the spec drives it over a fake (app/tools/sign-up-flow-tests.cpp).
//
// As the steps behave today: the primary button always submits the form
// again, every failure shows the page's words for its answer, and the
// instant step's client step runs after the phrase sheet's confirm with its
// answer dropped.
//
// The words of a refusal the server answered, and of the app's own failures,
// stay the page's (Line::AnswerWords, LoginPage::SignInFailureLine): only the
// lines here are the flow's.
//
// SDK-free and WinRT-free. UI thread only. Each call's answer carries the
// flow's generation: an answer to a call made before Reset is dropped here.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>

#include "ApiErrorKind.h"

namespace urnw::signup {

// The step a flow drives.
enum class Step { Create, Verify, Instant };

// One answer of a step's call, as the flow reads it.
struct Answer {
  // signed in
  bool ok = false;
  // create: the account waits for its code (the verify step)
  bool verificationRequired = false;
  // instant: the recovery phrase came back, for the sheet
  bool phrase = false;
  // a network exists for this sign-in, but this device's client step failed
  bool registrationPending = false;
  // the server answered with a refusal (its words, a token, or no network)
  bool refused = false;
  // the call's own failure by the sdk's kind, "" when the server answered or
  // the app's own flow failed (a wallet's signing, a sign-out meanwhile)
  apierror::ApiFailure failure;
};

// What a discovery sign-in found for the waiting sign-up's identity.
enum class Discovery {
  None,
  // the account exists, and this device signed in to it
  SignedIn,
  // the account exists: its sign-in step (password, code), with a notice
  SignIn,
  // a wallet's account: sign with the wallet again
  WalletSignInAgain,
  // nothing has the identity
  NoAccount,
  // it couldn't tell
  Failed,
};

// The calls a step makes. Each answers on the UI thread, once.
class Session {
 public:
  virtual ~Session() = default;
  // The step's own call from its form: networkCreate (create, instant) or
  // authVerify (verify), and the client step after a network.
  virtual void Submit(std::function<void(Answer)> done) = 0;
  // The waiting sign-up's request again, its bytes as they were sent.
  virtual void Resend(std::function<void(Answer)> done) = 0;
  // This device's client step alone, with the network token the step's call
  // answered.
  virtual void Register(std::function<void(Answer)> done) = 0;
  // A discovery sign-in for the waiting sign-up's identity.
  virtual void Discover(std::function<void(Discovery)> done) = 0;
  // Whether the sdk still holds this step's sign-up to resume
  // (Api.PendingSignUp).
  virtual bool SignUpWaits() const = 0;
};

enum class State {
  // the form is the person's: Continue submits it
  Form,
  // a call runs
  Calling,
  // an answer was lost: the form is held, and Continue resends it (or
  // discovers, once the sdk no longer holds it)
  Waiting,
  // instant: the phrase sheet shows; its confirm runs the client step
  PhraseShown,
  // a network exists: Continue runs only this device's client step
  Registering,
  // signed in, or routed on (the verify step, a discovered sign-in)
  Done,
};

// What the step says, besides its controls.
enum class Line {
  None,
  // the page's words for the last answer (a refusal, the app's own failure,
  // a plain failure): SignInFailureLine with the step's own line
  AnswerWords,
  // couldn't confirm the account was created: Continue again, unchanged
  OutcomeUnknown,
  // a sign-up waited since before the step opened: Continue finishes it
  Waiting,
  Busy,
  SignInAgain,
  // the account exists; couldn't confirm this device signed in
  DeviceUnconfirmed,
  // the account exists; this device couldn't sign in
  DeviceFailed,
  // the discovery found the account: sign in to it
  AccountMayExist,
  // the discovery needs the wallet's signature again
  WalletSignInAgain,
};

// The store key of a flow line on a step; "" for None and AnswerWords, which
// are the page's.
inline const char* LineKey(Step step, Line line) {
  switch (line) {
    case Line::OutcomeUnknown:
      return step == Step::Instant ? "create_instant_outcome_unknown"
                                   : "create_network_outcome_unknown";
    case Line::Waiting:
      return step == Step::Instant ? "create_instant_waiting" : "create_network_waiting";
    case Line::Busy: return apierror::kBusyKey;
    case Line::SignInAgain: return apierror::kSignInAgainKey;
    case Line::DeviceUnconfirmed: return "login_client_outcome_unknown";
    case Line::DeviceFailed: return "login_client_failed";
    case Line::AccountMayExist: return "create_network_account_may_exist";
    case Line::WalletSignInAgain: return "create_network_wallet_sign_in_again";
    case Line::None:
    case Line::AnswerWords: return "";
  }
  return "";
}

class SignUpFlow {
 public:
  using Clock = std::chrono::steady_clock;

  using Now = std::function<Clock::time_point()>;

  // `now` is the clock the gate reads; the app passes steady_clock's.
  SignUpFlow(Session& session, Step step,
             apierror::RetryGateSettings gateSettings = apierror::DefaultRetryGateSettings(),
             Now now = [] { return Clock::now(); })
      : session_(session), step_(step), gate_(gateSettings), now_(std::move(now)) {}

  SignUpFlow(SignUpFlow const&) = delete;
  SignUpFlow& operator=(SignUpFlow const&) = delete;

  // The step opened. A sign-up the sdk still holds (an earlier visit's, or a
  // recovery-phrase sign-up from before a restart) holds the form, and
  // Continue finishes it.
  void Open() {}

  // The step's primary button.
  void Continue() {
    if (!CanContinue()) return;
    Call(&Session::Submit);
  }

  // Instant: the phrase sheet was confirmed: this device's client step.
  void ConfirmPhrase() {
    if (state_ != State::PhraseShown) return;
    // the step is left as it was, Create enabled
    state_ = State::Form;
    session_.Register([](Answer) {});
  }

  // Instant: the sheet went away unconfirmed. The network is the sdk's and
  // SdkHost's now; the step says it failed.
  void PhraseLost() {
    if (state_ != State::PhraseShown) return;
    state_ = State::Form;
    line_ = Line::AnswerWords;
  }

  // The flow starts over: another identity, a sign-out, a network switch.
  void Reset() {
    ++generation_;
    state_ = State::Form;
    line_ = Line::None;
    discovery_ = Discovery::None;
    failure_ = apierror::ApiFailure{};
    gate_.Clear();
  }

  Step GetStep() const { return step_; }
  State GetState() const { return state_; }
  Line GetLine() const { return line_; }
  Discovery GetDiscovery() const { return discovery_; }
  apierror::ApiFailure const& LastFailure() const { return failure_; }
  bool Running() const { return state_ == State::Calling; }
  // false while a call runs, the gate holds, the sheet shows or the flow is
  // done
  bool CanContinue() const { return state_ == State::Form && gate_.IsOpen(now_()); }
  // how long the gate still holds Continue, in milliseconds
  int64_t WaitMillis() const { return gate_.RemainingMillis(now_()); }
  // The form's fields are held to what was sent.
  bool FormHeld() const { return false; }

 private:
  using Submitter = void (Session::*)(std::function<void(Answer)>);

  void Call(Submitter submit) {
    state_ = State::Calling;
    line_ = Line::None;
    const uint64_t generation = generation_;
    (session_.*submit)([this, generation](Answer answer) {
      if (generation != generation_) return;
      OnAnswer(answer);
    });
  }

  void OnAnswer(Answer const& answer) {
    failure_ = answer.failure;
    if (answer.ok || answer.verificationRequired) {
      state_ = State::Done;
      line_ = Line::None;
      return;
    }
    if (answer.phrase) {
      state_ = State::PhraseShown;
      line_ = Line::None;
      return;
    }
    // every failure, a failed client step included: the page's words, and
    // the form submits again
    state_ = State::Form;
    line_ = Line::AnswerWords;
  }

  Session& session_;
  Step step_;
  apierror::RetryGate gate_;
  State state_ = State::Form;
  Line line_ = Line::None;
  Discovery discovery_ = Discovery::None;
  apierror::ApiFailure failure_;
  uint64_t generation_ = 0;
  Now now_;
};

}  // namespace urnw::signup
