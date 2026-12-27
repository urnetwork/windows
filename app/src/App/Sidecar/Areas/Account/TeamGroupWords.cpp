// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/TeamGroupWords.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;

namespace {

hstring PersonReason(const std::string& id) {
  if (id == urnet::SidecarTeamGroupNoDevice) return Loc("team_groups_reason_no_device");
  if (id == urnet::SidecarTeamGroupWaits) return Loc("team_groups_reason_waits");
  if (id == urnet::SidecarTeamGroupSignatures) return Loc("team_groups_reason_signatures");
  if (id == urnet::SidecarTeamGroupOwner) return Loc("team_groups_reason_owner");
  if (id == urnet::SidecarTeamGroupOtherRole) return Loc("team_groups_reason_other_role");
  return TeamReason(id);
}

}  // namespace

hstring GroupPersonNote(const urnet::SidecarTeamGroupPerson& person) {
  return FactsLine({PersonReason(person.reason_id),
                    person.keys_until_millis == 0
                        ? hstring{}
                        : Say("team_groups_keys_until", InSentence(DateTimeText(person.keys_until_millis)))});
}

void AddGroupLosses(std::vector<kit::Item>& items, const GroupPeople& losing, bool bySignIn) {
  const auto& people = ValuesOf(losing);
  if (!people.empty()) {
    const auto count = static_cast<int64_t>(people.size());
    AddSaid(items, "losing", SayCount("team_groups_follow_losing", count, count), kit::Tone::Caution);
    kit::Group rows;
    for (const auto& person : people) {
      rows.rows.push_back({.key = "losing-" + person.key,
                           .title = PersonName(person.email),
                           .whole = true,
                           .supporting = GroupPersonNote(person)});
    }
    items.push_back({.key = "losing-people", .part = std::move(rows)});
  }
  if (bySignIn) AddSaid(items, "by-sign-in", Loc("team_groups_follow_by_sign_in"), kit::Tone::Caution);
}

void AddFollowsGroup(std::vector<kit::Item>& items, const hstring& role, const std::string& group) {
  if (group.empty()) return;
  AddSaid(items, "follows-group", Say("team_role_change_follows_group", InSentence(role), InSentence(NameText(group))),
          kit::Tone::Caution);
}

}  // namespace urnw::sidecar::account
