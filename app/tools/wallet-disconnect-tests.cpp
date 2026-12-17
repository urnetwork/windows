// Executable spec for Disconnect wallet (App/WalletDisconnectFlow.h): the code
// request, the code, a refusal, a wrong or expired code, no wallet to
// disconnect, and the disconnect, with a fake session and clock; and what the
// flow does when an answer was lost (windows audit WIN-7, WIN-8): a disconnect
// the re-check found is done and never "code expired", one it can't confirm
// keeps the code, a code that may be on its way is waited for before another,
// a call that ran nothing says why, and a disconnect answered after the sheet
// closed still ends the flow. Whether a wallet may be disconnected is the
// server's, and the calls and the re-check the sdk's, tested there. Run on any host with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App wallet-disconnect-tests.cpp -o /tmp/wallet-disconnect-tests && /tmp/wallet-disconnect-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <chrono>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "WalletDisconnectFlow.h"

using namespace urnw;
using namespace urnw::walletdisconnect;
using std::chrono::milliseconds;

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

bool IsKey(Line const& line, const char* key) {
  return line.key != nullptr && !line.refusal && std::string(line.key) == key;
}

bool IsRefusal(Line const& line, const char* code) {
  return line.refusal && line.key == nullptr && line.refusalCode == code;
}

// Holds each call's answer until the spec gives it.
class FakeSession : public WalletDisconnectSession {
 public:
  void SendCode(std::function<void(CodeAnswer)> done) override {
    ++codeRequests;
    pendingCode = std::move(done);
  }
  void Disconnect(std::string const& code, std::function<void(DisconnectAnswer)> done) override {
    disconnects.push_back(code);
    pendingDisconnect = std::move(done);
  }
  void ReadDisconnectable(std::function<void(std::optional<bool>)> done) override {
    ++reads;
    pendingRead = std::move(done);
  }

  void AnswerCode(CodeAnswer answer) {
    auto done = std::move(pendingCode);
    pendingCode = nullptr;
    if (done) done(std::move(answer));
  }
  void AnswerDisconnect(DisconnectAnswer answer) {
    auto done = std::move(pendingDisconnect);
    pendingDisconnect = nullptr;
    if (done) done(std::move(answer));
  }
  void AnswerRead(std::optional<bool> disconnectable) {
    auto done = std::move(pendingRead);
    pendingRead = nullptr;
    if (done) done(disconnectable);
  }

  int codeRequests = 0;
  std::vector<std::string> disconnects;
  int reads = 0;
  std::function<void(CodeAnswer)> pendingCode;
  std::function<void(DisconnectAnswer)> pendingDisconnect;
  std::function<void(std::optional<bool>)> pendingRead;
};

struct Ended {
  Outcome outcome;
  bool afterClose;
};

struct Harness {
  std::shared_ptr<FakeSession> session = std::make_shared<FakeSession>();
  WalletDisconnectFlow::Clock::time_point now =
      WalletDisconnectFlow::Clock::time_point{} + std::chrono::hours(1);
  std::vector<Ended> ended;
  int updates = 0;
  std::shared_ptr<WalletDisconnectFlow> flow;

  Harness() {
    flow = WalletDisconnectFlow::Create(
        session, [this](Outcome outcome, bool afterClose) { ended.push_back(Ended{outcome, afterClose}); },
        [this] { ++updates; },
        WalletDisconnectSettings{
            .gate = apierror::RetryGateSettings{.inProgressWaitMillis = 5000, .retryShortlyFloorMillis = 1000},
            .codeResendAfterUnknownMillis = 60000},
        [this] { return now; });
  }

  void Advance(int64_t millis) { now += milliseconds(millis); }

  bool EndedOnce(Outcome outcome, bool afterClose) const {
    return ended.size() == 1 && ended[0].outcome == outcome && ended[0].afterClose == afterClose;
  }
};

CodeAnswer CodeSent() {
  CodeAnswer answer;
  answer.hasResult = true;
  answer.sentTo = "o***@mail.example, p***@mail.example";
  return answer;
}

// the flow at the code step
void ToCode(Harness& h) {
  h.flow->SendCode();
  h.session->AnswerCode(CodeSent());
}

DisconnectAnswer Disconnected() {
  DisconnectAnswer answer;
  answer.outcome = apierror::kRecheckDone;
  answer.hasResult = true;
  answer.disconnected = true;
  return answer;
}

DisconnectAnswer Refused(const char* code) {
  DisconnectAnswer answer;
  answer.outcome = apierror::kRecheckNotDone;
  answer.hasResult = true;
  answer.errorCode = code;
  return answer;
}

