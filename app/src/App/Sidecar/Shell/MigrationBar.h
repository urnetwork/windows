// ST1: one line over every section while something waits outside the network's
// store, or a plan ended, and the one thing to do about it. What it says and when is the
// sdk's shell controller's.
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
  // Opens what the line's button names; `ofOffer`: the move's page for what a plan offers.
  using Act = std::function<void(const std::string& screenId, bool ofOffer)>;
  explicit MigrationBar(Act act);
  kit::FrameworkElement root() const { return line_.root(); }
  void Show(const urnet::SidecarShellBar& bar);

 private:
  const Act act_;
  TopLine line_;
  // the kind and the action that its button was made for
  std::string action_;
};

}  // namespace urnw::sidecar
