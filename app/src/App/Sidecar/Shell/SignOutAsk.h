// The sign-out that the person chose on this computer, from its question to its end
// (decisions 1187, 1250 and 1276). The shell has it, over whatever page is open: once the
// person said yes, the app is signed out as soon as this computer is out of its network,
// also where that page is gone.
//
// What would be lost, what can't be found out and who may leave are the sdk's; the
// drawing is Areas/Account/SignOutQuestion.h. Where the services don't answer it says so,
// and signs nobody out by itself.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar {

// One sign-out, by the page that the person chose it on.
struct SignOutStart {
  // They said yes there already, as on Sessions or before a switch of networks: they are
  // asked only about what would be lost or left here.
  bool confirmed = false;
  // Signs the app itself out. Once, and last.
  std::function<void()> signedOut;
  // They kept everything as it is.
  std::function<void()> stayed;
};

class SignOutAsk {
 public:
  // `context` is the shell's own.
  SignOutAsk(kit::FrameworkElement over, ScreenContext context);
  SignOutAsk(const SignOutAsk&) = delete;
  SignOutAsk& operator=(const SignOutAsk&) = delete;

  // While one is asked already, that one goes on, and this person stayed.
  void Begin(SignOutStart start);

 private:
  using Controller = urnet::SidecarSignOutViewController;
  using Snapshot = urnet::SidecarSignOutSnapshot;

  // `shown`: the person sees meanwhile that it is found out.
  void Open(bool shown);
  void Opened(const std::shared_ptr<Controller>& controller);
  void Draw(const Snapshot& now);
  // There is no controller to ask.
  void DrawUnanswered();
  void Act(std::function<void(const Controller&)> act) { holder_.Act(std::move(act)); }
  // `then` runs once the sheet is gone.
  void Stay(std::function<void()> then = {});
  void SignedOut();
  // Closes what was opened for it, and gives back what began it.
  SignOutStart End();

  const kit::FrameworkElement over_;
  const ScreenContext context_;
  std::optional<SignOutStart> start_;
  // which opening it waits for, and that this is there, for an answer that outlives either
  const std::shared_ptr<int64_t> opening_ = std::make_shared<int64_t>(0);
  ControllerHolder<Controller, Snapshot> holder_;
  // last, so it closes while what it draws still stands
  SheetSlot sheet_;
};

}  // namespace urnw::sidecar
