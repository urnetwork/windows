// What admins sign for the Team, in words: the rights that a role of the Team's own can
// have, what a signature on this device did, and why none was given
// (plan of the sdk: sidecar_team_rights.go).
//
// The sdk's own error text is for its log and never stands here.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "PageContext.h"
#include "Sdk.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::account {

// What a right lets its holder do, "" for one that this app doesn't know: a page leaves it
// out, and nobody signs for it here.
kit::hstring RightName(const std::string& id);
// "" for none
kit::hstring RightNames(const std::optional<urnet::StringList>& ids);
// Why this person can't give or take a right, "" where nothing is in the way.
kit::hstring RightReason(const std::string& id);

// Why nothing was signed, or that it isn't known whether it was.
kit::hstring SigningRefusal(const std::string& errorId, const std::string& presenceId);

// What a signature on this device did: the change is in force, in the words of `done`, or
// it waits for other admins, until `endsMillis`, or for a connection.
void AddSigned(std::vector<kit::Item>& items, const std::string& signatureId, const kit::hstring& done,
               int64_t endsMillis);

// How many admins a change takes, where this signature isn't enough, and that it takes the
// place of one that waits.
void AddSignatures(std::vector<kit::Item>& items, int64_t needed, bool replacesWaiting);

// The person's role now and their devices: whoever signs sees by more than the address
// whom it is about.
kit::hstring WhoElse(const std::string& roleId, const std::optional<urnet::SidecarTeamAccessSubjectList>& devices);
// The address beside a person is the Team's own word. Where the server's list of members
// doesn't name the same person for it, nothing can be given to it. "" where it does.
kit::hstring AddressWords(const std::string& addressId);
// "You", "" for anybody else.
kit::hstring MeWords(bool me);

// Each person with the rights that they get and lose.
template <class People>
kit::Group RightsRows(const People& people) {
  kit::Group group;
  for (const auto& person : ValuesOf(people)) {
    kit::hstring lines = FactsLine({MeWords(person.me), PersonId(person.email, person.member_id),
                                    WhoElse(person.role_id, person.devices)});
    const auto add = [&lines](const kit::hstring& line) { lines = lines.empty() ? line : lines + L"\n" + line; };
    const std::wstring gains{RightNames(person.gains)};
    const std::wstring loses{RightNames(person.loses)};
    if (!gains.empty()) add(Say("team_right_gains", gains));
    if (!loses.empty()) add(Say("team_right_loses", loses));
    if (const kit::hstring address = AddressWords(person.address_id); !address.empty()) add(address);
    group.rows.push_back({.key = "rights-" + person.member_id,
                          .title = PersonName(person.email),
                          .whole = true,
                          .supporting = lines});
  }
  return group;
}
// Whether this app has words for every right in it: nobody signs what the page can't say.
bool SaysRightIds(const std::optional<urnet::StringList>& ids);
// The rights in the first that aren't in the second.
urnet::StringList OnlyIn(const std::optional<urnet::StringList>& ids, const std::optional<urnet::StringList>& others);
template <class People>
bool SaysRights(const People& people) {
  for (const auto& person : ValuesOf(people)) {
    if (!SaysRightIds(person.gains) || !SaysRightIds(person.loses)) return false;
  }
  return true;
}

// What the role itself may do more and what no more, in one row; none where that stays.
template <class Change>
kit::Group RoleRightsRows(const std::string& name, const Change& change) {
  const urnet::StringList gains = OnlyIn(change.rights_after, change.rights_before);
  const urnet::StringList loses = OnlyIn(change.rights_before, change.rights_after);
  std::wstring lines;
  if (!gains.empty()) lines = Say("team_right_gains", std::wstring{RightNames(gains)});
  if (!loses.empty()) {
    if (!lines.empty()) lines += L"\n";
    lines += Say("team_right_loses", std::wstring{RightNames(loses)});
  }
  kit::Group group;
  if (lines.empty()) return group;
  group.rows.push_back({.key = "role",
                        .title = name.empty() ? pages::Loc("team_change_role") : NameText(name),
                        .whole = true,
                        .supporting = kit::hstring{lines}});
  return group;
}
// Whether a change of rights says something, and all of it in words of this app.
template <class Change>
bool SaysRightsChange(const Change& change) {
  const urnet::StringList gains = OnlyIn(change.rights_after, change.rights_before);
  const urnet::StringList loses = OnlyIn(change.rights_before, change.rights_after);
  const bool any = !gains.empty() || !loses.empty() || !ValuesOf(change.people).empty();
  return any && SaysRights(change.people) && SaysRightIds(gains) && SaysRightIds(loses);
}

}  // namespace urnw::sidecar::account
