// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/TeamRuleWords.h"

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Core/LeftToRight.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;
using Rule = urnet::SidecarTeamAccessRuleRow;

hstring Selectors(const std::optional<urnet::StringList>& names) {
  std::wstring line;
  if (names) {
    for (const std::string& name : *names) line += (line.empty() ? L"" : L", ") + std::wstring(NameText(name));
  }
  return hstring{LeftToRightText(line)};
}

hstring RuleTitle(const Rule& rule) {
  return FactsLine({Say("team_role_rule_number", rule.number), NameText(rule.name)});
}

hstring RuleLine(const Rule& rule) {
  const hstring ports = Selectors(rule.ports);
  return FactsLine({Say("team_rules_line", std::wstring(Selectors(rule.from)), std::wstring(Selectors(rule.to))),
                    Selectors(rule.allow), ports.empty() ? hstring{} : Say("team_rules_ports", std::wstring(ports)),
                    // one that ended lets nobody in
                    rule.expired ? Loc("claim_expired") : hstring{}});
}

kit::Facts RuleFacts(const Rule& rule) {
  kit::Facts facts;
  const auto add = [&facts](const hstring& label, const hstring& value) {
    if (!value.empty()) facts.facts.push_back({label, value});
  };
  add(Loc("approval_field_from"), Selectors(rule.from));
  add(Loc("approval_field_reaches"), Selectors(rule.to));
  add(Loc("approval_field_allows"), Selectors(rule.allow));
  add(Loc("approval_field_ports"), Selectors(rule.ports));
  add(Loc("team_rules_via"), Selectors(rule.via));
  add(Loc("team_rules_approvers"), Selectors(rule.approvers));
  // one is what a person expects
  if (1 < rule.approver_count) add(Loc("team_rules_approvals_needed"), CountText(rule.approver_count));
  if (0 < rule.max_duration_millis) add(Loc("team_rules_at_most"), bot::DurationText(rule.max_duration_millis / 1000));
  add(Loc("expires"), rule.expired                 ? Loc("claim_expired")
                      : 0 < rule.expires_millis ? DateTimeText(rule.expires_millis)
                                                : hstring{});
  return facts;
}

hstring PolicyWords(const std::string& id) {
  if (id == urnet::SidecarTeamAccessNotHeld) return Loc("team_roles_not_held");
  if (id == urnet::SidecarTeamAccessUpgrade) return Loc("team_roles_upgrade");
  if (id == urnet::SidecarTeamAccessForked) return Loc("team_roles_forked");
  return {};
}

ReadWords PolicyReadWords(const std::string& errorId) {
  ReadWords words = TeamReadWords(errorId);
  if (const hstring why = PolicyWords(errorId); !why.empty()) words.failed = words.unavailable = why;
  return words;
}

}  // namespace urnw::sidecar::account
