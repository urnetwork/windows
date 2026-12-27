// Account's list (A1, A3), as the sdk's SidecarAccountRowsViewController gives it:
// which rows there are, their groups and order, and what each says at its end. Here
// are the title, icon and screen of each row id. The list needs no sidecar.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string>

#include "Sidecar/Shell/Screen.h"

namespace urnw::sidecar {

class AccountList final : public Screen {
 public:
  explicit AccountList(const ScreenContext& context);
  // With these rows and no controller, for a preview.
  AccountList(const ScreenContext& context, urnet::SidecarAccountRowsSnapshot rows);

  void OnDetail(const std::optional<Route>& detail) override;
  bool FocusRow(const Route& closed) override;

 protected:
  void OnShell() override;

 private:
  void Draw();
  // The page Account's own rows are the window's (AccountPage.h), but for the one to the
  // network's own domains: a Team's are in Team.
  void TellPage();
  // Somebody claims the network's name: over all rows, until it is settled.
  void ListenToName();

  // the controller's row for what is open, "" for none
  std::string openId_;
  urnet::SidecarAccountRowsSnapshot rows_;
  std::optional<urnet::SidecarNameNotice> claimed_;
  // what the controller was told of Advanced Mode
  bool developer_ = false;
  ControllerHolder<urnet::SidecarAccountRowsViewController, urnet::SidecarAccountRowsSnapshot>* controller_ = nullptr;
};

}  // namespace urnw::sidecar
