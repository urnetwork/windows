// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/SignOutAsk.h"

#include <utility>

#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/SignOutQuestion.h"
#include "Sidecar/Host/SidecarHost.h"

namespace urnw::sidecar {

SignOutAsk::SignOutAsk(kit::FrameworkElement over, ScreenContext context)
    : over_(std::move(over)), context_(std::move(context)), holder_(context_.host.MakeLoops(), [this](const auto& now) {
        if (now) {
          Draw(*now);
        } else {
          DrawUnanswered();
        }
      }) {}

void SignOutAsk::Begin(SignOutStart start) {
  if (start_) {
    if (start.stayed) start.stayed();
    return;
  }
  start_ = std::move(start);
  // a press has an answer at once, however long the services take
  Open(/*shown=*/!start_->confirmed);
}

void SignOutAsk::Open(bool shown) {
  if (shown) {
    Snapshot reading;
    reading.step_id = urnet::SidecarSignOutStepReading;
    Draw(reading);
    // the sheet couldn't be shown, and that ended it
    if (!start_) return;
  }
  context_.host.OpenSignOut([this, alive = std::weak_ptr<int64_t>(opening_), number = ++*opening_,
                             close = context_.host.MakeLoops().worker](const std::shared_ptr<Controller>& controller) {
    const auto now = alive.lock();
    if (now && *now == number) {
      Opened(controller);
    } else if (controller) {
      // nobody waits for it any more
      close([controller] { controller->close(); });
    }
  });
}

void SignOutAsk::Opened(const std::shared_ptr<Controller>& controller) {
  if (!controller) {
    DrawUnanswered();
    return;
  }
  holder_.Open([controller] { return std::move(*controller); });
  // before it asks: the question has the sentences for a removed computer, and Export
  Act([](const Controller& c) { c.setShowsRemoved(true); });
  if (start_->confirmed) {
    Act([](const Controller& c) { c.askIfAnythingIsLost(); });
  } else {
    Act([](const Controller& c) { c.ask(); });
  }
}

void SignOutAsk::Draw(const Snapshot& now) {
  // nothing asked yet, or it is found out without a word
  if (!start_ || now.step_id == urnet::SidecarSignOutStepNone) return;
  if (now.step_id == urnet::SidecarSignOutStepDone) {
    SignedOut();
    return;
  }
  const auto act = [this, version = now.version](void (Controller::*yes)(int64_t) const) {
    return [this, version, yes] { Act([version, yes](const Controller& c) { (c.*yes)(version); }); };
  };
  sheet_.Show(over_, context_,
              account::SignOutSheet(now, {.signOut = act(&Controller::signOut),
                                          .deleteStorage = act(&Controller::deleteStorageAndSignOut),
                                          .leaveStorage = act(&Controller::leaveStorageAndSignOut),
                                          .leave = act(&Controller::signOutAndLeave),
                                          .tryAgain = [this] { Act([](const Controller& c) { c.tryAgain(); }); },
                                          .recoveryCode =
                                              [this] {
                                                Stay([follow = context_.follow] {
                                                  follow(Section::Account, {{"settings"}, {account::kRecoveryCode}});
                                                });
                                              },
                                          .devices = [this] { Stay([&host = context_.host] { host.ShowDevices(); }); },
                                          .unsavedWork =
                                              [this] {
                                                Stay([follow = context_.follow] { follow(Section::Bot, {{"T85", ""}}); });
                                              },
                                          .storage =
                                              [this] {
                                                Stay([follow = context_.follow] { follow(Section::Account, {{"ST3", ""}}); });
                                              }}),
              [this] { Stay(); });
}

void SignOutAsk::DrawUnanswered() {
  if (!start_) return;
  Snapshot unanswered;
  unanswered.step_id = urnet::SidecarSignOutStepFailed;
  unanswered.error_id = urnet::SidecarSignOutNoAnswer;
  sheet_.Show(over_, context_,
              account::SignOutSheet(unanswered, {.leave = [this] { SignedOut(); }, .tryAgain = [this] { Open(/*shown=*/true); }}),
              [this] { Stay(); });
}

void SignOutAsk::Stay(std::function<void()> then) {
  if (!start_) return;
  Act([](const Controller& c) { c.cancel(); });
  const SignOutStart start = End();
  sheet_.Close(std::move(then));
  if (start.stayed) start.stayed();
}

void SignOutAsk::SignedOut() {
  if (!start_) return;
  const SignOutStart start = End();
  sheet_.Close();
  // it takes the shell with it, and this
  if (start.signedOut) start.signedOut();
}

SignOutStart SignOutAsk::End() {
  ++*opening_;
  holder_.Close();
  SignOutStart start = *std::move(start_);
  start_.reset();
  return start;
}

}  // namespace urnw::sidecar
