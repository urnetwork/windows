// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Burner/PeoplePicker.h"

#include <utility>

#include "PageContext.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

const char* PartialKey(std::string_view) { return "burner_group_partial"; }

}  // namespace

hstring PersonName(const urnet::SidecarMailPerson& person) {
  if (person.me) return Loc("route_you");
  const hstring name = NameText(person.name);
  if (!name.empty()) return name;
  return person.address.empty() ? Loc(RoleKey(person.role)) : AddressText(person.address);
}

hstring PersonLine(const urnet::SidecarMailPerson& person) {
  const bool named = person.me || !person.name.empty();
  return FactsLine({named ? AddressText(person.address) : hstring{},
                    !person.role.empty() && (named || !person.address.empty()) ? Loc(RoleKey(person.role)) : hstring{}});
}

void PeoplePicker::Add(std::vector<kit::Item>& items, const urnet::SidecarMailPeople& people) {
  const bool team = people.scope == urnet::SidecarMailPeopleTeam;
  const bool alone = people.scope == urnet::SidecarMailPeopleAlone;
  const bool signedOut = people.scope == urnet::SidecarMailPeopleNotSignedIn;
  if (team && people.can_search) {
    items.push_back({.key = "people-search",
                     .part = kit::Search{.name = Loc("burner_search_title"),
                                         .query = winrt::to_hstring(people.query),
                                         .changed = acts_.search}});
  }
  if (team) {
    std::vector<kit::Row> rows;
    for (const auto& person : held_.rows()) {
      rows.push_back({.key = "person:" + person->key,
                      .title = PersonName(*person),
                      .supporting = FactsLine(
                          {PersonLine(*person), TaskText(person->task, PartialKey, "burner_group_write_unknown")}),
                      .end = kit::End::Switch(person->chosen, [choose = acts_.choose, key = person->key](bool chosen) {
                        choose(key, chosen);
                      })});
    }
    if (!rows.empty()) items.push_back({.key = "people", .part = kit::Group{std::move(rows)}});
    AddMore(items, "people-more", held_.end(), acts_.more);
  }
  if (team && people.count == 0) {
    items.push_back(MessageItem("people-none", Loc("burner_group_nobody")));
  } else if (!team && !alone && !signedOut) {
    const bool reading = people.read && people.read->state == urnet::SidecarReadLoading;
    items.push_back(MessageItem("people-unknown", Loc("burner_group_team_status_unavailable"),
                                reading ? std::nullopt
                                        : std::optional<kit::Action>(
                                              kit::Action{.label = Loc("retry"), .run = acts_.refresh})));
  }
  if (!alone && !signedOut && !(team && people.can_invite)) return;
  items.push_back(
      {.key = "team",
       .part = kit::Group{{{.key = "TM1",
                            .title = Loc(team    ? "burner_group_invite"
                                         : alone ? "burner_group_create_team_to_add_people"
                                                 : "burner_group_member_sign_in"),
                            .supporting = team ? Loc("burner_group_invite_line") : hstring{},
                            .end = kit::End::Go(),
                            .press = acts_.team}}}});
}

}  // namespace urnw::sidecar::burner
