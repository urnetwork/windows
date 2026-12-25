// What the Team's access policy says, for the pages of its roles (TM5, TM6) and of its
// rules (TM7): a rule, whom it names, and why this device can't show it.
//
// Names, notes and selectors come from whoever wrote the policy: they stand as they are,
// never as the app's own words.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string>

#include "Sdk.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::account {

// Selectors such as group:design and tag:db, action names and ports, as the policy writes
// them, read left to right. "" for none.
kit::hstring Selectors(const std::optional<urnet::StringList>& names);

// "Rule 3", with the name a person gave it.
kit::hstring RuleTitle(const urnet::SidecarTeamAccessRuleRow& rule);
// In the list of all rules: who reaches what, and how.
kit::hstring RuleLine(const urnet::SidecarTeamAccessRuleRow& rule);
// All that it says besides its name and note.
kit::Facts RuleFacts(const urnet::SidecarTeamAccessRuleRow& rule);

// Why nothing of the policy can be shown here, "" for another reason.
kit::hstring PolicyWords(const std::string& id);
// The words of a page over the policy's read, which failed for `errorId`.
ReadWords PolicyReadWords(const std::string& errorId);
template <class Read>
ReadWords PolicyReadWords(const std::optional<Read>& read) {
  return PolicyReadWords(read ? read->error_id : std::string());
}

}  // namespace urnw::sidecar::account
