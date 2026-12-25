// The deleted account's page over the sign-in page (DeletedNetworkScreen.h). While the
// sign-in page shows and nobody is signed in, it asks the sdk whether this computer still
// has something of the network whose sign-in ended because it was deleted, now or before
// this app was started again (Host/DeletedNetworkKept.h). The sdk starts the services in
// this app only where there is something, and stops them with the page. The erase stands
// behind the person's press alone.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "Sdk.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Core/InSight.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::account {

class DeletedNetworkScreen;

// The page's controller with the daemon it opens from, which is nobody's sign-in's: the
// two close together, the page first, so that the daemon follows no next sign-in.
class SignedOutNetwork {
 public:
  SignedOutNetwork() = default;
  SignedOutNetwork(urnet::SidecarDaemon daemon, urnet::SidecarDeletedNetworkViewController controller)
      : daemon_(std::move(daemon)), controller_(std::move(controller)) {}
  explicit operator bool() const { return static_cast<bool>(controller_); }

  auto addListener(std::function<void()> listener) const {
    return controller_.addListener([listener = std::move(listener)](auto&&...) { listener(); });
  }
  auto getSnapshot() const { return controller_.getSnapshot(); }
  void start() const { controller_.start(); }
  void stop() const { controller_.stop(); }
  void close() const {
    controller_.close();
    daemon_.close();
  }

  void erase(const std::string& key) const { controller_.erase(key); }
  void dismiss(const std::string& key) const { controller_.dismiss(key); }

 private:
  urnet::SidecarDaemon daemon_;
  urnet::SidecarDeletedNetworkViewController controller_;
};

class DeletedNetworkPane {
 public:
  // `onShows` is told when the page comes to stand there, and when it leaves.
  DeletedNetworkPane(SidecarHost& host, std::function<void()> onShows);
  ~DeletedNetworkPane();

  DeletedNetworkPane(const DeletedNetworkPane&) = delete;
  DeletedNetworkPane& operator=(const DeletedNetworkPane&) = delete;

  kit::FrameworkElement root() const;
  // Whether it has something to say: it then stands in the sign-in page's place.
  bool shows() const { return shows_; }
  // The sign-in page is there and nobody is signed in, or that is over.
  void SetSignedOut(bool signedOut);
  void SetSight(const Sight& sight);

 private:
  void Draw(const urnet::SidecarDeletedNetworkSnapshot* now);
  void SetShows(bool shows);

  SidecarHost& host_;
  const std::function<void()> onShows_;
  const std::shared_ptr<DeletedNetworkScreen> screen_;
  bool signedOut_ = false;
  bool shows_ = false;
  // last, so it closes while what it draws still stands
  ControllerHolder<SignedOutNetwork, urnet::SidecarDeletedNetworkSnapshot> holder_;
};

}  // namespace urnw::sidecar::account
