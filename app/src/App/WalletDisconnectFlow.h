// The Earnings Bittensor wallet card's Disconnect wallet (WalletDisconnectSheet),
// as a flow over a session, so its steps run in a spec without the sdk or
// WinRT: Email me a code (POST /sn/wallet/disconnect-code, which mails a code
// to the account's sign-in addresses), then the code and Disconnect wallet
// (POST /sn/wallet/disconnect).
//
// - A refusal comes back as a code, which the sheet words
//   (WalletDisconnectErrorText: each code its line, the server's message for
//   owner_only and a code this build does not know); the flow keeps the code
//   and the message.
// - no_wallet ends the flow: there is nothing to disconnect, and the card
//   reads the wallet again.
// - A wrong code keeps the field; an expired one goes back to Email me a
//   code.
// - `onEnded` runs once the flow ends, with how (Outcome) and whether the
//   sheet had closed by then.
//
// Both calls are keyed, and their outcome may be unknown (windows audit WIN-7,
// WIN-8; owner 2026-12-14). The flow reads the sdk's kind of a call's failure
// and the re-check's outcome, never the call's text:
// - The disconnect goes through the sdk's re-check
//   (snWalletDisconnectAndRecheck), which reads the wallet when the answer
//   was lost: a wallet gone is a disconnect, never "code expired". When the
//   read can't tell, the code step stays with its code, which still works if
//   it wasn't used, and says it couldn't confirm. A code_expired answer after
//   such a disconnect reads the wallet first: the first copy used the code up
//   in the disconnect it made.
// - A code request whose outcome is unknown may still be mailing (the server
//   holds it up to three minutes), and a new code voids the first. So the
//   code step opens without addresses and says a code may come, and a new
//   code waits for the settings' resend wait.
// - A call that ran nothing says why: sign in again (not_sent), or busy
//   (retry_shortly). A first copy that may still run (in_progress) or a busy
//   server holds the next call (apierror::RetryGate).
// - Closing the sheet does not stop a disconnect in flight, and its late
//   answer still applies (owner decision 8): `onEnded` runs with afterClose,
//   so the card reads the wallet again.
//
// The sheet's checks before anything is sent (a session, the api) stay the
// sheet's; it shows their line with ShowLine.
//
// Header-only and free of WinRT and the sdk: tools/wallet-disconnect-tests.cpp
// runs it with a fake session and clock. Not thread safe: the session delivers
// every answer on the UI thread. Made shared: an answer in flight holds the
// flow.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "ApiErrorKind.h"

namespace urnw::walletdisconnect {

enum class Step { SendCode, Code };

// How the flow ended: the wallet was disconnected; the server had no wallet to
// disconnect (the card reads the wallet again either way); or neither.
enum class Outcome { None, Disconnected, NoWallet };

// The line under the field: a store key, or the server's refusal, which the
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
// a disconnect whose outcome the re-check couldn't confirm
inline constexpr const char* kOutcomeUnknownKey = "wallet_disconnect_outcome_unknown";
// a code request whose outcome is unknown: a code may still come
inline constexpr const char* kCodeOutcomeUnknownKey = "wallet_disconnect_code_outcome_unknown";
// the code step's button for a new code, once a code that may come had its wait
inline constexpr const char* kSendAgainKey = "wallet_disconnect_send_again";

// The line for a call that failed and changed nothing: sign in again, busy, or
// the generic line.
constexpr const char* FailureKeyFor(std::string_view kind) {
  if (kind == apierror::kNotSent) return apierror::kSignInAgainKey;
  if (kind == apierror::kRetryShortly) return apierror::kBusyKey;
  return kSomethingWentWrongKey;
}

// What a request for a code answered, without the sdk.
struct CodeAnswer {
  // the call's own failure; no kind when the server answered
  apierror::ApiFailure failure;
  // the server answered
  bool hasResult = false;
  // the refusal's code and message, "" for none
  std::string errorCode;
  std::string errorMessage;
  // the refusal says the network has no wallet to disconnect
  bool noWallet = false;
  // the masked sign-in addresses the code went to, joined with ", "
  std::string sentTo;
};

// What a disconnect answered, without the sdk.
struct DisconnectAnswer {
  // the sdk's re-check outcome (apierror::kRecheck*), "" for none
  std::string outcome;
  // the call's own failure; no kind when the server answered
  apierror::ApiFailure failure;
  // an answer to read: the server's, or what a re-check found
  bool hasResult = false;
  bool disconnected = false;
  // the refusal's code and message, "" for none
  std::string errorCode;
  std::string errorMessage;
  // the refusal says the network has no wallet to disconnect
  bool noWallet = false;
  // the refusal says no code waits: expired, or used up
  bool codeExpired = false;
};

// The sheet's side: the calls. Each answers once, on the UI thread.
class WalletDisconnectSession {
 public:
  virtual ~WalletDisconnectSession() = default;
  // POST /sn/wallet/disconnect-code
  virtual void SendCode(std::function<void(CodeAnswer)> done) = 0;
  // POST /sn/wallet/disconnect with the emailed code
  virtual void Disconnect(std::string const& code, std::function<void(DisconnectAnswer)> done) = 0;
  // GET /sn/wallet: whether the network still has a wallet to disconnect,
  // nullopt when the read failed
  virtual void ReadDisconnectable(std::function<void(std::optional<bool>)> done) = 0;
};

struct WalletDisconnectSettings {
  // the holds after a call whose first copy may still run, or a busy server
  apierror::RetryGateSettings gate;
  // How long after a code request whose outcome is unknown a new code may be
  // asked for, in milliseconds. The server holds that request up to three
  // minutes (it mails every sign-in address), and a new code voids the
  // first; a minute lets a code on its way arrive (android's
  // CODE_RESEND_AFTER_UNKNOWN_MILLIS). Non-positive: at once.
  int64_t codeResendAfterUnknownMillis = 0;
};

inline WalletDisconnectSettings DefaultWalletDisconnectSettings() {
  return WalletDisconnectSettings{.gate = apierror::DefaultRetryGateSettings(),
                                  .codeResendAfterUnknownMillis = 60000};
}

class WalletDisconnectFlow : public std::enable_shared_from_this<WalletDisconnectFlow> {
 public:
  using Clock = std::chrono::steady_clock;

