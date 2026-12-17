// Executable spec for the sign-up steps' flow (App/SignUpFlow.h): what the
// create, verify and instant steps' primary button sends after each answer,
// what the step says, when the form is held and when Continue waits. The
// session is a fake that records each call and answers when the spec says;
// the clock is the spec's. Run on any host with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sign-up-flow-tests.cpp -o /tmp/sign-up-flow-tests && /tmp/sign-up-flow-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <chrono>
#include <functional>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "SignUpFlow.h"

using namespace urnw::signup;
namespace apierror = urnw::apierror;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << std::endl;
  }
}

// Records the flow's calls and answers them when the spec says, in order.
class FakeSession final : public Session {
 public:
  void Submit(std::function<void(Answer)> done) override { Record("submit", std::move(done)); }
  void Resend(std::function<void(Answer)> done) override { Record("resend", std::move(done)); }
  void Register(std::function<void(Answer)> done) override { Record("register", std::move(done)); }
  void Discover(std::function<void(Discovery)> done) override {
    calls.push_back("discover");
    discoveries.push_back(std::move(done));
  }
  bool SignUpWaits() const override { return waits; }

  void AnswerWith(Answer answer) {
    if (answers.empty()) {
      Check(false, "an answer was given with no call waiting for it");
      return;
    }
    auto done = std::move(answers.front());
    answers.erase(answers.begin());
    done(answer);
  }
  void Discovered(Discovery discovery) {
    if (discoveries.empty()) {
      Check(false, "a discovery was given with no discovery running");
      return;
    }
    auto done = std::move(discoveries.front());
    discoveries.erase(discoveries.begin());
    done(discovery);
  }

  std::vector<std::string> calls;
  bool waits = false;

 private:
  void Record(const char* call, std::function<void(Answer)> done) {
    calls.push_back(call);
    answers.push_back(std::move(done));
  }
  std::vector<std::function<void(Answer)>> answers;
  std::vector<std::function<void(Discovery)>> discoveries;
};

struct FakeClock {
  SignUpFlow::Clock::time_point now = SignUpFlow::Clock::time_point{} + std::chrono::hours(1);
  void Advance(int64_t millis) { now += std::chrono::milliseconds(millis); }
};

apierror::RetryGateSettings SpecGate() {
  return apierror::RetryGateSettings{.inProgressWaitMillis = 5000, .retryShortlyFloorMillis = 1000};
}

// A flow over `session` on `step`, its gate on `clock`.
struct Harness {
  explicit Harness(Step step) : flow(session, step, SpecGate(), [this] { return clock.now; }) {}
  FakeSession session;
  FakeClock clock;
  SignUpFlow flow;
};

Answer Failure(const char* kind, int64_t retryAfterMillis = 0) {
  Answer answer;
  answer.failure = apierror::ApiFailure{.kind = kind, .retryAfterMillis = retryAfterMillis};
  return answer;
}

Answer DeviceFailure(const char* kind) {
  Answer answer = Failure(kind);
  answer.registrationPending = true;
  return answer;
}

Answer Refused() {
  Answer answer;
  answer.refused = true;
  return answer;
}

std::string Calls(const FakeSession& session) {
  std::string out;
  for (const auto& call : session.calls) out += (out.empty() ? "" : ",") + call;
  return out;
}

// ---- the answers that end a step, as they always have ----------------------

void TestTheAnswersThatEndAStep() {
  Harness signedIn(Step::Create);
  signedIn.flow.Continue();
  Check(signedIn.flow.Running() && !signedIn.flow.CanContinue(), "a create runs; Continue waits for it");
  Answer ok;
  ok.ok = true;
  signedIn.session.AnswerWith(ok);
  Check(signedIn.flow.GetState() == State::Done && signedIn.flow.GetLine() == Line::None,
        "signed in: done");

  Harness verify(Step::Create);
  verify.flow.Continue();
  Answer code;
  code.verificationRequired = true;
  verify.session.AnswerWith(code);
  Check(verify.flow.GetState() == State::Done, "a code to enter: the verify step");

  Harness instant(Step::Instant);
  instant.flow.Continue();
  Answer phrase;
  phrase.phrase = true;
  instant.session.AnswerWith(phrase);
  Check(instant.flow.GetState() == State::PhraseShown && !instant.flow.CanContinue(),
        "an instant account's phrase: the sheet, and Continue waits for its confirm");
}