void TestASentCodeGoesToTheCode() {
  Harness h;
  Check(h.flow->step() == Step::SendCode && h.flow->CanSendCode() && !h.flow->CanDisconnect(),
        "the sheet opens on Email me a code");
  const int generation = h.flow->CodeGeneration();
  h.flow->SendCode();
  Check(h.flow->Busy() && !h.flow->CanSendCode(), "the button waits for the request");
  h.flow->SendCode();
  Check(h.session->codeRequests == 1, "one request");
  h.session->AnswerCode(CodeSent());
  Check(h.flow->step() == Step::Code && h.flow->SentTo() == "o***@mail.example, p***@mail.example" &&
            h.flow->line().Empty() && !h.flow->CodeUnconfirmed(),
        "the answer goes to the code, naming where it went");
  Check(h.flow->CodeGeneration() != generation, "the code field starts empty");
  Check(h.flow->CanDisconnect() && !h.flow->CanSendCode(), "the code may go; no second code is asked");
}

void TestNoWalletEndsTheFlow() {
  Harness h;
  h.flow->SendCode();
  CodeAnswer answer;
  answer.hasResult = true;
  answer.errorCode = "no_wallet";
  answer.noWallet = true;
  h.session->AnswerCode(answer);
  Check(h.EndedOnce(Outcome::NoWallet, false) && h.flow->Result() == Outcome::NoWallet,
        "no wallet to disconnect ends the flow: the card reads the wallet again");
  Harness late;
  ToCode(late);
  late.flow->Disconnect("123456");
  DisconnectAnswer none = Refused("no_wallet");
  none.noWallet = true;
  late.session->AnswerDisconnect(none);
  Check(late.EndedOnce(Outcome::NoWallet, false), "the same answer to the disconnect");
}

void TestARefusedCodeRequestShowsTheRefusal() {
  Harness h;
  h.flow->SendCode();
  CodeAnswer answer;
  answer.hasResult = true;
  answer.errorCode = "rate_limited";
  h.session->AnswerCode(answer);
  Check(h.flow->step() == Step::SendCode && IsRefusal(h.flow->line(), "rate_limited"),
        "a refused request stays, with the refusal for the sheet to word");
  Check(h.ended.empty(), "it does not end the flow");
}

void TestAFailedCallSaysSomethingWentWrong() {
  Harness h;
  h.flow->SendCode();
  CodeAnswer failed;
  failed.failure = apierror::ApiFailure{.kind = apierror::kFailed};
  h.session->AnswerCode(failed);
  Check(h.flow->step() == Step::SendCode && IsKey(h.flow->line(), "something_went_wrong"),
        "a code request that failed: the generic line");
  ToCode(h);
  h.flow->Disconnect("123456");
  DisconnectAnswer disconnectFailed;
  disconnectFailed.outcome = apierror::kRecheckNotDone;
  disconnectFailed.failure = apierror::ApiFailure{.kind = apierror::kFailed};
  h.session->AnswerDisconnect(disconnectFailed);
  Check(h.flow->step() == Step::Code && IsKey(h.flow->line(), "something_went_wrong"),
        "a disconnect that failed: the generic line, the code kept");
  h.flow->Disconnect("123456");
  DisconnectAnswer notDisconnected;
  notDisconnected.outcome = apierror::kRecheckNotDone;
  notDisconnected.hasResult = true;
  h.session->AnswerDisconnect(notDisconnected);
  Check(IsKey(h.flow->line(), "something_went_wrong") && h.ended.empty(),
        "an answer that is neither a refusal nor a disconnect: the generic line");
}

void TestADisconnectEndsTheFlow() {
  Harness h;
  ToCode(h);
  h.flow->Disconnect("");
  Check(h.session->disconnects.empty(), "no code, no disconnect");
  h.flow->Disconnect("123456");
  Check(h.session->disconnects.size() == 1 && h.session->disconnects[0] == "123456" &&
            !h.flow->CanDisconnect(),
        "the code goes once");
  h.session->AnswerDisconnect(Disconnected());
  Check(h.EndedOnce(Outcome::Disconnected, false) && h.flow->Result() == Outcome::Disconnected,
        "the wallet is disconnected");
}

void TestAWrongCodeKeepsTheField() {
  Harness h;
  ToCode(h);
  const int generation = h.flow->CodeGeneration();
  h.flow->Disconnect("999999");
  h.session->AnswerDisconnect(Refused("code_invalid"));
  Check(h.flow->step() == Step::Code && IsRefusal(h.flow->line(), "code_invalid") &&
            h.flow->CodeGeneration() == generation,
        "a wrong code keeps the step and the field");
}

