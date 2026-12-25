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

// Nothing was signed.
kit::hstring SigningRefusal(const std::string& errorId, const std::string& presenceId);

// What a signature on this device did: the change is in force, in the words of `done`, or
// it waits for other admins, until `endsMillis`, or for a connection.
void AddSigned(std::vector<kit::Item>& items, const std::string& signatureId, const kit::hstring& done,
               int64_t endsMillis);

// How many admins a change takes, where this signature isn't enough, and that it takes the
// place of one that waits.
void AddSignatures(std::vector<kit::Item>& items, int64_t needed, bool replacesWaiting);

// Each person with the rights that they get and lose.
template <class People>
kit::Group RightsRows(const People& people) {
  kit::Group group;
  for (const auto& person : ValuesOf(people)) {
    kit::hstring lines = PersonId(person.email, person.member_id);
    const auto add = [&lines](const char* key, const kit::hstring& rights) {
      if (rights.empty()) return;
      const kit::hstring line = Say(key, std::wstring(rights));
      lines = lines.empty() ? line : lines + L"\n" + line;
    };
    add("team_right_gains", RightNames(person.gains));
    add("team_right_loses", RightNames(person.loses));
    group.rows.push_back({.key = "rights-" + person.member_id,
                          .title = PersonName(person.email),
                          .whole = true,
                          .supporting = lines});
  }
  return group;
}
// Whether this app has words for every right in it: nobody signs what the page can't say.
template <class People>
bool SaysRights(const People& people) {
  const auto says = [](const std::optional<urnet::StringList>& ids) {
    for (const std::string& id : ValuesOf(ids)) {
      if (RightName(id).empty()) return false;
    }
    return true;
  };
  for (const auto& person : ValuesOf(people)) {
    if (!says(person.gains) || !says(person.loses)) return false;
  }
  return true;
}

}  // namespace urnw::sidecar::account
