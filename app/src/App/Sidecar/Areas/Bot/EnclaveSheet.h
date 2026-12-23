// T3: a remote harness the person creates, in one sheet: its name and machine, who
// runs it and for how much, and then the terms this device answered, which its button
// starts and nothing else.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

class EnclaveSheet {
 public:
  using Controller = urnet::SidecarComputePlansViewController;
  using Snapshot = urnet::SidecarComputePlansSnapshot;
  using Holder = ControllerHolder<Controller, Snapshot>;
  // Holds the controller for the screen, from the first time it is opened on.
  using Holds = std::function<Holder&(
      std::function<Controller(const urnet::Sidecar&, const urnet::Api&)> open,
      std::function<void(const Snapshot*)> draw)>;

  EnclaveSheet(kit::FrameworkElement over, const ScreenContext& context, Holds holds);
  void Open();
  // What the controller has, or a preview.
  void Draw(const Snapshot* snapshot);

 private:
  void Act(std::function<void(const Controller&)> act);
  SheetParts Parts();
  void AddChoice(std::vector<kit::Item>& items);
  void AddSellers(std::vector<kit::Item>& items);
  void AddOwnCloud(std::vector<kit::Item>& items);
  void AddTerms(std::vector<kit::Item>& items);
  void AddButton(SheetParts& sheet);
  void TellDisclosure();
  // It closes, and `route` opens in its place.
  void Leave(Route route);

  const kit::FrameworkElement over_;
  const ScreenContext context_;
  const Holds holds_;
  Holder* holder_ = nullptr;
  std::optional<Snapshot> shown_;
  // the disclosure that was told to be on the screen
  std::string told_;
  // last, so it closes while what it draws still stands
  OneSheet sheet_;
};

}  // namespace urnw::sidecar::bot
