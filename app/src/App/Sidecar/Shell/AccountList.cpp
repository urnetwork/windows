// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/AccountList.h"

#include "PageContext.h"

namespace urnw::sidecar {

using pages::Loc;

namespace {

struct RowInfo {
  // the shell controller's row id, "" for the app's own rows
  std::string_view id;
  std::string_view screen;
  std::string_view argument;
  const char* titleKey;
  // Segoe Fluent Icons
  const wchar_t* glyph;
};

constexpr RowInfo kSidecarRows[] = {
    {"leaderboard", "wallet", "leaderboard", "leaderboard", L"\xE9D2"},
    {"compute_balance", "T7", "", "account_compute_balance", L"\xE950"},
    {"team", "TM1", "", "account_team", L"\xE716"},
    {"bridge", "BR1", "", "account_bridge", L"\xE71B"},
    {"connected_apps", "A5", "", "account_connected_apps", L"\xECAA"},
    {"plans", "A6", "", "account_plans", L"\xE8EC"},
    {"storage", "ST3", "", "account_storage", L"\xEDA2"},
};

constexpr RowInfo kOverview{"", "account", "", "account", L"\xE77B"};

// what the app's navigation has beside Connect and Account while the gate is closed
constexpr RowInfo kAppRows[] = {
    {"", "network", "", "network", L"\xE774"},
    {"", "wallet", "", "earnings", L"\xE8C7"},
    {"", "settings", "", "settings", L"\xE713"},
    {"", "developer", "", "developer", L"\xEBE8"},
    {"", "support", "", "settings_rate_urnetwork", L"\xE734"},
};

std::string KeyOf(const Route& route) {
  return route.argument.empty() ? route.screen : route.screen + "-" + route.argument;
}

}  // namespace

AccountList::AccountList(const ScreenContext& context) : Screen(context, Loc("account")) {
  ShowsWithoutSidecar();
  Draw();
}

void AccountList::OnDetail(const std::optional<Route>& detail) {
  detail_ = detail;
  Draw();
}

bool AccountList::FocusRow(const Route& closed) { return Screen::FocusRow({KeyOf(closed), ""}); }

void AccountList::Draw() {
  const auto rowOf = [this](const RowInfo& info) {
    Route route{std::string(info.screen), std::string(info.argument)};
    kit::Row row;
    row.key = KeyOf(route);
    row.title = Loc(info.titleKey);
    row.glyph = info.glyph;
    row.end = kit::End::Go();
    row.selected = detail_ == route;
    row.press = [open = context().open, route = std::move(route)] { open(route); };
    return row;
  };
  kit::Group pages;
  pages.rows.push_back(rowOf(kOverview));
  if (const auto& rows = host().shell().account_rows) {
    for (const auto& shown : *rows) {
      for (const RowInfo& info : kSidecarRows) {
        if (info.id != shown.id) continue;
        kit::Row row = rowOf(info);
        row.enabled = shown.enabled;
        if (!shown.enabled) row.supporting = Loc("sidecar_state_unavailable");
        pages.rows.push_back(std::move(row));
      }
    }
  }
  kit::Group app;
  for (const RowInfo& info : kAppRows) {
    if (info.screen == "developer" && !context().developer()) continue;
    app.rows.push_back(rowOf(info));
  }
  Show({{.key = "pages", .part = std::move(pages)}, {.key = "app", .part = std::move(app)}});
}

}  // namespace urnw::sidecar