void TestAPlainRefusalShowsItsWords() {
  Harness h(Step::Create);
  h.flow.Continue();
  h.session.AnswerWith(Refused());
  Check(h.flow.GetState() == State::Form && h.flow.GetLine() == Line::AnswerWords,
        "a refusal: the page's words for it, and the form is the person's");
  Check(Calls(h.session) == "submit", "a refusal with no lost answer before it is not discovered");
  Check(!h.flow.FormHeld(), "a refused form is free");
}

// ---- WIN-1: a network whose device step failed -----------------------------

void TestASignUpWhoseDeviceStepFailedRegistersOnly() {
  Harness h(Step::Create);
  h.flow.Continue();
  h.session.AnswerWith(DeviceFailure(apierror::kOutcomeUnknown));
  Check(h.flow.GetState() == State::Registering, "a network whose client step failed: registering");
  Check(h.flow.GetLine() == Line::DeviceUnconfirmed,
        "the account exists; couldn't confirm this device signed in");
  h.flow.Continue();
  h.session.AnswerWith(Failure(apierror::kFailed));
  Check(h.flow.GetLine() == Line::DeviceFailed, "a plain failure of the client step: its line");
  h.flow.Continue();
  Check(Calls(h.session) == "submit,register,register",
        "a sign-up whose device step failed registers only, never creates the network again (" +
            Calls(h.session) + ")");
  Answer ok;
  ok.ok = true;
  h.session.AnswerWith(ok);
  Check(h.flow.GetState() == State::Done, "the client step signed in: done");
}

void TestAVerifyWhoseDeviceStepFailedRegistersOnly() {
  Harness h(Step::Verify);
  h.flow.Continue();
  h.session.AnswerWith(DeviceFailure(apierror::kRetryShortly));
  Check(h.flow.GetLine() == Line::Busy, "the client step was busy: busy");
  Check(h.flow.FormHeld(), "the used code is not asked for again");
  h.clock.Advance(1000);
  h.flow.Continue();
  Check(Calls(h.session) == "submit,register",
        "a verify whose device step failed registers only, never verifies the used code again (" +
            Calls(h.session) + ")");
}

void TestADeviceStepInProgressWaits() {
  Harness h(Step::Create);
  h.flow.Continue();
  h.session.AnswerWith(DeviceFailure(apierror::kInProgress));
  h.clock.Advance(4999);
  Check(!h.flow.CanContinue() && h.flow.WaitMillis() == 1, "in_progress: Continue waits");
  h.flow.Continue();
  Check(Calls(h.session) == "submit", "nothing is sent while the first copy may run");
  h.clock.Advance(1);
  h.flow.Continue();
  Check(Calls(h.session) == "submit,register", "after the wait: the client step");
}

// ---- WIN-2: the instant account's client step after the phrase -------------

void TestTheInstantConfirmRegistersAndSaysWhenItFails() {
  Harness h(Step::Instant);
  h.flow.Continue();
  Answer phrase;
  phrase.phrase = true;
  h.session.AnswerWith(phrase);
  h.flow.ConfirmPhrase();
  h.session.AnswerWith(Failure(apierror::kOutcomeUnknown));
  Check(h.flow.GetState() == State::Registering && h.flow.GetLine() == Line::DeviceUnconfirmed,
        "a client step that failed after the phrase is said, never dropped");
  h.flow.Continue();
  Check(Calls(h.session) == "submit,register,register",
        "Create after it registers the account just made, never a second account (" +
            Calls(h.session) + ")");
}

// ---- WIN-3, WIN-4: a sign-up whose answer was lost -------------------------

void TestALostCreateResendsTheRequestAsSent() {
  Harness h(Step::Create);
  h.session.waits = true;
  h.flow.Continue();
  h.session.AnswerWith(Failure(apierror::kOutcomeUnknown));
  Check(h.flow.GetState() == State::Waiting && h.flow.GetLine() == Line::OutcomeUnknown,
        "a lost answer: couldn't confirm the account was created");
  Check(h.flow.FormHeld(), "the form is held to what was sent");
  h.flow.Continue();
  Check(Calls(h.session) == "submit,resend",
        "Continue resends the waiting request as it was sent, never the form again (" +
            Calls(h.session) + ")");
  Answer ok;
  ok.ok = true;
  h.session.AnswerWith(ok);
  Check(h.flow.GetState() == State::Done, "the first copy's account signs in");
}