  // `onEnded` runs once the flow ends, with whether the sheet had closed;
  // `onUpdate` after an answer changed what the sheet shows.
  static std::shared_ptr<WalletDisconnectFlow> Create(
      std::shared_ptr<WalletDisconnectSession> session,
      std::function<void(Outcome outcome, bool afterClose)> onEnded,
      std::function<void()> onUpdate,
      WalletDisconnectSettings settings = DefaultWalletDisconnectSettings(),
      std::function<Clock::time_point()> now = [] { return Clock::now(); }) {
    return std::shared_ptr<WalletDisconnectFlow>(new WalletDisconnectFlow(
        std::move(session), std::move(onEnded), std::move(onUpdate), settings, std::move(now)));
  }

  Step step() const { return step_; }
  // a call is in flight: the buttons and the field wait for it
  bool Busy() const { return busy_; }
  Outcome Result() const { return outcome_; }
  // the masked addresses the code went to, joined with ", "
  std::string const& SentTo() const { return sentTo_; }
  Line const& line() const { return line_; }
  // moves each time the code field starts over: the sheet empties it
  int CodeGeneration() const { return codeGeneration_; }
  // the code step opened without knowing a code was sent
  bool CodeUnconfirmed() const { return codeUnconfirmed_; }
  // how long until a held call, or a new code, may go, in milliseconds; 0 for
  // none
  int64_t NextUnlockMillis() const {
    const Clock::time_point now = now_();
    int64_t next = gate_.RemainingMillis(now);
    if (codeUnconfirmed_ && resendAt_ && *resendAt_ > now) {
      const int64_t resend =
          std::chrono::duration_cast<std::chrono::milliseconds>(*resendAt_ - now).count();
      if (next == 0 || resend < next) next = resend;
    }
    return next;
  }

  // Email me a code; on a code step whose code may not come, a new code once
  // the resend wait passed
  bool CanSendCode() const {
    if (busy_ || !gate_.IsOpen(now_())) return false;
    if (step_ == Step::SendCode) return true;
    return codeUnconfirmed_ && (!resendAt_ || now_() >= *resendAt_);
  }
  bool CanDisconnect() const { return step_ == Step::Code && !busy_ && gate_.IsOpen(now_()); }

  // a check of the sheet's refused to send: its line
  void ShowLine(const char* key) {
    line_ = Line{};
    line_.key = key;
  }

  void SendCode() {
    if (!CanSendCode()) return;
    busy_ = true;
    line_ = Line{};
    session_->SendCode([self = shared_from_this()](CodeAnswer answer) { self->ApplyCode(answer); });
  }

  void Disconnect(std::string const& code) {
    if (!CanDisconnect() || code.empty()) return;
    busy_ = true;
    line_ = Line{};
    session_->Disconnect(code, [self = shared_from_this()](DisconnectAnswer answer) {
      self->ApplyDisconnect(answer);
    });
  }

  // The sheet is closing. A disconnect in flight keeps going, and its answer
  // still ends the flow (ApplyDisconnect); a code that comes later is simply
  // not entered.
  void Close() { closed_ = true; }

 private:
  WalletDisconnectFlow(std::shared_ptr<WalletDisconnectSession> session,
                       std::function<void(Outcome, bool)> onEnded, std::function<void()> onUpdate,
                       WalletDisconnectSettings settings, std::function<Clock::time_point()> now)
      : session_(std::move(session)),
        onEnded_(std::move(onEnded)),
        onUpdate_(std::move(onUpdate)),
        settings_(settings),
        gate_(settings.gate),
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

  void End(Outcome outcome) {
    disconnectWasUnknown_ = false;
    outcome_ = outcome;
    if (onEnded_) onEnded_(outcome, closed_);
  }

