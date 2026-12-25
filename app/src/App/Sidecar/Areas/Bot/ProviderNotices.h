// Windows' notification of each model provider that charged past a budget
// (DESIGN-UI.md T60), for whoever the sdk says is told. It follows them for as long as the
// app lives, window or not, and answers nothing: a click opens the provider.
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

class ProviderNotices {
 public:
  struct Callbacks {
    // Shows it. A click opens the provider. False where Windows refused it.
    std::function<bool(const std::wstring& title, const std::wstring& text, const std::string& provider)> show;
    // Takes back the one shown last, which is no longer so.
    std::function<void()> withdraw;
    // Whether Windows shows the app's notifications at all.
    std::function<bool()> isPermitted;
  };

  ProviderNotices(SidecarHost& host, Callbacks callbacks);
  ~ProviderNotices();
  ProviderNotices(const ProviderNotices&) = delete;
  ProviderNotices& operator=(const ProviderNotices&) = delete;

  // The host's state or its sidecar changed.
  void OnHost();
  // Windows locked the session, or it was unlocked. A locked screen shows none; they are
  // shown after it.
  void SetLocked(bool locked);

 private:
  using Controller = urnet::SidecarModelProvidersViewController;
  using Snapshot = urnet::SidecarModelProvidersSnapshot;

  void Take(const Snapshot* snapshot);
  void TellNext();

  SidecarHost& host_;
  const Callbacks callbacks_;
  urnet::SidecarModelProviderNoticeList notices_;
  NoticeLine line_;
  // the notice shown last, "" for none or one that was taken back
  std::string shown_;
  bool locked_ = false;
  // the sidecar the controller was opened on
  std::optional<uint64_t> openedFor_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer rest_{nullptr};
  // last, so it closes before what its callbacks use
  ControllerHolder<Controller, Snapshot> holder_;
};

}  // namespace urnw::sidecar::bot
