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
  Check(std::string(LineKey(Step::Create, Line::Waiting)) == "create_network_waiting" &&
            std::string(LineKey(Step::Instant, Line::Waiting)) == "create_instant_waiting",
        "a sign-up waits, per step");
  Check(LineKey(Step::Create, Line::Busy) == std::string(apierror::kBusyKey) &&
            LineKey(Step::Verify, Line::SignInAgain) == std::string(apierror::kSignInAgainKey),
        "busy and sign in again are the shared lines");
  Check(std::string(LineKey(Step::Verify, Line::DeviceUnconfirmed)) == "login_client_outcome_unknown" &&
            std::string(LineKey(Step::Instant, Line::DeviceFailed)) == "login_client_failed",
        "the device step's lines");
  Check(std::string(LineKey(Step::Create, Line::None)).empty() &&
            std::string(LineKey(Step::Create, Line::AnswerWords)).empty(),
        "the page's own words have no key here");
}

}  // namespace

int main() {
  TestTheAnswersThatEndAStep();
  TestAPlainRefusalShowsItsWords();
  TestALateAnswerAfterResetIsDropped();
  TestTheLineKeys();
  std::cout << (gCases - gFailures) << "/" << gCases << " sign-up flow checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
