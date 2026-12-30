// The email sign-in row's Change email (Settings' EmailChangeSheet), as a flow
// over a session, so its steps run in a spec without the sdk or WinRT:
// the new address (POST /auth/email-change mails a code to the current email
// and one to the new), then the two codes (POST /auth/email-change/confirm),
// then done.
//
// - A refusal comes back as a code, which the sheet words
//   (EmailChangeErrorText: each code its line, the server's message for a code
//   this build does not know); the flow keeps the code and the message.
// - A wrong code keeps the codes step, and a side whose code was confirmed
//   stays done.
// - A refusal that ends the waiting change (the sdk's
//   authEmailChangeErrorEndsRequest: nothing waits, too many wrong codes, the
//   address taken) goes back to the new address.
// - Closing the sheet at the codes step cancels the waiting change
//   (authEmailChangeCancel), so its codes stop working.
// - `onChanged` runs once the change completed: the methods and the profile
//   read the new email.
//
// Both calls are keyed, and their outcome may be unknown (windows audit WIN-5,
// WIN-6; owner 2026-12-14). The session makes them through the sdk's re-check
// helpers (authEmailChangeAndRecheck, authEmailChangeConfirmAndRecheck), which
// read the change's state when the answer was lost, so the flow reads the
// re-check's outcome, never the call's text:
// - A request the re-check found waiting goes to the codes, which it mailed;
//   asking again would void them. One it can't confirm says so and asks to
//   check the inbox and wait before asking again, and closing the sheet then
//   cancels whatever may wait.
// - A confirmation the re-check found complete is done, never "ended before
//   it was confirmed". One it can't confirm keeps the codes step and its
//   codes, which still work if they weren't used.
// - A call that ran nothing says why: sign in again (not_sent), or busy
//   (retry_shortly).
// - A first copy that may still run (in_progress) or a busy server holds the
//   next call (apierror::RetryGate).
// - Closing the sheet does not cancel a call in flight, and its late answer
//   still applies (owner decision 8): a change that completed runs
//   onChanged; codes still waiting for a closed sheet are cancelled then.
//
// The sheet's checks before anything is sent (the address, the network
// credential) stay the sheet's; it shows their line with ShowLine.
//
// Header-only and free of WinRT and the sdk: tools/email-change-tests.cpp runs
// it with a fake session and clock. Not thread safe: the session delivers
// every answer on the UI thread. Made shared: an answer in flight holds the
// flow.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "ApiErrorKind.h"

namespace urnw::emailchange {

enum class Step { NewEmail, Codes, Done };

// The line under the fields: a store key, or the server's refusal, which the
// sheet words by its code; neither for none.
struct Line {
  const char* key = nullptr;
  bool refusal = false;
  std::string refusalCode;
  std::string refusalMessage;

