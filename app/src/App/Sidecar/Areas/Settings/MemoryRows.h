// Memory's switch and the way to what it holds, for the pages that also have a mentor's:
// the amplifiers and a program's page. The page itself is MemoryScreen's.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <utility>

#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::settings {

// Whether the snapshot says if memory is on: not before a read, and not before the first
// record, when there is no place that could keep it.
bool KnowsMemory(const urnet::SidecarMemorySnapshot& snapshot);
// Why the last change wasn't made; empty for none.
kit::hstring MemoryProblem(const std::string& reason);

class MemoryRows {
 public:
  using Controller = urnet::SidecarMemoryViewController;
  using Snapshot = urnet::SidecarMemorySnapshot;
  using Holder = ControllerHolder<Controller, Snapshot>;

  // `open` opens the page Memory, and `redraw` draws the page that the rows stand on.
  MemoryRows(std::function<void()> open, std::function<void()> redraw)
      : open_(std::move(open)), redraw_(std::move(redraw)) {}

  // Where it is held, null in a preview.
  void SetHolder(Holder* holder) { holder_ = holder; }
  void Draw(const Snapshot* snapshot);
  // Nothing while it is read. Where nobody knows whether it is on, only the way to its page,
  // which says why.
  void AddTo(kit::Group& group);

 private:
  const std::function<void()> open_;
  const std::function<void()> redraw_;
  Holder* holder_ = nullptr;
  std::optional<Snapshot> shown_;
};

// For a preview.
urnet::SidecarMemorySnapshot SampleMemory();

}  // namespace urnw::sidecar::settings
