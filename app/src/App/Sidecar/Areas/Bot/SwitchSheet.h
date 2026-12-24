// T10: where a session last ran and where it will, the model it goes on with, and
// everything that comes over with it, before the person agrees to exactly that plan.
// The list of sessions asks it, and any screen that names a run, which opens the
// session of that run in T1.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/RunLink.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// Asks something of the sessions' controller, on its worker.
using AsksSessions = std::function<void(std::function<void(const urnet::SidecarSessionsViewController&)>)>;

// The sheet over a screen's page, while the sessions' controller has a switch.
class SwitchSlot {
 public:
  SwitchSlot(kit::FrameworkElement over, const ScreenContext& context, std::shared_ptr<ModelLink> models,
             AsksSessions ask);
  void Show(const std::optional<urnet::SidecarSessionSwitch>& switching);
  // The choice of a model took the sheet's place, and is closed: it shows again. False
  // where there was none.
  bool Return();

 private:
  void Draw();
  void PickModel();

  const kit::FrameworkElement over_;
  const ScreenContext context_;
  const std::shared_ptr<ModelLink> models_;
  const AsksSessions ask_;
  std::optional<urnet::SidecarSessionSwitch> switching_;
  bool picking_ = false;
  // a model that was asked for is this slot's only while it is there
  const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
  // last, so it closes while what it draws still stands
  OneSheet sheet_;
};

// Opens the session of a run that a screen names, in T1: where this device has it, at
// once; where another has it, after the person agreed to the switch.
class RunOpener {
 public:
  using Holder = ControllerHolder<urnet::SidecarSessionsViewController, urnet::SidecarSessionsSnapshot>;
  // Holds the sessions' controller for the screen, from the first run on.
  using Holds = std::function<Holder&(
      std::function<urnet::SidecarSessionsViewController(const urnet::Sidecar&, const urnet::Api&)> open,
      std::function<void(const urnet::SidecarSessionsSnapshot*)> draw)>;

  RunOpener(kit::FrameworkElement over, const ScreenContext& context, std::shared_ptr<RunLink> link, Holds holds);
  // `label` names it while its session is looked for.
  void Open(const std::string& runId, const std::string& label);
  bool Return() { return slot_.Return(); }

 private:
  void Draw(const urnet::SidecarSessionsSnapshot* snapshot);

  const ScreenContext context_;
  const std::shared_ptr<RunLink> link_;
  const Holds holds_;
  Holder* holder_ = nullptr;
  // the run whose page was opened for a session of another device, until the controller left it
  std::string joined_;
  SwitchSlot slot_;
};

// The run shows this session, whatever stood over it.
void GoToSession(const ScreenContext& context, RunLink& link, const std::string& agentId);

}  // namespace urnw::sidecar::bot