  bool Empty() const { return key == nullptr && !refusal; }
};

// The lines the flow and the sheet's checks show, by store key.
inline constexpr const char* kSomethingWentWrongKey = "something_went_wrong";
inline constexpr const char* kInvalidEmailKey = "email_change_invalid_email";
inline constexpr const char* kSignInRequiredKey = "email_change_sign_in_required";
// a request whose outcome the re-check couldn't confirm
inline constexpr const char* kSendOutcomeUnknownKey = "email_change_send_outcome_unknown";
// a confirmation whose outcome the re-check couldn't confirm
inline constexpr const char* kConfirmOutcomeUnknownKey = "email_change_confirm_outcome_unknown";
// a confirmation whose answer was lost, and the change still waits for codes
inline constexpr const char* kConfirmAgainKey = "email_change_confirm_again";

// The server's refusal of a confirmation where no change waits, pinned to the
// sdk's in SettingsSheets.cpp.
inline constexpr const char* kNoChangeCode = "no_change";

// The line for a call that failed and changed nothing: sign in again, busy, or
// the generic line.
constexpr const char* FailureKeyFor(std::string_view kind) {
  if (kind == apierror::kNotSent) return kSignInRequiredKey;
  if (kind == apierror::kRetryShortly) return apierror::kBusyKey;
  return kSomethingWentWrongKey;
}

// What a request for the change answered, without the sdk.
struct SendAnswer {
  // the sdk's re-check outcome (apierror::kRecheck*), "" for none
  std::string outcome;
  // the call's own failure; no kind when the server answered
  apierror::ApiFailure failure;
  // an answer to read: the server's, or the waiting change a re-check found
  bool hasResult = false;
  // the refusal's code and message, "" for none
  std::string errorCode;
  std::string errorMessage;
  // where the codes went: the current email as the server masked it, the new
  // one as it normalized it; "" when the answer did not say
  std::string currentEmail;
  std::string newEmail;
};

// What a confirmation answered, without the sdk.
struct ConfirmAnswer {
  // the sdk's re-check outcome (apierror::kRecheck*), "" for none
  std::string outcome;
  // the call's own failure; no kind when the server answered
  apierror::ApiFailure failure;
  // an answer to read: the server's, or what a re-check found
  bool hasResult = false;
  bool complete = false;
  // the address the change completed to, "" when the answer did not say
  std::string email;
  bool othersSignedOut = false;
  bool currentConfirmed = false;
  bool newConfirmed = false;
  // the refusal's code and message, "" for none
  std::string errorCode;
  std::string errorMessage;
  // the refusal ends the waiting change (the sdk's authEmailChangeErrorEndsRequest)
  bool endsRequest = false;
};

// The sheet's side: the calls. Each answers once, on the UI thread.
class EmailChangeSession {
 public:
  virtual ~EmailChangeSession() = default;
  // POST /auth/email-change to `newEmail`
  virtual void Send(std::string const& newEmail, std::function<void(SendAnswer)> done) = 0;
  // POST /auth/email-change/confirm with the codes still needed ("" for a side
  // already confirmed); `newEmail` is where the change goes
  virtual void Confirm(std::string const& currentCode, std::string const& newCode,
                       std::string const& newEmail, std::function<void(ConfirmAnswer)> done) = 0;
  // the account's email now, "" when it couldn't be read
  virtual void ReadEmail(std::function<void(std::string)> done) = 0;
  // POST /auth/email-change/cancel; nothing waits on its answer
  virtual void Cancel() = 0;
};

class EmailChangeFlow : public std::enable_shared_from_this<EmailChangeFlow> {
 public:
  using Clock = std::chrono::steady_clock;

  // `onUpdate` runs after an answer changed what the sheet shows.
  static std::shared_ptr<EmailChangeFlow> Create(
      std::shared_ptr<EmailChangeSession> session, std::function<void()> onChanged,
      std::function<void()> onUpdate,
      apierror::RetryGateSettings gateSettings = apierror::DefaultRetryGateSettings(),
      std::function<Clock::time_point()> now = [] { return Clock::now(); }) {
    return std::shared_ptr<EmailChangeFlow>(new EmailChangeFlow(
        std::move(session), std::move(onChanged), std::move(onUpdate), gateSettings,
        std::move(now)));
  }

  Step step() const { return step_; }
  // a call is in flight: the buttons and the fields wait for it
  bool Busy() const { return busy_; }
  std::string const& CurrentEmail() const { return currentEmail_; }
  std::string const& NewEmail() const { return newEmail_; }
  bool CurrentConfirmed() const { return currentConfirmed_; }
  bool NewConfirmed() const { return newConfirmed_; }
  // the done step's address, and whether the other sessions were signed out
  std::string const& Email() const { return email_; }
  bool OthersSignedOut() const { return othersSignedOut_; }
  Line const& line() const { return line_; }
  // moves each time the code fields start over (a new codes step, or back to
  // the address): the sheet empties them
  int CodesGeneration() const { return codesGeneration_; }
  // how long until a held call may go again, in milliseconds; 0 for now
  int64_t HoldMillis() const { return gate_.RemainingMillis(now_()); }

  bool CanSend() const { return step_ == Step::NewEmail && !busy_ && gate_.IsOpen(now_()); }
  bool CanConfirm() const { return step_ == Step::Codes && !busy_ && gate_.IsOpen(now_()); }

  // a check of the sheet's refused to send: its line
  void ShowLine(const char* key) {
    line_ = Line{};
    line_.key = key;
  }

