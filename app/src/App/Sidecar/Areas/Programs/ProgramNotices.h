// Windows' notification of each program that ended, for a member who asked to be told
// (DESIGN-UI.md T14, "Tell me when it finishes"), and of a schedule on this computer whose
// run failed or that is paused. It follows them for as long as the app lives, window or
// not. The sdk says of whom, and gives each until it was told.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <winrt/Microsoft.UI.Dispatching.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "Sidecar/Areas/Programs/ProgramRules.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Host/SidecarHost.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

class ProgramNotices {
 public:
  struct Callbacks {
    // Shows it. A click opens the program. False where Windows refused it.
    std::function<bool(const std::wstring& title, const std::wstring& text, const std::string& programId)> show;
    // Whether Windows shows the app's notifications at all.
    std::function<bool()> isPermitted;
  };

  ProgramNotices(SidecarHost& host, Callbacks callbacks);
  ~ProgramNotices();
  ProgramNotices(const ProgramNotices&) = delete;
  ProgramNotices& operator=(const ProgramNotices&) = delete;

  // The host's state or its sidecar changed.
  void OnHost();
  // Windows locked the session, or it was unlocked. A locked screen shows no name.
  void SetLocked(bool locked) { locked_ = locked; }

 private:
  using Controller = urnet::SidecarProgramNoticesViewController;
  using Snapshot = urnet::SidecarProgramNoticesSnapshot;

  void Take(const Snapshot* snapshot);
  void TellNext();

  SidecarHost& host_;
  const Callbacks callbacks_;
  Snapshot now_;
  NoticeLine line_;
  bool locked_ = false;
  // the sidecar the controller was opened on
  std::optional<uint64_t> openedFor_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer rest_{nullptr};
  // last, so it closes before what its callbacks use
  ControllerHolder<Controller, Snapshot> holder_;
};

}  // namespace urnw::sidecar::bot
