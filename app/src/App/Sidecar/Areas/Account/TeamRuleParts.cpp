// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/TeamRuleParts.h"

#include "PageContext.h"
#include "Sidecar/Areas/Account/TeamChangeWords.h"
#include "Sidecar/Areas/Account/TeamRuleWords.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Core/LeftToRight.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;
using Part = urnet::SidecarTeamRulePart;

namespace {

hstring Joined(const std::vector<hstring>& names) {
  std::wstring line;
  for (const hstring& name : names) line += (line.empty() ? L"" : L", ") + std::wstring(name);
  return hstring{line};
}

// A group that the policy has by itself (DESIGN §8.4), "" for one that this app doesn't
// know.
hstring EveryoneWords(const std::string& name) {
  if (name == "member") return Loc("team_rule_everyone");
  if (name == "admin") return Loc("team_rule_admins");
  if (name == "auditor") return Loc("team_rule_auditors");
  if (name == "self") return Loc("team_rule_own");
  if (name == "dst-owner") return Loc("team_rule_owner");
  if (name == "sponsor") return Loc("team_rule_sponsor");
  if (name == "sidecar") return Loc("team_rule_let_in");
  if (name == "tagged") return Loc("team_rule_tagged");
  if (name == "untagged") return Loc("team_rule_untagged");
  if (name == "ephemeral") return Loc("team_rule_temporary");
  if (name == "internet") return Loc("team_rule_internet");
  if (name == "public") return Loc("team_rule_public");
  // also a device that nobody let in, which has to be seen before it is chosen
  if (name == "network") return Loc("team_rule_network");
  return {};
}

hstring NameOrText(const Part& part) { return PolicyText(part.name.empty() ? part.text : part.name); }

}  // namespace

hstring PolicyText(const std::string& text) { return hstring{LeftToRightText(std::wstring(NameText(text)))}; }

hstring PartName(const Part& part) {
  if (part.kind_id == urnet::SidecarTeamRulePartAll) return Loc("team_scope_all");
  if (part.kind_id == urnet::SidecarTeamRulePartEveryone) {
    const hstring words = EveryoneWords(part.name);
    return words.empty() ? PolicyText(part.text) : words;
  }
  if (part.kind_id == urnet::SidecarTeamAccessDevice && part.name.empty()) return Loc("approval_field_device");
  if (part.kind_id == urnet::SidecarTeamRulePartOther) return PolicyText(part.text);
  return NameOrText(part);
}

hstring PartFacts(const Part& part) {
  const std::string& kind = part.kind_id;
  hstring what;
  if (kind == urnet::SidecarTeamAccessGroup) what = Loc("approval_field_group");
  if (kind == urnet::SidecarTeamAccessTag) what = Loc("team_role_tag");
  if (kind == urnet::SidecarTeamRulePartNetwork) what = Loc("network");
  // whose it is, or its own text where nobody's is known
  if (kind == urnet::SidecarTeamAccessDevice) what = PolicyText(part.email.empty() ? part.text : part.email);
  hstring gone;
  if (part.gone) {
    gone = kind == urnet::SidecarTeamRulePartPerson ? Loc("team_rule_person_gone") : Loc("team_role_gone");
  }
  return FactsLine({what, gone});
}

hstring PartNames(const std::optional<urnet::SidecarTeamRulePartList>& parts) {
  std::vector<hstring> names;
  for (const Part& part : ValuesOf(parts)) names.push_back(PartName(part));
  return Joined(names);
}

hstring WayName(const std::string& id) {
  if (id == "dial") return Loc("team_rule_way_dial");
  if (id == "listen") return Loc("team_rule_way_listen");
  if (id == "route") return Loc("team_rule_way_route");
  if (id == "publish") return Loc("team_rule_way_publish");
  if (id == "read") return Loc("team_rule_way_read");
  if (id == "write") return Loc("team_rule_way_write");
  if (id == "admin") return Loc("team_rule_way_admin");
  if (id == "deposit") return Loc("team_rule_way_deposit");
  if (id == "send") return Loc("team_rule_way_send");
  if (id == "infer") return Loc("team_rule_way_infer");
  if (id == "create") return Loc("team_rule_way_create");
  if (id == "buy") return Loc("team_rule_way_buy");
  if (id == "query") return Loc("team_rule_way_query");
  if (id == "ssh") return Loc("team_rule_way_ssh");
  if (id == "attach") return Loc("team_rule_way_attach");
  return PolicyText(id);
}