void TestAnExpiredCodeGoesBackToEmailMeACode() {
  Harness h;
  ToCode(h);
  const int generation = h.flow->CodeGeneration();
  h.flow->Disconnect("123456");
  DisconnectAnswer expired = Refused("code_expired");
  expired.codeExpired = true;
  h.session->AnswerDisconnect(expired);
  Check(h.flow->step() == Step::SendCode && IsRefusal(h.flow->line(), "code_expired") &&
            h.flow->CodeGeneration() != generation,
        "an expired code goes back to Email me a code, the field emptied");
  Check(h.flow->CanSendCode(), "a new code may be asked for");
}

void TestASheetCheckShowsItsLine() {
  Harness h;
  h.flow->ShowLine(kSomethingWentWrongKey);
  Check(IsKey(h.flow->line(), "something_went_wrong"), "the sheet's own check, by its key");
  h.flow->SendCode();
  Check(h.flow->line().Empty(), "a request clears it");
}

// ---- an answer that was lost (WIN-7, WIN-8) ----------------------------------

DisconnectAnswer DisconnectUnknown(const char* kind) {
  DisconnectAnswer answer;
  answer.outcome = apierror::kRecheckUnknown;
  answer.failure = apierror::ApiFailure{.kind = kind};
  return answer;
}

CodeAnswer CodeFailed(const char* kind, int64_t retryAfterMillis = 0) {
  CodeAnswer answer;
  answer.failure = apierror::ApiFailure{.kind = kind, .retryAfterMillis = retryAfterMillis};
  return answer;
}

void TestADisconnectTheRecheckFoundIsDone() {
  Harness h;
  ToCode(h);
  h.flow->Disconnect("123456");
  DisconnectAnswer answer = Disconnected();
  answer.failure = apierror::ApiFailure{.kind = apierror::kOutcomeUnknown};
  h.session->AnswerDisconnect(answer);
  Check(h.EndedOnce(Outcome::Disconnected, false) && h.flow->Result() == Outcome::Disconnected,
        "a disconnect the re-check found is done, never code expired");
}

void TestADisconnectWhoseOutcomeIsUnknownKeepsTheCode() {
  Harness h;
  ToCode(h);
  const int generation = h.flow->CodeGeneration();
  h.flow->Disconnect("123456");
  h.session->AnswerDisconnect(DisconnectUnknown(apierror::kOutcomeUnknown));
  Check(h.flow->step() == Step::Code && h.flow->CodeGeneration() == generation &&
            IsKey(h.flow->line(), "wallet_disconnect_outcome_unknown"),
        "a disconnect the re-check couldn't confirm keeps the code step and its code, with its line");
  Check(h.ended.empty() && h.flow->CanDisconnect(), "nothing ended, and the code may go again");
}

void TestAnExpiredCodeAfterAnUnknownDisconnectReadsTheWallet() {
  Harness h;
  ToCode(h);
  h.flow->Disconnect("123456");
  h.session->AnswerDisconnect(DisconnectUnknown(apierror::kOutcomeUnknown));
  h.flow->Disconnect("123456");
  DisconnectAnswer expired = Refused("code_expired");
  expired.codeExpired = true;
  h.session->AnswerDisconnect(expired);
  Check(h.session->reads == 1 && h.ended.empty() && h.flow->Busy(),
        "code_expired after an unknown disconnect reads the wallet before saying so");
  h.session->AnswerRead(false);
  Check(h.EndedOnce(Outcome::Disconnected, false),
        "no wallet left to disconnect: the first copy disconnected it");

  Harness kept;
  ToCode(kept);
  kept.flow->Disconnect("123456");
  kept.session->AnswerDisconnect(DisconnectUnknown(apierror::kOutcomeUnknown));
  kept.flow->Disconnect("123456");
  kept.session->AnswerDisconnect(expired);
  kept.session->AnswerRead(true);
  Check(kept.flow->step() == Step::SendCode && IsRefusal(kept.flow->line(), "code_expired") &&
            kept.ended.empty(),
        "a wallet still there: the code expired, as the server said");

  Harness unread;
  ToCode(unread);
  unread.flow->Disconnect("123456");
  unread.session->AnswerDisconnect(DisconnectUnknown(apierror::kOutcomeUnknown));
  unread.flow->Disconnect("123456");
  unread.session->AnswerDisconnect(expired);
  unread.session->AnswerRead(std::nullopt);
  Check(unread.flow->step() == Step::SendCode &&
            IsKey(unread.flow->line(), "wallet_disconnect_outcome_unknown"),
        "a read that fails: couldn't confirm, and a new code is asked for");

  Harness plain;
  ToCode(plain);
  plain.flow->Disconnect("123456");
  plain.session->AnswerDisconnect(expired);
  Check(plain.session->reads == 0 && IsRefusal(plain.flow->line(), "code_expired"),
        "code_expired with no unknown disconnect before it reads nothing");
}

