// SPDX-License-Identifier: MPL-2.0
// the project compiles with /Yu"pch.h" (App.vcxproj), so every translation unit
// must include it first
#include "pch.h"

#include "Top200Claim.h"

#include <utility>

#include "BittensorKeyStore.h"
#include "Log.h"

namespace urnw {

Top200Claim& Top200Claim::Shared() {
  static Top200Claim* claim = new Top200Claim();
  return *claim;
}

template <class Call>
void Top200Claim::RunLocked(const char* what, Call&& call) {
  if (!controller_) return;
  try {
    call(*controller_);
  } catch (std::exception const& e) {
    LogWarn("top200 claim: {} failed: {}", what, e.what());
  }
}

bool Top200Claim::Open(urnet::NetworkSpace const& space) {
  std::lock_guard lock(mutex_);
  CloseLocked();
  try {
    urnet::SnFleetClaimViewController controller = NewTop200ClaimController(space);
    if (!controller) {
      LogError("top200 claim: the sdk opened no controller");
      return false;
    }
    controller_.emplace(std::move(controller));
    sub_.emplace(ListenToTop200Claim(*controller_));
    controller_->setScreenVisible(screenShowing_ || tileShowing_);
    if (device_) controller_->setDevice(*device_);
  } catch (std::exception const& e) {
    LogError("top200 claim: the controller could not be opened: {}", e.what());
    CloseLocked();
    return false;
  }
  return true;
}

void Top200Claim::CloseLocked() {
  sub_.reset();  // unsubscribes, before the controller closes
  if (!controller_) return;
  try {
    controller_->close();
  } catch (std::exception const& e) {
    LogWarn("top200 claim: closing the controller failed: {}", e.what());
  }
  controller_.reset();
}

void Top200Claim::Close() {
  std::lock_guard lock(mutex_);
  CloseLocked();
}

bool Top200Claim::IsOpen() {
  std::lock_guard lock(mutex_);
  return controller_.has_value();
}

void Top200Claim::SetDevice(urnet::Device const& device) {
  std::lock_guard lock(mutex_);
  device_ = &device;
  RunLocked("setDevice", [&device](auto& controller) { controller.setDevice(device); });
}

void Top200Claim::ClearDevice() {
  std::lock_guard lock(mutex_);
  if (!device_) return;
  RunLocked("clearDevice", [](auto& controller) { controller.clearDevice(); });
  device_ = nullptr;
}

void Top200Claim::SetListener(std::function<void()> listener) {
  SetTop200ClaimListener(std::move(listener));
}

std::optional<top200claim::Snapshot> Top200Claim::Snapshot() {
  std::optional<top200claim::Snapshot> out;
  std::lock_guard lock(mutex_);
  RunLocked("getSnapshot", [&out](auto& controller) {
    if (const auto snapshot = controller.getSnapshot()) out = top200claim::From(*snapshot);
  });
  return out;
}

void Top200Claim::SetShowing(Viewer viewer, bool showing) {
  std::lock_guard lock(mutex_);
  const bool before = screenShowing_ || tileShowing_;
  (viewer == Viewer::Screen ? screenShowing_ : tileShowing_) = showing;
  const bool any = screenShowing_ || tileShowing_;
  if (any == before) return;
  RunLocked("setScreenVisible", [any](auto& controller) { controller.setScreenVisible(any); });
}

void Top200Claim::CheckNow() {
  std::lock_guard lock(mutex_);
  RunLocked("checkNow", [](auto& controller) { controller.checkNow(); });
}

void Top200Claim::Tap() {
  std::lock_guard lock(mutex_);
  RunLocked("tap", [](auto& controller) { controller.tap(); });
}

void Top200Claim::SubmitWalletSignature(std::string const& signature) {
  std::lock_guard lock(mutex_);
  RunLocked("submitWalletSignature",
            [&signature](auto& controller) { controller.submitWalletSignature(signature); });
}

void Top200Claim::Leave() {
  std::lock_guard lock(mutex_);
  RunLocked("leave", [](auto& controller) { controller.leave(); });
}

void Top200Claim::Rejoin() {
  std::lock_guard lock(mutex_);
  RunLocked("rejoin", [](auto& controller) { controller.rejoin(); });
}

}  // namespace urnw
