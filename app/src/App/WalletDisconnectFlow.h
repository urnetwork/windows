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
  bool CodeUnconfirmed() const { return false; }
  // how long until a held call may go, in milliseconds; 0 for none
  int64_t NextUnlockMillis() const { return gate_.RemainingMillis(now_()); }

  bool CanSendCode() const { return step_ == Step::SendCode && !busy_ && gate_.IsOpen(now_()); }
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

  // The sheet is closing. An answer that arrives later is dropped with the
  // sheet.
  void Close() { closed_ = true; }

 private:
  WalletDisconnectFlow(std::shared_ptr<WalletDisconnectSession> session,
                       std::function<void(Outcome, bool)> onEnded, std::function<void()> onUpdate,
                       WalletDisconnectSettings settings, std::function<Clock::time_point()> now)
      : session_(std::move(session)),
        onEnded_(std::move(onEnded)),
        onUpdate_(std::move(onUpdate)),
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
    outcome_ = outcome;
    if (onEnded_) onEnded_(outcome, closed_);
  }

  void ApplyCode(CodeAnswer const& answer) {
    busy_ = false;
    if (closed_) return;
    if (answer.failure.Failed() || !answer.hasResult) {
      line_ = KeyLine(kSomethingWentWrongKey);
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
    line_ = Line{};
    ++codeGeneration_;
    Update();
  }

  void ApplyDisconnect(DisconnectAnswer const& answer) {
    busy_ = false;
    if (closed_) return;
    if (answer.failure.Failed() || !answer.hasResult) {
      line_ = KeyLine(kSomethingWentWrongKey);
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
        step_ = Step::SendCode;
        ++codeGeneration_;
      }
      line_ = RefusalLine(answer.errorCode, answer.errorMessage);
      Update();
      return;
    }
    if (!answer.disconnected) {
      line_ = KeyLine(kSomethingWentWrongKey);
      Update();
      return;
    }
    End(Outcome::Disconnected);
  }

  std::shared_ptr<WalletDisconnectSession> session_;
  std::function<void(Outcome, bool)> onEnded_;
  std::function<void()> onUpdate_;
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
};

}  // namespace urnw::walletdisconnect