  void ApplyCode(CodeAnswer const& answer) {
    busy_ = false;
    gate_.Note(answer.failure, now_());
    if (closed_) return;
    if (apierror::MayHaveTakenEffect(answer.failure.kind)) {
      // a code may be on its way: enter it if it comes, or ask for a new one
      // once the resend wait passed
      step_ = Step::Code;
      sentTo_.clear();
      codeUnconfirmed_ = true;
      resendAt_ = now_() + std::chrono::milliseconds(settings_.codeResendAfterUnknownMillis);
      line_ = KeyLine(kCodeOutcomeUnknownKey);
      ++codeGeneration_;
      Update();
      return;
    }
    if (answer.failure.Failed() || !answer.hasResult) {
      line_ = KeyLine(FailureKeyFor(answer.failure.kind));
      Update();
      return;
    }
    if (!answer.errorCode.empty()) {
      // nothing to disconnect any more: the card reads the wallet again
      if (answer.noWallet) {
        End(Outcome::NoWallet);
        return;
      }
      line_ = RefusalLine(answer.errorCode, answer.errorMessage);
      Update();
      return;
    }
    step_ = Step::Code;
    sentTo_ = answer.sentTo;
    codeUnconfirmed_ = false;
    resendAt_.reset();
    line_ = Line{};
    ++codeGeneration_;
    Update();
  }

  void ApplyDisconnect(DisconnectAnswer const& answer) {
    busy_ = false;
    gate_.Note(answer.failure, now_());
    // done: the server answered the disconnect, or the re-check found no
    // wallet left to disconnect
    const bool done = answer.outcome == apierror::kRecheckDone;
    if (closed_) {
      // the dialog closed while the disconnect ran: its answer still ends the
      // flow, and the card reads the wallet again
      if (done) {
        End(Outcome::Disconnected);
      } else if (answer.hasResult && answer.noWallet) {
        End(Outcome::NoWallet);
      }
      return;
    }
    if (done) {
      End(Outcome::Disconnected);
      return;
    }
    if (answer.outcome == apierror::kRecheckUnknown) {
      // the code stays, and still works if it wasn't used
      disconnectWasUnknown_ = true;
      line_ = KeyLine(kOutcomeUnknownKey);
      Update();
      return;
    }
    if (!answer.hasResult) {
      line_ = KeyLine(FailureKeyFor(answer.failure.kind));
      Update();
      return;
    }
    if (!answer.errorCode.empty()) {
      if (answer.noWallet) {
        End(Outcome::NoWallet);
        return;
      }
      // no code waits any more: ask for a new one; a wrong code keeps the field
      if (answer.codeExpired) {
        const Line expired = RefusalLine(answer.errorCode, answer.errorMessage);
        if (disconnectWasUnknown_) {
          // an earlier disconnect's first copy may have used the code up in
          // the disconnect it made: read the wallet before saying it expired
          busy_ = true;
          session_->ReadDisconnectable(
              [self = shared_from_this(), expired](std::optional<bool> disconnectable) {
                self->ApplyRead(disconnectable, expired);
              });
          return;
        }
        ExpireCode(expired);
        return;
      }
      line_ = RefusalLine(answer.errorCode, answer.errorMessage);
      Update();
      return;
    }
    // neither a refusal nor a disconnect
    line_ = KeyLine(kSomethingWentWrongKey);
    Update();
  }

  // the wallet read after a code_expired that followed an unknown disconnect
  void ApplyRead(std::optional<bool> disconnectable, Line const& expired) {
    busy_ = false;
    // no wallet left to disconnect: the earlier disconnect made it
    if (disconnectable && !*disconnectable) {
      End(Outcome::Disconnected);
      return;
    }
    if (closed_) return;
    // the read can't tell: the code is spent either way, so a new one is
    // asked for, with couldn't confirm
    ExpireCode(disconnectable ? expired : KeyLine(kOutcomeUnknownKey));
  }

  // no code waits any more: back to Email me a code, the field emptied
  void ExpireCode(Line const& line) {
    step_ = Step::SendCode;
    codeUnconfirmed_ = false;
    resendAt_.reset();
    disconnectWasUnknown_ = false;
    line_ = line;
    ++codeGeneration_;
    Update();
  }

  std::shared_ptr<WalletDisconnectSession> session_;
  std::function<void(Outcome, bool)> onEnded_;
  std::function<void()> onUpdate_;
  WalletDisconnectSettings settings_;
  apierror::RetryGate gate_;
  std::function<Clock::time_point()> now_;

  Step step_ = Step::SendCode;
  bool busy_ = false;
  // the sheet closed
  bool closed_ = false;
  Outcome outcome_ = Outcome::None;
  std::string sentTo_;
  Line line_;
  int codeGeneration_ = 0;
  // the code step opened after a code request whose outcome is unknown, and a
  // new code may be asked for from resendAt_
  bool codeUnconfirmed_ = false;
  std::optional<Clock::time_point> resendAt_;
  // a disconnect's outcome was unknown: its first copy may have used the code
  bool disconnectWasUnknown_ = false;
};

}  // namespace urnw::walletdisconnect
