// "Your account was deleted", or a team was that this person was in: what this computer
// still has of it, and its erase. It draws what it is given and opens nothing, since no
// sidecar is there to open a controller on once the sign-in ended: DeletedNetworkPane.h
// holds the controller.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Sidecar/Shell/Screen.h"

namespace urnw::sidecar::account {

class DeletedNetworkScreen final : public Screen {
 public:
  // Both get the key of the network that the person read about, whichever stands here by
  // then.
  struct Acts {
    std::function<void(const std::string& key)> erase;
    std::function<void(const std::string& key)> dismiss;
  };

  explicit DeletedNetworkScreen(const ScreenContext& context, Acts acts = {});

  void Draw(const urnet::SidecarDeletedNetworkSnapshot& now);
  // for a preview
  void ShowSample(const urnet::SidecarDeletedNetworkSnapshot& sample) { Draw(sample); }

 private:
  std::vector<kit::Action> FootOf(const urnet::SidecarDeletedNetworkSnapshot& now) const;

  const Acts acts_;
};

}  // namespace urnw::sidecar::account