void TestBusyHoldsContinueForTheServersWait() {
  Harness h(Step::Create);
  h.session.waits = true;
  h.flow.Continue();
  h.session.AnswerWith(Failure(apierror::kRetryShortly, 1500));
  Check(h.flow.GetLine() == Line::Busy, "retry_shortly: busy");
  h.clock.Advance(1499);
  h.flow.Continue();
  Check(Calls(h.session) == "submit", "retry_shortly with 1500 ms: nothing before 1500 ms");
  h.clock.Advance(1);
  h.flow.Continue();
  Check(Calls(h.session) == "submit,resend", "retry_shortly with 1500 ms: the resend at 1500 ms");
}

void TestALostCreatePastTheWindowIsDiscovered() {
  Harness found(Step::Create);
  found.session.waits = true;
  found.flow.Continue();
  found.session.AnswerWith(Failure(apierror::kInProgress));
  found.clock.Advance(5000);
  found.session.waits = false;
  found.flow.Continue();
  Check(Calls(found.session) == "submit,discover",
        "past the sdk's window, Continue discovers before anything is sent again (" +
            Calls(found.session) + ")");
  found.session.Discovered(Discovery::SignIn);
  Check(found.flow.GetState() == State::Done && found.flow.GetLine() == Line::AccountMayExist,
        "the account exists: its sign-in, with the notice");

  Harness none(Step::Create);
  none.session.waits = true;
  none.flow.Continue();
  none.session.AnswerWith(Failure(apierror::kOutcomeUnknown));
  none.session.waits = false;
  none.flow.Continue();
  none.session.Discovered(Discovery::NoAccount);
  Check(none.flow.GetState() == State::Form && !none.flow.FormHeld() &&
            none.flow.GetLine() == Line::None,
        "no account has the identity: the form is free again");
  none.flow.Continue();
  Check(Calls(none.session) == "submit,discover,submit", "and the next Continue is a new sign-up");

  Harness unsure(Step::Create);
  unsure.session.waits = true;
  unsure.flow.Continue();
  unsure.session.AnswerWith(Failure(apierror::kOutcomeUnknown));
  unsure.session.waits = false;
  unsure.flow.Continue();
  unsure.session.Discovered(Discovery::Failed);
  Check(unsure.flow.GetState() == State::Waiting && unsure.flow.FormHeld() &&
            unsure.flow.GetLine() == Line::OutcomeUnknown,
        "a discovery that can't tell: couldn't confirm, still held");
}

void TestARefusalAfterALostAnswerIsDiscoveredFirst() {
  Harness found(Step::Create);
  found.session.waits = true;
  found.flow.Continue();
  found.session.AnswerWith(Failure(apierror::kOutcomeUnknown));
  found.flow.Continue();
  found.session.AnswerWith(Refused());
  Check(Calls(found.session) == "submit,resend,discover",
        "a refusal after a lost answer is discovered before it is shown (" + Calls(found.session) + ")");
  found.session.Discovered(Discovery::WalletSignInAgain);
  Check(found.flow.GetState() == State::Done && found.flow.GetLine() == Line::WalletSignInAgain,
        "a wallet's account: sign with the wallet again");

  Harness none(Step::Create);
  none.session.waits = true;
  none.flow.Continue();
  none.session.AnswerWith(Failure(apierror::kOutcomeUnknown));
  none.flow.Continue();
  none.session.AnswerWith(Refused());
  none.session.Discovered(Discovery::NoAccount);
  Check(none.flow.GetState() == State::Form && none.flow.GetLine() == Line::AnswerWords,
        "no account has the identity: the refusal is the server's to show");

  Harness signedIn(Step::Create);
  signedIn.session.waits = true;
  signedIn.flow.Continue();
  signedIn.session.AnswerWith(Failure(apierror::kOutcomeUnknown));
  signedIn.flow.Continue();
  signedIn.session.AnswerWith(Refused());
  signedIn.session.Discovered(Discovery::SignedIn);
  Check(signedIn.flow.GetState() == State::Done && signedIn.flow.GetLine() == Line::None,
        "the discovery signed in to the account: done");
}

