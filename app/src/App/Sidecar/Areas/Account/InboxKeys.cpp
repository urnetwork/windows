// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/InboxKeys.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Core/RemovalWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;

hstring InboxKeysName(const std::string& kind, const std::string& name) {
  return name.empty() ? Loc(InboxKeysNameKey(kind)) : NameText(name);
}

hstring InboxKeysText(const std::string& kind, const std::string& keys) { return Loc(InboxKeysTextKey(kind, keys)); }

void AddInboxKeysLosses(std::vector<kit::Item>& items, const InboxKeysLosses& losses, const hstring& title) {
  kit::Group group;
  for (const auto& loss : ValuesOf(losses)) {
    group.rows.push_back({.key = "lost-" + std::to_string(group.rows.size()),
                          .title = InboxKeysName(loss.kind_id, loss.name),
                          .whole = true,
                          .supporting = InboxKeysText(loss.kind_id, loss.keys_id)});
  }
  if (group.rows.empty()) return;
  items.push_back({.key = "lost-title", .part = kit::SectionTitle{title}});
  items.push_back({.key = "lost", .part = std::move(group)});
}

kit::Item LoseKeysItem(const hstring& yes, bool on, bool enabled, std::function<void(bool on)> set) {
  return {.key = "lose-keys",
          .part = kit::Group{std::vector<kit::Row>{{.key = "lose-keys",
                                                    .title = yes,
                                                    .whole = true,
                                                    .end = kit::End::Switch(on, std::move(set)),
                                                    .enabled = enabled}}}};
}

}  // namespace urnw::sidecar::account
