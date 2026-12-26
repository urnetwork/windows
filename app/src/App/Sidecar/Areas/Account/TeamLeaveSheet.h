// "Leave the Team": what ends and what stays, asked once, with what is in the way (owner
// decision 1431). Each opening has a controller of its own, which sends it once and looks
// itself whether the person is out where the answer was lost. What follows is the app's
// (AppController::LeavingTeam): this sheet may be gone by then.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>

#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::account {

class TeamLeaveSheet {
 public:
  using Controller = urnet::SidecarTeamLeaveViewController;
  using Snapshot = urnet::SidecarTeamLeaveSnapshot;

  TeamLeaveSheet(kit::FrameworkElement over, const ScreenContext& context);
  TeamLeaveSheet(const TeamLeaveSheet&) = delete;
  TeamLeaveSheet& operator=(const TeamLeaveSheet&) = delete;

  void Open();
  // Also for a preview, with no controller behind it.
  void Draw(const Snapshot& now);

 private:
  void Act(std::function<void(const Controller&)> act) { holder_.Act(std::move(act)); }
  void Close();

  const kit::FrameworkElement over_;
  const ScreenContext context_;
  // the Team that was looked at last, and whether its key is here alone
  std::string keyOf_;
  bool needsBackup_ = false;
  ControllerHolder<Controller, Snapshot> holder_;
  // last, so it closes while what it draws still stands
  SheetSlot sheet_;
};

}  // namespace urnw::sidecar::account
