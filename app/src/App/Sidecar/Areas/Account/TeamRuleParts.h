// What a rule of the Team's access policy is made of, in words: whom and what it names,
// what it allows, why the policy doesn't take it, and what a change of the rules does.
//
// Names, addresses and the policy's own text come from whoever wrote them: they stand as
// they are, never as the app's own words. What this app has no words for stands as the
// policy writes it.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "Sdk.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::account {

// A text of the policy, read left to right.
kit::hstring PolicyText(const std::string& text);

// Whom or what one entry of a rule names, and what it is where the name doesn't say so.
kit::hstring PartName(const urnet::SidecarTeamRulePart& part);
kit::hstring PartFacts(const urnet::SidecarTeamRulePart& part);
// "" for none
kit::hstring PartNames(const std::optional<urnet::SidecarTeamRulePartList>& parts);

// What a rule can allow; a word of the policy that this app doesn't know stands as it is.
kit::hstring WayName(const std::string& id);
kit::hstring WayNames(const std::optional<urnet::StringList>& ids);
// Those of the open rule that are on.
kit::hstring WayNames(const std::optional<urnet::SidecarTeamRuleWayList>& ways);

// What the draft does with a row, "" for one that it leaves alone.
kit::hstring MarkWords(const std::string& markId);
// Why the policy doesn't take it, with what was written where that helps.
kit::hstring ProblemWords(const urnet::SidecarTeamRuleProblem& problem);

// A person and the one's devices, or a device, one after the other.
kit::hstring SubjectNames(const std::optional<urnet::SidecarTeamAccessSubjectList>& subjects, int64_t count);
// What people gain or lose.
kit::hstring EffectWords(const urnet::SidecarTeamRulesEffect& effect);
// Whether this app has words for what it does: nobody saves what the page can't say.
bool SaysEffect(const urnet::SidecarTeamRulesEffect& effect);
// "" for one of a newer sdk
kit::hstring WarningWords(const urnet::SidecarTeamRulesWarning& warning);

}  // namespace urnw::sidecar::account
