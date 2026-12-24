// The whole of a long step as one row of cells (T27), each a run of its items in the
// colour of the one that needs a look first. A press shows a cell's items alone, and
// another press all of them.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

class PlanCells : private Lives {
 public:
  // `fits` gets how many are wide enough to press in the room there is, and `press` the
  // one whose items are asked for, -1 for all.
  PlanCells(std::function<void(int64_t count)> fits, std::function<void(int64_t cell)> press);

  kit::FrameworkElement root() const { return root_; }
  // `chosen` is the one whose items show alone, -1 for none. It keeps its height until
  // the cells are read.
  void Show(const std::vector<urnet::SidecarPlanCell>& cells, int64_t chosen);

 private:
  void Press(size_t index);

  const std::function<void(int64_t count)> fits_;
  const std::function<void(int64_t cell)> press_;
  int64_t count_ = 0;
  int64_t chosen_ = -1;
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  std::vector<winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton> cells_;
};

}  // namespace urnw::sidecar::bot
