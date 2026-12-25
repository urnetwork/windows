// ST1: one line over every section while something waits outside the network's
// store, and the one thing to do about it. What it says and when is the sdk's shell
// controller's.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>

#include "Sdk.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/TopLine.h"

namespace urnw::sidecar {

class MigrationBar {
 public:
  // `act` opens what the line's button names.
  explicit MigrationBar(std::function<void(const std::string& screenId)> act);
  kit::FrameworkElement root() const { return line_.root(); }
  void Show(const urnet::SidecarShellBar& bar);

 private:
  const std::function<void(const std::string& screenId)> act_;
  TopLine line_;
  std::string actionId_;
};

}  // namespace urnw::sidecar