  void Send(std::string const& typedEmail) {
    if (!CanSend()) return;
    busy_ = true;
    line_ = Line{};
    typedEmail_ = typedEmail;
    session_->Send(typedEmail, [self = shared_from_this()](SendAnswer answer) {
      self->ApplySend(answer);
    });
  }

  void Confirm(std::string const& currentCode, std::string const& newCode) {
    if (!CanConfirm()) return;
    busy_ = true;
    line_ = Line{};
    session_->Confirm(currentConfirmed_ ? std::string() : currentCode,
                      newConfirmed_ ? std::string() : newCode, newEmail_,
                      [self = shared_from_this()](ConfirmAnswer answer) {
                        self->ApplyConfirm(answer);
                      });
  }

  // The sheet is closing (Cancel, Esc, Done). At the codes step, or after a
  // request whose outcome is unknown, the waiting change is cancelled. A call
  // in flight is not: its answer decides (ApplySend, ApplyConfirm).
  void Close() {
    closed_ = true;
    if (busy_) return;
    if (step_ == Step::Codes || (step_ == Step::NewEmail && sendUnknown_)) session_->Cancel();
  }

 private:
  EmailChangeFlow(std::shared_ptr<EmailChangeSession> session, std::function<void()> onChanged,
                  std::function<void()> onUpdate, apierror::RetryGateSettings gateSettings,
                  std::function<Clock::time_point()> now)
      : session_(std::move(session)),
        onChanged_(std::move(onChanged)),
        onUpdate_(std::move(onUpdate)),
        gate_(gateSettings),
        now_(std::move(now)) {}

  static Line KeyLine(const char* key) {
    Line line;
    line.key = key;
    return line;
  }

  static Line RefusalLine(std::string const& code, std::string const& message) {
    Line line;
    line.refusal = true;
    line.refusalCode = code;
    line.refusalMessage = message;
    return line;
  }

  void Update() {
    if (onUpdate_) onUpdate_();
  }

  void ApplySend(SendAnswer const& answer) {
    busy_ = false;
    gate_.Note(answer.failure, now_());
    // done: the server answered the change, or the re-check found it waiting
    const bool done = answer.outcome == apierror::kRecheckDone && answer.hasResult &&
                      answer.errorCode.empty();
    const bool unknown = answer.outcome == apierror::kRecheckUnknown;
    if (unknown) sendUnknown_ = true;
    if (closed_) {
      // the sheet closed while the request ran: a change that waits, or may,
      // is cancelled, as closing at the codes step does
      if (done || sendUnknown_) session_->Cancel();
      return;
    }
    if (done) {
      sendUnknown_ = false;
      EnterCodes(answer);
      return;
    }
    if (unknown) {
      line_ = KeyLine(kSendOutcomeUnknownKey);
      Update();
      return;
    }
    if (answer.hasResult && !answer.errorCode.empty()) {
      line_ = RefusalLine(answer.errorCode, answer.errorMessage);
      Update();
      return;
    }
    line_ = KeyLine(FailureKeyFor(answer.failure.kind));
    Update();
  }

  void EnterCodes(SendAnswer const& answer) {
    step_ = Step::Codes;
    currentEmail_ = answer.currentEmail;
    newEmail_ = answer.newEmail.empty() ? typedEmail_ : answer.newEmail;
    currentConfirmed_ = false;
    newConfirmed_ = false;
    mayBeChanged_ = false;
    line_ = Line{};
    ++codesGeneration_;
    Update();
  }

  // The server says that no change waits, after a confirmation whose outcome
  // was unknown: `email`, the account's now, tells whether that one changed it.
  void ApplyEmail(ConfirmAnswer answer, std::string const& email) {
    mayBeChanged_ = email.empty();
    if (mayBeChanged_) {
      answer = ConfirmAnswer{};
      answer.outcome = apierror::kRecheckUnknown;
    } else if (Lower(email) == Lower(newEmail_)) {
      answer = ConfirmAnswer{};
      answer.outcome = apierror::kRecheckDone;
      answer.hasResult = true;
      answer.complete = true;
      answer.email = email;
    }
    ApplyConfirm(answer);
  }

