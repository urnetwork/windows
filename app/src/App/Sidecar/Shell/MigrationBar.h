// ST1: one line over every section while something waits outside the network's
// store, and the one thing to do about it. What it says and when is the sdk's shell
// controller's; it takes no room while that is nothing, and nobody can dismiss it.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>

#include "Sdk.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar {

class MigrationBar {
 public:
  // `act` opens what the line's button names.
  explicit MigrationBar(std::function<void(const std::string& screenId)> act);
  kit::FrameworkElement root() const { return root_; }
  void Show(const urnet::SidecarShellBar& bar);

 private:
  const std::function<void(const std::string& screenId)> act_;
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock words_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Border action_{nullptr};
  std::string kindId_;
  std::string actionId_;
};

}  // namespace urnw::sidecar
