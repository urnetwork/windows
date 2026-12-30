// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/SettingsRows.h"

#include "PageContext.h"
#include "Sidecar/Areas/Settings/SettingsToConfirm.h"
#include "Sidecar/Shell/Areas.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar {

using pages::Loc;
using winrt::hstring;

namespace {

hstring GroupTitle(const std::string& id) {
  if (id == "approvals") return Loc("settings_group_approvals");
  if (id == "privacy") return Loc("private_title");
  if (id == "devices") return Loc("settings_group_devices");
  if (id == "agents") return Loc("bot_agents_title");
  return {};
}

hstring RowTitle(const std::string& id) {
  if (id == "pending_approvals") return Loc("settings_pending_approvals");
  if (id == "automatic_approvals") return Loc("settings_auto_approval_title");
  if (id == "lasting_approvals") return Loc("approvals_lasting_title");
  if (id == "model_providers") return Loc("overrun_title");
  if (id == "privacy") return Loc("private_title");
  if (id == "disclosures") return Loc("disclosures_title");
  if (id == "other_devices") return Loc("other_device_title");
  if (id == "connected_services") return Loc("settings_connected_services");
  if (id == "calendars") return Loc("calendar_links_title");
  if (id == "agents") return Loc("bot_harness_title");
  if (id == "assistants") return Loc("assistants_title");
  if (id == "models") return Loc("models_title");
  if (id == "memory") return Loc("amp_memory");
  if (id == "skills") return Loc("skills_kind_skills");
  if (id == "default_mentor") return Loc("amp_default");
  return {};
}

}  // namespace

std::vector<SettingsGroup> SettingsGroupsOf(const urnet::SidecarShellSnapshot& shell, const Areas& areas,
                                            bool toConfirm) {
  std::vector<SettingsGroup> groups;
  std::string last;
  if (toConfirm) {
    // over the approvals, which are among what may wait
    last = "approvals";
    groups.push_back({GroupTitle(last), {{Loc("settings_confirm_title"), settings::kSettingsToConfirm}}});
  }
  if (!shell.settings_rows) return groups;
  for (const urnet::SidecarShellRow& row : *shell.settings_rows) {
    const hstring group = GroupTitle(row.group_id);
    const hstring title = RowTitle(row.id);
    if (!row.enabled || group.empty() || title.empty() || !areas.Find(row.id)) continue;
    if (groups.empty() || last != row.group_id) groups.push_back({group, {}});
    last = row.group_id;
    groups.back().rows.push_back({title, row.id});
  }
  return groups;
}

}  // namespace urnw::sidecar