void TestTheInstantFormIsHeldWhileItsSignUpWaits() {
  Harness h(Step::Instant);
  h.session.waits = true;
  h.flow.Open();
  Check(h.flow.GetState() == State::Waiting && h.flow.GetLine() == Line::Waiting,
        "a recovery-phrase sign-up that waits when the step opens: Create finishes it");
  Check(h.flow.FormHeld(), "the instant form is held while its sign-up waits");
  h.flow.Continue();
  Check(Calls(h.session) == "resend", "Create resends it");
  h.session.AnswerWith(Failure(apierror::kOutcomeUnknown));
  Check(h.flow.GetLine() == Line::OutcomeUnknown && h.flow.FormHeld(),
        "a lost answer again: couldn't confirm, still held");
  h.session.waits = false;
  Check(!h.flow.FormHeld(), "the sdk's window ended: the form is free (owner decision 7)");
  h.flow.Continue();
  Check(Calls(h.session) == "resend,submit", "and Create is a new sign-up");

  Harness none(Step::Instant);
  none.flow.Open();
  Check(none.flow.GetState() == State::Form && !none.flow.FormHeld(),
        "nothing waits: the form is the person's");
}

void TestNotSentSaysSignInAgain() {
  Harness h(Step::Create);
  h.flow.Continue();
  h.session.AnswerWith(Failure(apierror::kNotSent));
  Check(h.flow.GetState() == State::Form && h.flow.GetLine() == Line::SignInAgain,
        "not_sent: nothing ran; sign in again");
}

void TestALateAnswerAfterResetIsDropped() {
  Harness h(Step::Create);
  h.flow.Continue();
  h.flow.Reset();
  Answer ok;
  ok.ok = true;
  h.session.AnswerWith(ok);
  Check(h.flow.GetState() == State::Form, "an answer to a call before Reset is SdkHost's, not this flow's");
}

void TestTheLineKeys() {
  Check(std::string(LineKey(Step::Create, Line::OutcomeUnknown)) == "create_network_outcome_unknown" &&
            std::string(LineKey(Step::Instant, Line::OutcomeUnknown)) == "create_instant_outcome_unknown",
        "couldn't confirm the account was created, per step");
  Check(std::string(LineKey(Step::Create, Line::Waiting)) == "create_network_outcome_unknown" &&
            std::string(LineKey(Step::Instant, Line::Waiting)) == "create_instant_waiting",
        "a sign-up waits: the instant step's own line, the create step's lost answer's");
  Check(LineKey(Step::Create, Line::Busy) == std::string(apierror::kBusyKey) &&
            LineKey(Step::Verify, Line::SignInAgain) == std::string(apierror::kSignInAgainKey),
        "busy and sign in again are the shared lines");
  Check(std::string(LineKey(Step::Verify, Line::DeviceUnconfirmed)) == "login_client_outcome_unknown" &&
            std::string(LineKey(Step::Instant, Line::DeviceFailed)) == "create_network_client_failed",
        "the device step's lines");
  Check(std::string(LineKey(Step::Create, Line::None)).empty() &&
            std::string(LineKey(Step::Create, Line::AnswerWords)).empty(),
        "the page's own words have no key here");
}

}  // namespace

int main() {
  TestTheAnswersThatEndAStep();
  TestAPlainRefusalShowsItsWords();
  TestASignUpWhoseDeviceStepFailedRegistersOnly();
  TestAVerifyWhoseDeviceStepFailedRegistersOnly();
  TestADeviceStepInProgressWaits();
  TestTheInstantConfirmRegistersAndSaysWhenItFails();
  TestALostCreateResendsTheRequestAsSent();
  TestBusyHoldsContinueForTheServersWait();
  TestALostCreatePastTheWindowIsDiscovered();
  TestARefusalAfterALostAnswerIsDiscoveredFirst();
  TestTheInstantFormIsHeldWhileItsSignUpWaits();
  TestNotSentSaysSignInAgain();
  TestALateAnswerAfterResetIsDropped();
  TestTheLineKeys();
  std::cout << (gCases - gFailures) << "/" << gCases << " sign-up flow checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
