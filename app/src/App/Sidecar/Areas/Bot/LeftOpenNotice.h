// Windows' notification of the weekly digest of what is left open, for a member who turned
// it on (DESIGN-UI.md T72). It follows the digest for as long as the app lives, window or
// not. The sdk says when there is one, and gives it until it was told. It has two counts and
// no title of a work: a locked screen shows it too. Where Windows shows none of the app's
// notifications the Bot's page has a row in its place (RunScreen.cpp).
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
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// "4 new", and what has waited for the person for over a week.
kit::hstring LeftOpenNoticeWords(const urnet::SidecarLeftOpenNotice& notice);

class LeftOpenNotice {
 public:
  struct Callbacks {
    // Shows it. A click opens the list. False where Windows refused it.
    std::function<bool(const std::wstring& title, const std::wstring& text)> show;
    // Whether Windows shows the app's notifications at all.
    std::function<bool()> isPermitted;
  };

  LeftOpenNotice(SidecarHost& host, Callbacks callbacks);
  ~LeftOpenNotice();
  LeftOpenNotice(const LeftOpenNotice&) = delete;
  LeftOpenNotice& operator=(const LeftOpenNotice&) = delete;

  // The host's state or its sidecar changed.
  void OnHost();

 private:
  using Controller = urnet::SidecarLeftOpenNoticeViewController;
  using Snapshot = urnet::SidecarLeftOpenNoticeSnapshot;

  void Take(const Snapshot* snapshot);
  void Tell();

  SidecarHost& host_;
  const Callbacks callbacks_;
  std::optional<urnet::SidecarLeftOpenNotice> notice_;
  NoticeLine line_;
  // the sidecar the controller was opened on
  std::optional<uint64_t> openedFor_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer rest_{nullptr};
  // last, so it closes before what its callbacks use
  ControllerHolder<Controller, Snapshot> holder_;
};

}  // namespace urnw::sidecar::bot
