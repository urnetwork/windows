// The compute balance beside the transfer balance: the sdk's one controller for every bar
// in the app that draws it (Areas/Compute/ComputeBar.h). It opens on the signed-in
// member's Api alone, so it is there with and without a sidecar, and with the gate over
// the sidecar's screens closed. When it reads, and what it adds up, are the controller's:
// it reads again with each read of the transfer balance.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "Sdk.h"
#include "Sidecar/Core/ControllerHolder.h"

namespace urnw::sidecar {

class ComputeBalance {
 public:
  using Controller = urnet::SidecarComputeBarViewController;
  using Snapshot = urnet::SidecarComputeBarSnapshot;
  using Listening = std::shared_ptr<const std::function<void()>>;

  // `loops` are the gate's: what lets go of a sidecar here comes before that one closes.
  explicit ComputeBalance(Loops loops);
  ComputeBalance(const ComputeBalance&) = delete;
  ComputeBalance& operator=(const ComputeBalance&) = delete;

  // ---- the host's ----
  // `openApi` runs off the UI thread, and is empty once that sign-in has passed.
  void Open(std::function<urnet::Api()> openApi);
  void Close();
  // The sidecar that this computer has, null before that one closes: the controller reads
  // again after a charge on this computer.
  void Attach(std::shared_ptr<const urnet::Sidecar> sidecar);

  // ---- the app's ----
  // The window is in front, or it left.
  void SetShown(bool shown) { holder_.SetShown(shown); }
  void Refresh();
  // A preview's, with no controller behind it.
  void ShowSample(Snapshot sample);

  // ---- a bar's ----
  // The last snapshot, null before the first and with nobody signed in.
  const Snapshot* now() const { return sample_ ? &*sample_ : holder_.snapshot().get(); }
  // `changed` runs at each change for as long as the caller keeps what this returns.
  Listening Listen(std::function<void()> changed);

 private:
  void Changed();

  std::optional<Snapshot> sample_;
  std::vector<std::weak_ptr<const std::function<void()>>> listeners_;
  // last, so it closes before what its callback uses
  ControllerHolder<Controller, Snapshot> holder_;
};

}  // namespace urnw::sidecar
