// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/DirectLinks.h"

#include <string>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;

namespace {

// Why the switch went back, "" while it did not.
hstring ErrorWords(const std::string& id) {
  if (id.empty()) return {};
  if (id == urnet::SidecarDirectLinksErrorOffline) return Loc("direct_links_error_offline");
  if (id == urnet::SidecarDirectLinksErrorRole) return Loc("direct_links_admin");
  return Loc("direct_links_error_failed");
}

}  // namespace

void AddDirectLinks(std::vector<kit::Item>& items, const urnet::SidecarDirectLinksSnapshot* links,
                    std::function<void(bool on)> setOn) {
  if (!links || !links->read || links->read->state != urnet::SidecarReadContent) return;
  const hstring error = ErrorWords(links->error_id);
  hstring line = links->on ? Loc("direct_links_on") : Loc("direct_links_off");
  if (links->is_fixed && error.empty()) line = line + L"\n" + Loc("direct_links_admin");
  items.push_back({.key = "direct-links",
                   .part = kit::Group{{{.key = "direct-links",
                                        .title = Loc("direct_links_title"),
                                        .supporting = line,
                                        .describes = true,
                                        .end = kit::End::Switch(links->on, std::move(setOn)),
                                        .enabled = links->can_change && !links->saving}}}});
  AddSaid(items, "direct-links-error", error, kit::Tone::Danger);
}

}  // namespace urnw::sidecar::account
