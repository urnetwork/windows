// T13's second group: a person's Go apps, under their own heading below the programs, and
// New Go app in that page's menu. A person who has none, or whose core can't have any, sees
// no heading for them. Where the programs fill the page (more than a hundred), a row there
// opens the Go apps' own page.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Core/ListWindow.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

class GoAppsGroup {
 public:
  using Controller = urnet::SidecarGoAppsViewController;
  using Snapshot = urnet::SidecarGoAppsSnapshot;
  using Holder = ControllerHolder<Controller, Snapshot>;

  // `redraw` draws the page that the group stands on.
  GoAppsGroup(kit::FrameworkElement over, const ScreenContext& context, std::function<void()> redraw);

  // What the page holds the controller with, and where it is held, null in a preview.
  std::function<Controller(const urnet::Sidecar&, const urnet::Api&)> Opens() const;
  void SetHolder(Holder* holder) { holder_ = holder; }
  // Each snapshot, or null where there is no controller to be had.
  void Draw(const Snapshot* snapshot);

  // The first of the page's menu; none where no Go app can be made.
  std::optional<kit::Action> NewAction();
  // The group under its heading, or with `asRow` the row that opens its page.
  void AddTo(std::vector<kit::Item>& items, bool asRow);
  // The same on its own page: there it says too that there are none, or why.
  void AddAlone(std::vector<kit::Item>& items);
  // The row's key whose page was closed; "" where the route is no Go app's.
  static std::string RowKeyOf(const Route& closed);

  void OpenNew();

 private:
  bool HasContent() const;
  hstring WaitingWords() const;
  void AddRows(std::vector<kit::Item>& items);
  kit::Row RowOf(const urnet::SidecarGoAppRow& app);
  void Act(std::function<void(const Controller&)> action);
  void Make();
  void DrawNew();

  const kit::FrameworkElement over_;
  const ScreenContext context_;
  const std::function<void()> redraw_;
  Holder* holder_ = nullptr;
  // without its rows
  std::optional<Snapshot> shown_;
  ListWindow<urnet::SidecarGoAppRow> window_;
  const std::shared_ptr<KeptText> search_ = std::make_shared<KeptText>();
  // New Go app is open, with the name as it is typed
  bool naming_ = false;
  std::string name_;
  // last, so it closes while what it draws still stands
  SheetSlot sheet_;
};

// "go_apps", the page of its own.
void AddGoAppsPage(Areas& areas);

}  // namespace urnw::sidecar::bot