hstring WayNames(const std::optional<urnet::StringList>& ids) {
  std::vector<hstring> names;
  for (const std::string& id : ValuesOf(ids)) names.push_back(WayName(id));
  return Joined(names);
}

hstring WayNames(const std::optional<urnet::SidecarTeamRuleWayList>& ways) {
  std::vector<hstring> names;
  for (const urnet::SidecarTeamRuleWay& way : ValuesOf(ways)) {
    if (way.on) names.push_back(WayName(way.way_id));
  }
  return Joined(names);
}

hstring MarkWords(const std::string& markId) {
  if (markId == urnet::SidecarTeamRulesMarkAdded) return Loc("team_rule_added");
  if (markId == urnet::SidecarTeamRulesMarkChanged) return Loc("team_rule_changed");
  if (markId == urnet::SidecarTeamRulesMarkRemoved) return Loc("team_rule_removed");
  if (markId == urnet::SidecarTeamRulesMarkMoved) return Loc("team_rule_moved");
  if (markId == urnet::SidecarTeamRulesMarkConflict) return Loc("team_rule_conflict");
  return {};
}

hstring ProblemWords(const urnet::SidecarTeamRuleProblem& problem) {
  const std::string& id = problem.reason_id;
  const std::wstring value{PolicyText(problem.value)};
  if (id == urnet::SidecarTeamRuleProblemText) return Say("team_rule_bad_text", value);
  if (id == urnet::SidecarTeamRuleProblemPlace) return Say("team_rule_bad_place", value);
  if (id == urnet::SidecarTeamRuleProblemEmpty) return Loc("team_rule_bad_empty");
  if (id == urnet::SidecarTeamRuleProblemRule) return Loc("team_rule_bad_rule");
  if (id == urnet::SidecarTeamRuleProblemPerson) return Say("team_rule_bad_person", value);
  if (id == urnet::SidecarTeamRuleProblemGroup) return Say("team_rule_bad_group", value);
  if (id == urnet::SidecarTeamRuleProblemTag) return Say("team_rule_bad_tag", value);
  if (id == urnet::SidecarTeamRuleProblemNetwork) return Say("team_rule_bad_network", value);
  if (id == urnet::SidecarTeamRuleProblemRepo) return Say("team_rule_bad_repo", value);
  if (id == urnet::SidecarTeamRuleProblemPorts) return Loc("team_rule_bad_ports");
  if (id == urnet::SidecarTeamRuleProblemVia) return Loc("team_rule_bad_via");
  if (id == urnet::SidecarTeamRuleProblemApprovers) return Loc("team_rule_bad_approvers");
  if (id == urnet::SidecarTeamRuleProblemTooLong) return Loc("team_rule_bad_too_long");
  if (id == urnet::SidecarTeamRuleProblemLimit) return Loc("team_rule_bad_limit");
  if (id == urnet::SidecarTeamRuleProblemDirectory) return Loc("team_rule_bad_directory");
  if (id == urnet::SidecarTeamRuleProblemRole) return Loc("team_rule_bad_role");
  if (id == urnet::SidecarTeamRuleProblemName) return Loc("team_own_role_name_bad");
  if (id == urnet::SidecarTeamRuleProblemRoleRights) return Loc("team_own_role_has_rights");
  if (id == "address_unconfirmed") return Loc("team_address_unconfirmed");
  return Loc("team_rule_bad_other");
}

hstring SubjectNames(const std::optional<urnet::SidecarTeamAccessSubjectList>& subjects, int64_t count) {
  std::vector<hstring> names;
  for (const auto& subject : ValuesOf(subjects)) names.push_back(SubjectName(subject));
  const hstring line = Joined(names);
  const int64_t more = count - static_cast<int64_t>(names.size());
  return names.empty() || more <= 0 ? line : Say("team_rules_and_more", std::wstring(line), more);
}