  // As the server normalizes an address.
  static std::string Lower(std::string text) {
    for (char& c : text) {
      if ('A' <= c && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
  }

  void ApplyConfirm(ConfirmAnswer const& answer) {
    if (mayBeChanged_ && answer.errorCode == kNoChangeCode && !answer.failure.Failed()) {
      // the sheet stays busy until the email is read
      session_->ReadEmail([self = shared_from_this(), answer](std::string email) {
        self->ApplyEmail(answer, email);
      });
      return;
    }
    busy_ = false;
    gate_.Note(answer.failure, now_());
    if (answer.outcome == apierror::kRecheckUnknown) mayBeChanged_ = true;
    // done: the server answered the change complete, or the re-check found it
    const bool done =
        answer.outcome == apierror::kRecheckDone && answer.hasResult && answer.complete;
    if (closed_) {
      if (done) {
        // the sheet is gone, but the methods and the profile read the new email
        if (onChanged_) onChanged_();
        return;
      }
      // codes still waiting for a sheet that closed: end the change, as
      // closing did; an unknown outcome is left to expire, since a copy may
      // still complete it
      if (answer.outcome == apierror::kRecheckNotDone && !(answer.hasResult && answer.endsRequest)) {
        session_->Cancel();
      }
      return;
    }
    if (done) {
      Finish(answer);
      return;
    }
    if (answer.outcome == apierror::kRecheckUnknown) {
      // the codes stay, and still work if they weren't used
      line_ = KeyLine(kConfirmOutcomeUnknownKey);
      Update();
      return;
    }
    if (!answer.hasResult) {
      line_ = KeyLine(FailureKeyFor(answer.failure.kind));
      Update();
      return;
    }
    if (answer.endsRequest) {
      EndRequest(answer);
      return;
    }
    // a side whose code was confirmed stays done; a wrong code keeps the
    // fields as they are
    currentConfirmed_ = currentConfirmed_ || answer.currentConfirmed;
    newConfirmed_ = newConfirmed_ || answer.newConfirmed;
    if (!answer.errorCode.empty()) {
      line_ = RefusalLine(answer.errorCode, answer.errorMessage);
    } else if (apierror::MayHaveTakenEffect(answer.failure.kind)) {
      // the answer was lost, and the re-check found the change still waiting
      line_ = KeyLine(kConfirmAgainKey);
    } else {
      line_ = Line{};
    }
    Update();
  }

  // the change completed
  void Finish(ConfirmAnswer const& answer) {
    step_ = Step::Done;
    email_ = answer.email.empty() ? newEmail_ : answer.email;
    othersSignedOut_ = answer.othersSignedOut;
    line_ = Line{};
    Update();
    if (onChanged_) onChanged_();
  }

  // nothing waits any more: the new address again, with the reason
  void EndRequest(ConfirmAnswer const& answer) {
    step_ = Step::NewEmail;
    currentEmail_.clear();
    newEmail_.clear();
    currentConfirmed_ = false;
    newConfirmed_ = false;
    line_ = RefusalLine(answer.errorCode, answer.errorMessage);
    ++codesGeneration_;
    Update();
  }

  std::shared_ptr<EmailChangeSession> session_;
  std::function<void()> onChanged_;
  std::function<void()> onUpdate_;
  apierror::RetryGate gate_;
  std::function<Clock::time_point()> now_;

  Step step_ = Step::NewEmail;
  bool busy_ = false;
  // the sheet closed
  bool closed_ = false;
  // a request's outcome was unknown: a change may wait for codes that were
  // mailed
  bool sendUnknown_ = false;
  // a confirmation's outcome was unknown: the email may be changed
  bool mayBeChanged_ = false;
  // the address the last request was for, as typed
  std::string typedEmail_;
  std::string currentEmail_;
  std::string newEmail_;
  bool currentConfirmed_ = false;
  bool newConfirmed_ = false;
  std::string email_;
  bool othersSignedOut_ = false;
  Line line_;
  int codesGeneration_ = 0;
};

}  // namespace urnw::emailchange