void TestACodeRequestWhoseOutcomeIsUnknownWaitsForTheCode() {
  Harness h;
  h.flow->SendCode();
  h.session->AnswerCode(CodeFailed(apierror::kOutcomeUnknown));
  Check(h.flow->step() == Step::Code && h.flow->SentTo().empty() && h.flow->CodeUnconfirmed() &&
            IsKey(h.flow->line(), "wallet_disconnect_code_outcome_unknown"),
        "a code request whose outcome is unknown opens the code step: a code may come");
  Check(h.flow->CanDisconnect(), "a code that comes may be entered");
  Check(!h.flow->CanSendCode() && h.flow->NextUnlockMillis() == 60000,
        "a new code waits for the resend wait");
  h.Advance(59999);
  h.flow->SendCode();
  Check(h.session->codeRequests == 1, "a new code waits for the cooldown");
  h.Advance(1);
  Check(h.flow->CanSendCode(), "the wait passed: a new code may be asked for");
  h.flow->SendCode();
  Check(h.session->codeRequests == 2, "and is sent");
  h.session->AnswerCode(CodeSent());
  Check(h.flow->step() == Step::Code && !h.flow->CodeUnconfirmed() && !h.flow->CanSendCode() &&
            h.flow->SentTo() == "o***@mail.example, p***@mail.example",
        "a code sent: its addresses, and no new code");
}

void TestAFirstCopyStillRunningHoldsTheNextCall() {
  Harness h;
  ToCode(h);
  h.flow->Disconnect("123456");
  h.session->AnswerDisconnect(DisconnectUnknown(apierror::kInProgress));
  Check(IsKey(h.flow->line(), "wallet_disconnect_outcome_unknown") && !h.flow->CanDisconnect(),
        "in_progress: couldn't confirm, and the next disconnect is held");
  h.Advance(4999);
  Check(!h.flow->CanDisconnect() && h.flow->NextUnlockMillis() == 1, "for the in-progress wait");
  h.Advance(1);
  Check(h.flow->CanDisconnect(), "open once it passes");
}

void TestACallThatRanNothingSaysWhy() {
  Harness h;
  h.flow->SendCode();
  h.session->AnswerCode(CodeFailed(apierror::kNotSent));
  Check(h.flow->step() == Step::SendCode && IsKey(h.flow->line(), "api_error_sign_in_again"),
        "not_sent: sign in again");
  h.flow->SendCode();
  h.session->AnswerCode(CodeFailed(apierror::kRetryShortly, 1500));
  Check(IsKey(h.flow->line(), "api_error_busy") && !h.flow->CanSendCode(),
        "retry_shortly: busy, and the next request is held");
  h.Advance(1500);
  Check(h.flow->CanSendCode(), "for the server's wait");
  ToCode(h);
  h.flow->Disconnect("123456");
  DisconnectAnswer notSent;
  notSent.outcome = apierror::kRecheckNotDone;
  notSent.failure = apierror::ApiFailure{.kind = apierror::kNotSent};
  h.session->AnswerDisconnect(notSent);
  Check(h.flow->step() == Step::Code && IsKey(h.flow->line(), "api_error_sign_in_again"),
        "a disconnect not sent: sign in again, the code kept");
}

void TestADisconnectAnsweredAfterTheSheetClosedStillEnds() {
  Harness h;
  ToCode(h);
  h.flow->Disconnect("123456");
  h.flow->Close();
  h.session->AnswerDisconnect(Disconnected());
  Check(h.EndedOnce(Outcome::Disconnected, true),
        "a disconnect answered after the sheet closed still ends the flow (owner decision 8)");
}

}  // namespace

int main() {
  TestASentCodeGoesToTheCode();
  TestNoWalletEndsTheFlow();
  TestARefusedCodeRequestShowsTheRefusal();
  TestAFailedCallSaysSomethingWentWrong();
  TestADisconnectEndsTheFlow();
  TestAWrongCodeKeepsTheField();
  TestAnExpiredCodeGoesBackToEmailMeACode();
  TestASheetCheckShowsItsLine();
  TestADisconnectTheRecheckFoundIsDone();
  TestADisconnectWhoseOutcomeIsUnknownKeepsTheCode();
  TestAnExpiredCodeAfterAnUnknownDisconnectReadsTheWallet();
  TestACodeRequestWhoseOutcomeIsUnknownWaitsForTheCode();
  TestAFirstCopyStillRunningHoldsTheNextCall();
  TestACallThatRanNothingSaysWhy();
  TestADisconnectAnsweredAfterTheSheetClosedStillEnds();
  std::cout << (gCases - gFailures) << "/" << gCases << " wallet disconnect checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