// what a person asks for needs nobody else's yes
constexpr const char* kEffectApproveOwn = "approve_own";

bool SaysEffect(const urnet::SidecarTeamRulesEffect& effect) {
  for (const char* kind :
       {urnet::SidecarTeamRulesEffectReach, urnet::SidecarTeamRulesEffectRoute, urnet::SidecarTeamRulesEffectOwn,
        urnet::SidecarTeamRulesEffectOwnRoute, urnet::SidecarTeamRulesEffectAsk, urnet::SidecarTeamRulesEffectApprove,
        kEffectApproveOwn, urnet::SidecarTeamRulesEffectTag, urnet::SidecarTeamRulesEffectResource}) {
    if (effect.kind_id == kind) return true;
  }
  return false;
}

hstring EffectWords(const urnet::SidecarTeamRulesEffect& effect) {
  const std::string& kind = effect.kind_id;
  const std::wstring to{SubjectNames(effect.to, effect.to_count)};
  const std::wstring what{effect.what ? PartName(*effect.what) : hstring{}};
  const std::wstring ways{WayNames(effect.ways)};
  hstring words;
  if (kind == urnet::SidecarTeamRulesEffectReach) {
    words = Say("team_rules_effect_reach", to.empty() ? what : to);
  } else if (kind == urnet::SidecarTeamRulesEffectRoute) {
    words = Say("team_rules_effect_route", to.empty() ? what : to);
  } else if (kind == urnet::SidecarTeamRulesEffectOwn) {
    words = Loc("team_rules_effect_own");
  } else if (kind == urnet::SidecarTeamRulesEffectOwnRoute) {
    words = Loc("team_rules_effect_own_route");
  } else if (kind == urnet::SidecarTeamRulesEffectAsk) {
    words = Say("team_rules_effect_ask", what, ways);
  } else if (kind == urnet::SidecarTeamRulesEffectApprove) {
    words = Say("team_rules_effect_approve", what, ways);
  } else if (kind == kEffectApproveOwn) {
    words = Say("team_rules_effect_approve_own", what, ways);
  } else if (kind == urnet::SidecarTeamRulesEffectTag) {
    words = Say("team_rules_effect_tag", what);
  } else if (kind == urnet::SidecarTeamRulesEffectResource) {
    words = Say("team_rules_effect_resource", what, ways);
  } else {
    // one of a newer sdk: what it is about, as it is (SaysEffect)
    words = hstring{what};
  }
  const hstring ports = Selectors(effect.ports);
  return FactsLine({words, ports.empty() ? hstring{} : Say("team_rules_ports", std::wstring(ports))});
}

hstring WarningWords(const urnet::SidecarTeamRulesWarning& warning) {
  const std::string& id = warning.warning_id;
  const hstring subjects = SubjectNames(warning.subjects, warning.subject_count);
  const std::wstring who{subjects.empty() ? PartNames(warning.parts) : subjects};
  if (id == urnet::SidecarTeamRulesWarnYou) return Loc("team_rules_warn_you");
  if (id == urnet::SidecarTeamRulesWarnAdmins) return Say("team_rules_warn_admins", who);
  if (id == urnet::SidecarTeamRulesWarnNobody) return Loc("team_rules_warn_nobody");
  if (id == urnet::SidecarTeamRulesWarnOwn) return Say("team_rules_warn_own", who);
  if (id == urnet::SidecarTeamRulesWarnOutside) return Say("team_rules_warn_outside", who);
  if (id == urnet::SidecarTeamRulesWarnEveryone) return Loc("team_rules_warn_everyone");
  if (id == urnet::SidecarTeamRulesWarnApprover) return Say("team_rules_warn_approver", who);
  if (id == urnet::SidecarTeamRulesWarnFollows) {
    return Say("team_rules_warn_follows_group", std::wstring{subjects}, std::wstring{PartNames(warning.parts)});
  }
  return {};
}

}  // namespace urnw::sidecar::account
