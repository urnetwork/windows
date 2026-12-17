// The sign-up steps' flow, apart from their controls: the create step (an
// email or phone with a password, a sign-in provider's identity, or a wallet),
// the verify step that may follow it, and the instant (recovery-phrase) step.
// It decides what the step's primary button sends, what the step says about
// an answer, when the form is held to what was sent, and when a new attempt
// waits. LoginPage drives it on the UI thread through a Session over SdkHost;
// the spec drives it over a fake (app/tools/sign-up-flow-tests.cpp).
//
// The sdk keeps a sign-up's idempotency key until a definitive answer, and for
// four minutes resends the first request with that key when the app calls
// networkCreate again with the same request, byte for byte (sdk API-FOR-APPS
// section 5; owner decision 3: no second account, no lost phrase). So:
//   - A create that ended without an answer (outcome_unknown, in_progress, a
//     503, a server error) leaves the sign-up waiting: the form is held, and
//     Continue resends the request as it was sent (Session::Resend: the same
//     wallet signature, referral code and tick), never one built from the
//     form again (windows audit WIN-3, WIN-4; owner decisions 6, 7).
//   - Once the sdk no longer holds it, Continue on the create step runs a
//     discovery sign-in for the identity before anything is sent again; a
//     refusal that follows an unknown outcome is discovered the same way, as
//     it may be about the account the first copy made. The instant step has
//     no identity to discover: its form is free again.
//   - A create or verify that answered a network whose client step failed
//     keeps the network: Continue runs only this device's client step
//     (Session::Register), never the create or the verify again, whose key
//     the success retired (WIN-1). The instant step's client step runs after
//     the phrase sheet's confirm, and a failure there is said, never dropped
//     (WIN-2).
//   - in_progress and retry_shortly hold Continue (apierror::RetryGate).
//
// The words of a refusal the server answered, and of the app's own failures,
// stay the page's (Line::AnswerWords, LoginPage::SignInFailureLine): only the
// lines here are the flow's.
//
// SDK-free and WinRT-free. UI thread only. Each call's answer carries the
// flow's generation: an answer to a call made before Reset is dropped here
// (SdkHost applied it already: a sign-in, a kept network token, the sdk's
// waiting sign-up).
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
      // the create step keeps its whole first request, so its waiting line
      // is its lost answer's: try again unchanged
      return step == Step::Instant ? "create_instant_waiting" : "create_network_outcome_unknown";
    case Line::Busy: return apierror::kBusyKey;
    case Line::SignInAgain: return apierror::kSignInAgainKey;
    case Line::DeviceUnconfirmed: return "login_client_outcome_unknown";
    case Line::DeviceFailed: return "create_network_client_failed";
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
  void Open() {
    if (state_ == State::Calling || state_ == State::Registering ||
        state_ == State::PhraseShown) {
      return;
    }
    if (step_ != Step::Verify && session_.SignUpWaits()) {
      state_ = State::Waiting;
      line_ = Line::Waiting;
      uncertain_ = true;
    }
  }

  // The step's primary button.
  void Continue() {
    if (!CanContinue()) return;
    switch (state_) {
      case State::Registering: Register(); return;
      case State::Waiting:
        if (session_.SignUpWaits()) {
          Call(&Session::Resend);
        } else if (step_ == Step::Create && uncertain_) {
          // the sdk no longer holds a sign-up that may have made the account
          Discover();
        } else {
          // nothing may have been made, or the instant sign-up's window
          // ended: a new sign-up
          uncertain_ = false;
          Call(&Session::Submit);
        }
        return;
      default: Call(&Session::Submit); return;
    }
  }

  // Instant: the phrase sheet was confirmed: this device's client step.
  void ConfirmPhrase() {
    if (state_ != State::PhraseShown) return;
    Register();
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
    uncertain_ = false;
    refusalDiscovered_ = false;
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
  bool CanContinue() const {
    return (state_ == State::Form || state_ == State::Waiting || state_ == State::Registering) &&
           gate_.IsOpen(now_());
  }
  // how long the gate still holds Continue, in milliseconds
  int64_t WaitMillis() const { return gate_.RemainingMillis(now_()); }
  // The form's fields are held to what was sent: a changed field would be a
  // new sign-up (for a recovery phrase, a second account), and a network
  // that exists needs no form. A waiting recovery-phrase sign-up frees its
  // form once the sdk no longer holds it (owner decision 7); a waiting create
  // stays held until its discovery has run.
  bool FormHeld() const {
    if (state_ == State::Waiting && step_ == Step::Instant) return session_.SignUpWaits();
    return state_ != State::Form && state_ != State::Done;
  }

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

  void Register() {
    state_ = State::Calling;
    line_ = Line::None;
    const uint64_t generation = generation_;
    session_.Register([this, generation](Answer answer) {
      if (generation != generation_) return;
      OnRegisterAnswer(answer);
    });
  }

  void Discover() {
    state_ = State::Calling;
    line_ = Line::None;
    const uint64_t generation = generation_;
    session_.Discover([this, generation](Discovery discovery) {
      if (generation != generation_) return;
      OnDiscovery(discovery);
    });
  }

  void OnAnswer(Answer const& answer) {
    failure_ = answer.failure;
    if (answer.ok || answer.verificationRequired) {
      state_ = State::Done;
      line_ = Line::None;
      uncertain_ = false;
      return;
    }
    if (answer.phrase) {
      state_ = State::PhraseShown;
      line_ = Line::None;
      uncertain_ = false;
      return;
    }
    if (answer.registrationPending) {
      OnRegisterAnswer(answer);
      return;
    }
    if (answer.refused) {
      // a refusal after an unknown outcome may be of the account the first
      // copy made ("Network name not available"): discover it first
      if (uncertain_ && step_ == Step::Create) {
        refusalDiscovered_ = true;
        Discover();
        return;
      }
      state_ = State::Form;
      line_ = Line::AnswerWords;
      uncertain_ = false;
      return;
    }
    const std::string& kind = answer.failure.kind;
    if (kind.empty()) {
      // the app's own flow failed (a wallet's signing, a sign-out meanwhile)
      state_ = uncertain_ ? State::Waiting : State::Form;
      line_ = Line::AnswerWords;
      return;
    }
    if (kind == apierror::kNotSent || step_ == Step::Verify) {
      state_ = State::Form;
      line_ = kind == apierror::kNotSent ? Line::SignInAgain : Line::AnswerWords;
      return;
    }
    // the sdk holds the sign-up: hold the form, and say what can be said
    state_ = State::Waiting;
    gate_.Note(answer.failure, now_());
    if (apierror::MayHaveTakenEffect(kind)) {
      uncertain_ = true;
      line_ = Line::OutcomeUnknown;
    } else if (kind == apierror::kRetryShortly) {
      line_ = uncertain_ ? Line::OutcomeUnknown : Line::Busy;
    } else {
      line_ = uncertain_ ? Line::OutcomeUnknown : Line::AnswerWords;
    }
  }

  void OnRegisterAnswer(Answer const& answer) {
    failure_ = answer.failure;
    if (answer.ok) {
      state_ = State::Done;
      line_ = Line::None;
      return;
    }
    state_ = State::Registering;
    uncertain_ = false;
    gate_.Note(answer.failure, now_());
    switch (apierror::ReactionFor(answer.failure.kind)) {
      case apierror::Reaction::Recheck:
      case apierror::Reaction::WaitThenRecheck: line_ = Line::DeviceUnconfirmed; return;
      case apierror::Reaction::Busy: line_ = Line::Busy; return;
      case apierror::Reaction::SignInAgain: line_ = Line::SignInAgain; return;
      case apierror::Reaction::Failed: line_ = Line::DeviceFailed; return;
      case apierror::Reaction::None:
        // a refusal (the client limit's, the session cap's) or the app's own
        // failure: its words, with the device's line for none
        line_ = Line::AnswerWords;
        return;
    }
  }

  void OnDiscovery(Discovery discovery) {
    discovery_ = discovery;
    const bool afterRefusal = std::exchange(refusalDiscovered_, false);
    switch (discovery) {
      case Discovery::SignedIn:
        state_ = State::Done;
        line_ = Line::None;
        uncertain_ = false;
        return;
      case Discovery::SignIn:
        state_ = State::Done;
        line_ = Line::AccountMayExist;
        uncertain_ = false;
        return;
      case Discovery::WalletSignInAgain:
        state_ = State::Done;
        line_ = Line::WalletSignInAgain;
        uncertain_ = false;
        return;
      case Discovery::NoAccount:
        // no account has the identity: the form is a new sign-up again, and
        // a refusal that led here is the server's to show
        state_ = State::Form;
        line_ = afterRefusal ? Line::AnswerWords : Line::None;
        uncertain_ = false;
        return;
      case Discovery::Failed:
      case Discovery::None:
        state_ = State::Waiting;
        line_ = Line::OutcomeUnknown;
        return;
    }
  }

  Session& session_;
  Step step_;
  apierror::RetryGate gate_;
  State state_ = State::Form;
  Line line_ = Line::None;
  Discovery discovery_ = Discovery::None;
  apierror::ApiFailure failure_;
  // an answer of this sign-up was lost: the first copy may have made the
  // account, so a refusal is discovered before it is shown
  bool uncertain_ = false;
  // the discovery running was for a refusal, which shows if no account has
  // the identity
  bool refusalDiscovered_ = false;
  uint64_t generation_ = 0;
  Now now_;
};

}  // namespace urnw::signup
