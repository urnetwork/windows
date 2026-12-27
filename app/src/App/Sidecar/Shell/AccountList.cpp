// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/AccountList.h"

#include <utility>

#include "LeaderboardIndicator.h"
#include "PageContext.h"
#include "Sidecar/Areas/Account/Names.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar {

using pages::Loc;

namespace {

struct RowInfo {
  // the controller's row id
  std::string_view id;
  std::string_view screen;
  std::string_view argument;
  const char* titleKey;
  // Segoe Fluent Icons
  const wchar_t* glyph;
};

constexpr RowInfo kRows[] = {
    {"account", "account", "", "account", L"\xE77B"},
    {"leaderboard", "wallet", "leaderboard", "leaderboard", L"\xE9D2"},
    {"compute_balance", "T7", "", "account_compute_balance", L"\xE950"},
    {"team", "TM1", "", "account_team", L"\xE716"},
    {"bridge", "BR1", "", "account_bridge", L"\xE71B"},
    {"connected_apps", "A5", "", "account_connected_apps", L"\xECAA"},
    {"plans", "A6", "", "account_plans", L"\xE8EC"},
    {"storage", "ST3", "", "account_storage", L"\xEDA2"},
    {"network", "network", "", "network", L"\xE774"},
    {"earnings", "wallet", "", "earnings", L"\xE8C7"},
    {"settings", "settings", "", "settings", L"\xE713"},
    {"developer", "developer", "", "developer", L"\xEBE8"},
};

std::string RowIdOf(const Route& route) {
  for (const RowInfo& info : kRows) {
    if (info.screen == route.screen && info.argument == route.argument) return std::string(info.id);
  }
  return "";
}

// What stands at the end of a row; nothing while it is on its way. A value this app
// has no words for is not there.
kit::hstring ValueOf(const urnet::SidecarAccountRow& row) {
  if (row.value_id == "projected") {
    // "#173 projected", as the Protocol board's card says it
    return kit::OwnDigits("#" + leaderboard::GroupedRank(row.count)) + L" " +
           Loc("leaderboard_protocol_projected");
  }
  if (row.value_id == "waiting") return FactsLine({Loc("network_menu_badge_waiting"), CountText(row.count)});
  if (row.value_id == "team_name") return winrt::to_hstring(row.name);
  if (row.value_id == "devices") return CountText(row.count);
  return {};
}

}  // namespace

AccountList::AccountList(const ScreenContext& context) : Screen(context, Loc("account")) {
  ShowsWithoutSidecar();
  controller_ = &HoldWithoutSidecar<urnet::SidecarAccountRowsViewController, urnet::SidecarAccountRowsSnapshot>(
      [](const urnet::Api& api) { return api.openSidecarAccountRowsViewController(urnet::SidecarAccountAppWindows); },
      [this](const urnet::SidecarAccountRowsSnapshot* snapshot) {
        rows_ = snapshot ? *snapshot : urnet::SidecarAccountRowsSnapshot{};
        Draw();
        TellPage();
      });
  ListenToName();
  OnShell();
}

void AccountList::ListenToName() {
  HoldWithoutSidecar<urnet::SidecarNamePageViewController, urnet::SidecarNamePageSnapshot>(
      [](const urnet::Api& api) { return api.openSidecarNamePageViewController(urnet::OAuthPlatformWindows); },
      [this](const urnet::SidecarNamePageSnapshot* snapshot) {
        claimed_ = snapshot ? snapshot->notice : std::nullopt;
        Draw();
      });
}

AccountList::AccountList(const ScreenContext& context, urnet::SidecarAccountRowsSnapshot rows)
    : Screen(context, Loc("account")), rows_(std::move(rows)) {
  ShowsWithoutSidecar();
  Draw();
  TellPage();
}

void AccountList::TellPage() {
  if (!context().accountDomains) return;
  bool domains = false;
  if (rows_.page_rows) {
    for (const urnet::SidecarAccountRow& row : *rows_.page_rows) domains |= row.id == urnet::SidecarAccountRowDomains;
  }
  context().accountDomains(domains);
}

void AccountList::OnShell() {
  if (!controller_ || developer_ == context().developer()) return;
  developer_ = context().developer();
  controller_->Act([on = developer_](const urnet::SidecarAccountRowsViewController& controller) {
    controller.setDeveloperOptions(on);
  });
}

void AccountList::OnDetail(const std::optional<Route>& detail) {
  std::string id = detail ? RowIdOf(*detail) : "";
  if (id == openId_) return;
  openId_ = std::move(id);
  Draw();
}

bool AccountList::FocusRow(const Route& closed) { return Screen::FocusRow({RowIdOf(closed), ""}); }

void AccountList::Draw() {
  std::vector<kit::Item> groups;
  if (claimed_) groups.push_back(account::NameClaimedItem(*claimed_, context()));
  kit::Group group;
  std::string groupId;
  const auto endGroup = [&] {
    if (!group.rows.empty()) groups.push_back({.key = groupId, .part = std::exchange(group, {})});
  };
  if (rows_.rows) {
    for (const urnet::SidecarAccountRow& row : *rows_.rows) {
      const RowInfo* info = nullptr;
      for (const RowInfo& known : kRows) {
        if (known.id == row.id) info = &known;
      }
      if (!info) continue;
      if (row.group_id != groupId) {
        endGroup();
        groupId = row.group_id;
      }
      kit::Row shown;
      shown.key = row.id;
      shown.title = Loc(info->titleKey);
      if (!row.enabled) shown.supporting = Loc("sidecar_state_unavailable");
      shown.glyph = info->glyph;
      shown.end = kit::End::Go(ValueOf(row));
      shown.selected = row.id == openId_;
      shown.enabled = row.enabled;
      shown.press = [open = context().open, route = Route{std::string(info->screen), std::string(info->argument)}] {
        open(route);
      };
      group.rows.push_back(std::move(shown));
    }
  }
  endGroup();
  Show(std::move(groups));
}

}  // namespace urnw::sidecar
