// Executable spec for Change email (App/EmailChangeFlow.h): the request, the
// two codes, a refusal, a wrong code, a change that ended, and what closing
// the sheet does, with a fake session and clock. The rules for the address
// and the codes are the sdk's, tested there. Run on any host with a C++20
// compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App email-change-tests.cpp -o /tmp/email-change-tests && /tmp/email-change-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <chrono>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "EmailChangeFlow.h"

using namespace urnw;
using namespace urnw::emailchange;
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
class FakeSession : public EmailChangeSession {
 public:
  void Send(std::string const& newEmail, std::function<void(SendAnswer)> done) override {
    sends.push_back(newEmail);
    pendingSend = std::move(done);
  }
  void Confirm(std::string const& currentCode, std::string const& newCode,
               std::string const& newEmail, std::function<void(ConfirmAnswer)> done) override {
    confirms.push_back(currentCode + "|" + newCode + "|" + newEmail);
    pendingConfirm = std::move(done);
  }
  void Cancel() override { ++cancels; }

  void AnswerSend(SendAnswer answer) {
    auto done = std::move(pendingSend);
    pendingSend = nullptr;
    if (done) done(std::move(answer));
  }
  void AnswerConfirm(ConfirmAnswer answer) {
    auto done = std::move(pendingConfirm);
    pendingConfirm = nullptr;
    if (done) done(std::move(answer));
  }

  std::vector<std::string> sends;
  std::vector<std::string> confirms;
  int cancels = 0;
  std::function<void(SendAnswer)> pendingSend;
  std::function<void(ConfirmAnswer)> pendingConfirm;
};

struct Harness {
  std::shared_ptr<FakeSession> session = std::make_shared<FakeSession>();
  EmailChangeFlow::Clock::time_point now = EmailChangeFlow::Clock::time_point{} + std::chrono::hours(1);
  int changed = 0;
  int updates = 0;
  std::shared_ptr<EmailChangeFlow> flow;

  Harness() {
    flow = EmailChangeFlow::Create(
        session, [this] { ++changed; }, [this] { ++updates; },
        apierror::RetryGateSettings{.inProgressWaitMillis = 5000, .retryShortlyFloorMillis = 1000},
        [this] { return now; });
  }

  void Advance(int64_t millis) { now += milliseconds(millis); }
};

SendAnswer CodesSent() {
  SendAnswer answer;
  answer.outcome = apierror::kRecheckDone;
  answer.hasResult = true;
  answer.currentEmail = "o***@mail.example";
  answer.newEmail = "new@mail.example";
  return answer;
}

// the flow at the codes step for new@mail.example
void ToCodes(Harness& h) {
  h.flow->Send("New@Mail.example");
  h.session->AnswerSend(CodesSent());
}

ConfirmAnswer Completed() {
  ConfirmAnswer answer;
  answer.outcome = apierror::kRecheckDone;
  answer.hasResult = true;
  answer.complete = true;
  answer.email = "new@mail.example";
  answer.othersSignedOut = true;
  answer.currentConfirmed = true;
  answer.newConfirmed = true;
  return answer;
}

void TestASentChangeGoesToTheCodes() {
  Harness h;
  Check(h.flow->step() == Step::NewEmail && h.flow->CanSend() && !h.flow->CanConfirm(),
        "the sheet opens on the new address");
  const int generation = h.flow->CodesGeneration();
  h.flow->Send("New@Mail.example");
  Check(h.flow->Busy() && !h.flow->CanSend(), "the fields wait for the request");
  h.flow->Send("New@Mail.example");
  Check(h.session->sends.size() == 1 && h.session->sends[0] == "New@Mail.example",
        "one request, for the address as typed");
  h.session->AnswerSend(CodesSent());
  Check(h.flow->step() == Step::Codes && !h.flow->Busy() && h.flow->line().Empty(),
        "the answer goes to the codes");
  Check(h.flow->CurrentEmail() == "o***@mail.example" && h.flow->NewEmail() == "new@mail.example",
        "the codes step names where each code went");
  Check(h.flow->CodesGeneration() != generation, "the code fields start empty");
  Check(h.updates == 1, "the sheet draws the answer");
}

void TestTheNewAddressDefaultsToTheTypedOne() {
  Harness h;
  h.flow->Send("new@mail.example");
  SendAnswer answer = CodesSent();
  answer.newEmail.clear();
  h.session->AnswerSend(answer);
  Check(h.flow->NewEmail() == "new@mail.example", "an answer without the new address: the typed one");
}

void TestARefusedRequestShowsTheRefusal() {
  Harness h;
  h.flow->Send("taken@mail.example");
  SendAnswer answer;
  answer.outcome = apierror::kRecheckNotDone;
  answer.hasResult = true;
  answer.errorCode = "email_in_use";
  answer.errorMessage = "That email is used by another account.";
  h.session->AnswerSend(answer);
  Check(h.flow->step() == Step::NewEmail && IsRefusal(h.flow->line(), "email_in_use") &&
            h.flow->line().refusalMessage == "That email is used by another account.",
        "a refusal keeps the address, with the refusal for the sheet to word");
  Check(h.flow->CanSend(), "the address may go again");
}

