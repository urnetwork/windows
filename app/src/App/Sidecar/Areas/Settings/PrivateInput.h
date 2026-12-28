// What an agent asks the person for and may not see (DESIGN-UI.md T42): ur's own dialog
// over whatever screen is open, with who asks, the exact call, where the value goes and a
// hidden field for each. The shell has one, as it has the plans' sheet. Which request is
// shown, what is flagged in it and whether it can be answered on this computer are the
// controller's; Submit is followed by the computer's own check that the person is there.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>

#include "Sidecar/Areas/Settings/PrivateInputRules.h"
#include "Sidecar/Areas/Settings/SecretField.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::settings {

// Why to read an address twice, by the sdk's SidecarHumanInputAddress*; "" for no reason.
kit::hstring AddressWords(std::string_view flag);

// The sdk's snapshot in the shape ControllerHolder reads.
struct PrivateInputSnapshot {
  int64_t version = 0;
  urnet::SidecarHumanInputSnapshot now;
};

class PrivateInputController {
 public:
  PrivateInputController() = default;
  explicit PrivateInputController(urnet::SidecarHumanInputViewController controller)
      : controller_(std::move(controller)) {}
  explicit operator bool() const { return static_cast<bool>(controller_); }
  auto addListener(std::function<void()> heard) const { return controller_.addListener(std::move(heard)); }
  std::optional<PrivateInputSnapshot> getSnapshotSince(int64_t version) const {
    std::optional<urnet::SidecarHumanInputSnapshot> now = controller_.getSnapshot();
    if (!now || now->version <= version) return std::nullopt;
    const int64_t read = now->version;
    return PrivateInputSnapshot{read, *std::move(now)};
  }
  void start() const { controller_.start(); }
  void stop() const { controller_.stop(); }
  void close() const { controller_.close(); }
  void submit(int64_t requestVersion, const urnet::SidecarPrivateInputs& inputs) const {
    controller_.submit(requestVersion, inputs);
  }
  void decline(int64_t requestVersion) const { controller_.decline(requestVersion); }
  void dismissEnded() const { controller_.dismissEnded(); }

 private:
  urnet::SidecarHumanInputViewController controller_;
};

class PrivateInput {
 public:
  // `context` is the shell's own. `secret` runs when the dialog comes up or goes: the
  // window is left out of captures while it is there.
  PrivateInput(kit::FrameworkElement over, ScreenContext context, std::function<void()> secret);
  ~PrivateInput();
  PrivateInput(const PrivateInput&) = delete;
  PrivateInput& operator=(const PrivateInput&) = delete;

  void OnHost();
  // Windows locked the session, or it was unlocked. The dialog goes with what is typed in
  // it; the request stays, and comes back with empty fields.
  void SetLocked(bool locked);
  bool isOpen() const { return open_; }
  // A preview's, with no controller behind it.
  void ShowSample(const urnet::SidecarHumanInputSnapshot& sample);

 private:
  using Asked = urnet::SidecarHumanInputSnapshot;
  // The two opt-ins exclude one another, and neither is on at first.
  enum class Use { Once, Run, Save };
  struct Answer {
    std::unique_ptr<SecretField> field;
    Use use = Use::Once;
  };

  void Take(const Asked* now);
  void Draw();
  // The person left the dialog, or it could not be shown.
  void Left();
  void SetOpen(bool open);
  void Forget() { answers_.clear(); }
  SheetParts Request();
  SheetParts Ended() const;
  void AddAnswer(std::vector<kit::Item>& items, size_t at);
  // Whether each value that is asked for was typed.
  bool IsFilled() const;
  void Submit();
  void Decline();
  // Runs `act` on the controller. Where it had no use for it the request is drawn again.
  void Give(std::function<void(const PrivateInputController&, int64_t requestVersion)> act);

  const kit::FrameworkElement over_;
  ScreenContext context_;
  const std::function<void()> secret_;
  const Post main_;
  Asked now_;
  PrivateInputRules rules_;
  std::vector<Answer> answers_;
  // the dialog that is up, by PrivateInputRules::dialog
  std::string dialog_;
  // the sidecar the controller was opened on
  std::optional<uint64_t> openedFor_;
  bool open_ = false;
  // another dialog stands in the way: that is not the person's no
  bool refused_ = false;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer retry_{nullptr};
  const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
  SheetSlot slot_;
  // last, so it closes before what its callbacks use
  ControllerHolder<PrivateInputController, PrivateInputSnapshot> holder_;
};

}  // namespace urnw::sidecar::settings
