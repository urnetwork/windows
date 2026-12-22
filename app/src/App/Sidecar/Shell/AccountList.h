// Account's list (A1): a row for each of its pages, the sidecar's as the sdk's shell
// controller gives them, then the destinations of the app as it ships that have no
// section of their own.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>

#include "Sidecar/Shell/Screen.h"

namespace urnw::sidecar {

class AccountList final : public Screen {
 public:
  explicit AccountList(const ScreenContext& context);

  void OnDetail(const std::optional<Route>& detail) override;
  bool FocusRow(const Route& closed) override;

 protected:
  void OnShell() override { Draw(); }

 private:
  void Draw();

  std::optional<Route> detail_;
};

}  // namespace urnw::sidecar
