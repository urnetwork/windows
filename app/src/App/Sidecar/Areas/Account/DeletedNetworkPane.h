// The deleted account's page over the sign-in page (DeletedNetworkScreen.h). While the
// sign-in page shows and nobody is signed in, the sdk says for each network that is gone
// whether this computer still has something of it, also of one that ended before this app
// was started again. It starts the services in this app only where there is something. The
// erase stands behind the person's press alone.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>

#include "Sdk.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Core/InSight.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::account {

class DeletedNetworkScreen;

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
  ControllerHolder<urnet::SidecarDeletedNetworkViewController, urnet::SidecarDeletedNetworkSnapshot> holder_;
};

}  // namespace urnw::sidecar::account
