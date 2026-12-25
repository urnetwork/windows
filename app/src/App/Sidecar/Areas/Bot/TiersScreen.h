// Who can read your work (DESIGN-COMPUTE.md §59, T86): each of the three tiers with its
// switch, what it means and the companies in it, and each company's disclosure. The page
// itself is in Settings > Models and at the end of the list of models. Over an act that
// waits for it, it is a sheet that shows once, before the first use of anything off the
// device.
//
// The route "T86".
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>

#include <winrt/Microsoft.UI.Dispatching.h>

#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

void AddTiers(Areas& areas);

// The sheet, with a controller of its own while it is open. What waits goes on by itself
// once the page is accepted, here or on another device: its own snapshot then no longer
// needs it.
class TiersOverAct {
 public:
  TiersOverAct() = default;
  ~TiersOverAct();
  TiersOverAct(const TiersOverAct&) = delete;
  TiersOverAct& operator=(const TiersOverAct&) = delete;

  // With each snapshot of what waits. `notNow` gives the act up. True while the sheet is
  // open or on its way out: the window shows one at a time, so no other opens then, and
  // `gone` runs when one can.
  bool Show(const kit::FrameworkElement& over, const ScreenContext& context, bool needed,
            std::function<void()> notNow, std::function<void()> gone);

 private:
  using Holder = ControllerHolder<urnet::SidecarModelTiersViewController, urnet::SidecarModelTiersSnapshot>;

  void Open(const std::shared_ptr<const Attached>& attached);
  void Draw(const urnet::SidecarModelTiersSnapshot* snapshot);

  kit::FrameworkElement over_{nullptr};
  std::unique_ptr<const ScreenContext> context_;
  std::function<void()> notNow_;
  std::function<void()> gone_;
  bool closing_ = false;
  // another dialog stands in the way, or is on its way out: that is not the person's no
  bool refused_ = false;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer retry_{nullptr};
  // left by the person, while the snapshot that says so is still to come
  bool left_ = false;
  std::unique_ptr<Holder> holder_;
  // the sidecar that its controller is of
  std::weak_ptr<const Attached> attached_;
  // last, so it closes while what it draws still stands
  SheetSlot sheet_;
};

}  // namespace urnw::sidecar::bot
