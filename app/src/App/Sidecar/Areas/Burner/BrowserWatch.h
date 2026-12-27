// The web browsers that ask to use Burner, for as long as the app runs: one controller, whose
// question the window shows over any page (BrowserAsk.h). While the window isn't in front a
// notification says who asks, and its click brings the window with the question.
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

#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::burner {

// The question's title: "Let Firefox use Burner?"
kit::hstring BrowserAskTitle(const urnet::SidecarBrowser& browser);

class BrowserWatch {
 public:
  using Controller = urnet::SidecarBrowsersViewController;
  using Snapshot = urnet::SidecarBrowsersSnapshot;
  using Listening = std::shared_ptr<const std::function<void()>>;

  struct Callbacks {
    std::function<void(const std::wstring& title)> show;
    std::function<void()> withdraw;
    // the window is in front of all others
    std::function<bool()> inFront;
  };

  BrowserWatch(SidecarHost& host, Callbacks callbacks);
  BrowserWatch(const BrowserWatch&) = delete;
  BrowserWatch& operator=(const BrowserWatch&) = delete;

  // The host's state or its sidecar changed.
  void OnHost();
  // A preview's, with no controller behind it.
  void ShowSample(Snapshot sample) { Take(&sample); }

  // The browser that waits for an answer, the first of them, or null.
  const urnet::SidecarBrowser* waiting() const { return waiting_ ? &*waiting_ : nullptr; }
  void Allow(const std::string& id);
  void Refuse(const std::string& id);
  // Runs at each change while what comes back lives.
  Listening Listen(std::function<void()> changed);

 private:
  void Take(const Snapshot* snapshot);

  SidecarHost& host_;
  const Callbacks callbacks_;
  std::optional<urnet::SidecarBrowser> waiting_;
  // whom the notification named, "" while there is none
  std::string told_;
  std::vector<std::weak_ptr<const std::function<void()>>> listeners_;
  // the sidecar the controller was opened on
  std::optional<uint64_t> openedFor_;
  // last, so it closes before what its callback uses
  ControllerHolder<Controller, Snapshot> holder_;
};

}  // namespace urnw::sidecar::burner