void TestAFailedCallSaysSomethingWentWrong() {
  Harness h;
  h.flow->Send("new@mail.example");
  SendAnswer answer;
  answer.outcome = apierror::kRecheckNotDone;
  answer.failure = apierror::ApiFailure{.kind = apierror::kFailed};
  h.session->AnswerSend(answer);
  Check(h.flow->step() == Step::NewEmail && IsKey(h.flow->line(), "something_went_wrong"),
        "a request that failed: the generic line");
  ToCodes(h);
  h.flow->Confirm("111111", "222222");
  ConfirmAnswer confirm;
  confirm.outcome = apierror::kRecheckNotDone;
  confirm.failure = apierror::ApiFailure{.kind = apierror::kFailed};
  h.session->AnswerConfirm(confirm);
  Check(h.flow->step() == Step::Codes && IsKey(h.flow->line(), "something_went_wrong"),
        "a confirmation that failed: the generic line, the codes kept");
}

void TestACompletedChangeIsDone() {
  Harness h;
  ToCodes(h);
  Check(h.flow->CanConfirm(), "the codes may be confirmed");
  h.flow->Confirm("111111", "222222");
  Check(h.session->confirms.size() == 1 && h.session->confirms[0] == "111111|222222|new@mail.example",
        "both codes, for the new address");
  h.session->AnswerConfirm(Completed());
  Check(h.flow->step() == Step::Done && h.flow->Email() == "new@mail.example" &&
            h.flow->OthersSignedOut(),
        "a completed change is done, with its address");
  Check(h.changed == 1, "the methods and the profile read the new email, once");
}

void TestAWrongCodeKeepsTheCodes() {
  Harness h;
  ToCodes(h);
  h.flow->Confirm("111111", "999999");
  ConfirmAnswer answer;
  answer.outcome = apierror::kRecheckNotDone;
  answer.hasResult = true;
  answer.currentConfirmed = true;
  answer.errorCode = "code_invalid";
  h.session->AnswerConfirm(answer);
  Check(h.flow->step() == Step::Codes && h.flow->CurrentConfirmed() && !h.flow->NewConfirmed() &&
            IsRefusal(h.flow->line(), "code_invalid"),
        "a wrong code keeps the step, and a confirmed side stays done");
  h.flow->Confirm("111111", "222222");
  Check(h.session->confirms.size() == 2 && h.session->confirms[1] == "|222222|new@mail.example",
        "only the code still needed goes again");
  Check(h.changed == 0, "nothing changed yet");
}

void TestAChangeThatEndedGoesBackToTheAddress() {
  Harness h;
  ToCodes(h);
  const int generation = h.flow->CodesGeneration();
  h.flow->Confirm("111111", "222222");
  ConfirmAnswer answer;
  answer.outcome = apierror::kRecheckNotDone;
  answer.hasResult = true;
  answer.errorCode = "no_change";
  answer.endsRequest = true;
  h.session->AnswerConfirm(answer);
  Check(h.flow->step() == Step::NewEmail && IsRefusal(h.flow->line(), "no_change") &&
            h.flow->CurrentEmail().empty() && h.flow->NewEmail().empty(),
        "a refusal that ends the change goes back to the address, with the reason");
  Check(h.flow->CodesGeneration() != generation, "the code fields are emptied");
  Check(h.changed == 0, "an ended change changed nothing");
}

void TestClosingAtTheCodesCancels() {
  Harness h;
  h.flow->Close();
  Check(h.session->cancels == 0, "closing before any request cancels nothing");
  Harness codes;
  ToCodes(codes);
  codes.flow->Close();
  Check(codes.session->cancels == 1, "closing at the codes step cancels the waiting change");
  Harness done;
  ToCodes(done);
  done.flow->Confirm("111111", "222222");
  done.session->AnswerConfirm(Completed());
  done.flow->Close();
  Check(done.session->cancels == 0, "closing the done step cancels nothing");
}

void TestASheetCheckShowsItsLine() {
  Harness h;
  h.flow->ShowLine(kInvalidEmailKey);
  Check(IsKey(h.flow->line(), "email_change_invalid_email"), "the sheet's own check, by its key");
  h.flow->Send("new@mail.example");
  Check(h.flow->line().Empty(), "a request clears it");
}

}  // namespace

int main() {
  TestASentChangeGoesToTheCodes();
  TestTheNewAddressDefaultsToTheTypedOne();
  TestARefusedRequestShowsTheRefusal();
  TestAFailedCallSaysSomethingWentWrong();
  TestACompletedChangeIsDone();
  TestAWrongCodeKeepsTheCodes();
  TestAChangeThatEndedGoesBackToTheAddress();
  TestClosingAtTheCodesCancels();
  TestASheetCheckShowsItsLine();
  std::cout << (gCases - gFailures) << "/" << gCases << " email change checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
