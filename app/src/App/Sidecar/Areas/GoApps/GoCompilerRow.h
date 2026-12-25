// What the app's own Go compiler takes on this computer's disk, with Remove, in the
// settings of the storage. An app without one, and one that hasn't got it ready yet, has no
// row.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <optional>
#include <vector>

#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

class GoCompilerRow {
 public:
  using Controller = urnet::SidecarGoCompilerViewController;
  using Snapshot = urnet::SidecarGoCompilerSnapshot;
  using Holder = ControllerHolder<Controller, Snapshot>;

  // `redraw` draws the page that the row stands on.
  explicit GoCompilerRow(std::function<void()> redraw) : redraw_(std::move(redraw)) {}

  // Where it is held, null in a preview.
  void SetHolder(Holder* holder) { holder_ = holder; }
  void Draw(const Snapshot* snapshot);
  void AddTo(std::vector<kit::Item>& items);

 private:
  const std::function<void()> redraw_;
  Holder* holder_ = nullptr;
  std::optional<Snapshot> shown_;
};

}  // namespace urnw::sidecar::bot
