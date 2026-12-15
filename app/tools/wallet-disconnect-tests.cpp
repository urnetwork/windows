// Executable spec for Disconnect wallet (App/WalletDisconnectFlow.h): the code
// request, the code, a refusal, a wrong or expired code, no wallet to
// disconnect, and the disconnect, with a fake session and clock. Whether a
// wallet may be disconnected is the server's, and the calls the sdk's, tested
// there. Run on any host with a C++20 compiler:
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
  std::cout << (gCases - gFailures) << "/" << gCases << " wallet disconnect checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
