// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/TeamChangeWords.h"

#include <string>

#include "PageContext.h"
#include "Sidecar/Areas/Account/TeamRuleWords.h"
#include "Sidecar/Areas/Account/TeamSigning.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Core/TeamChangeKeys.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;
using Change = urnet::SidecarTeamAccessChange;
using Subject = urnet::SidecarTeamAccessSubject;

namespace {

hstring FromTo(const hstring& before, const hstring& after) {
  return Say("team_change_from_to", InSentence(before), InSentence(after));
}

// A member's cloud computer that waits to be let in.
bool IsEnclave(const Change& change) { return change.change_id == urnet::SidecarTeamChangeEnclaveAdmit; }

// The roles, then what tells the person apart from another one with their address.
hstring RoleChangeWords(const urnet::SidecarTeamAccessRoleChange& role) {
  hstring words = FromTo(TeamRole(role.before_role_id), TeamRole(role.after_role_id));
  for (const hstring& line : {WhoElse({}, role.devices), AddressWords(role.address_id)}) {
    if (!line.empty()) words = words + L"\n" + line;
  }
  return words;
}

// The role that a change is about: one of the Team's own, or a built-in one.
hstring RoleOf(const Change& change) {
  if (!change.role_name.empty()) return NameText(change.role_name);
  return change.role_id.empty() ? hstring{} : TeamRole(change.role_id);
}

bool IsFollow(const Change& change) { return change.change_id == urnet::SidecarTeamChangeRoleFollow; }

}  // namespace

hstring SubjectName(const Subject& subject) {
  if (subject.device_id.empty()) return PersonName(subject.email);
  return subject.device_name.empty() ? Loc("approval_field_device") : NameText(subject.device_name);
}

hstring SubjectFacts(const Subject& subject) {
  const bool device = !subject.device_id.empty();
  hstring id;
  if (!device) id = PersonId(subject.email, subject.member_id);
  if (device && subject.device_name.empty()) id = ShortId(subject.device_id);
  return FactsLine({subject.me ? Loc("team_people_you") : hstring{},
                    device && !subject.me ? NameText(subject.email) : hstring{}, id});
}

hstring ChangeTitle(const Change& change) {
  const char* title = TeamChangeTitleKey(change.change_id);
  return Loc(title ? title : "team_change_other");
}

bool SaysChange(const Change& change) {
  if (IsFollow(change) && (RoleOf(change).empty() || (change.follows && change.follow_group.empty()))) return false;
  return TeamChangeTitleKey(change.change_id) != nullptr;
}

hstring SignaturesLine(const Change& change) {
  return Say("team_change_signatures", change.signed_count, change.needed_count);
}

hstring ChangeLine(const Change& change) {
  hstring whom;
  if (change.subject) {
    // the cloud computer has no name: whose it is
    whom = IsEnclave(change) ? PersonName(change.subject->email) : SubjectName(*change.subject);
  } else if (change.roles && change.roles->size() == 1 && change.roles->front().person) {
    // of several people the page names each
    whom = SubjectName(*change.roles->front().person);
  }
  return FactsLine({whom, SignaturesLine(change)});
}

kit::Facts ChangeFacts(const Change& change) {
  kit::Facts facts;
  if (change.subject) {
    const Subject& subject = *change.subject;
    if (IsEnclave(change)) {
      facts.facts.push_back(
          {Loc("approval_field_member"),
           FactsLine({PersonName(subject.email), subject.me ? Loc("team_people_you") : hstring{}, ShortId(subject.device_id)})});
    } else {
      facts.facts.push_back({subject.device_id.empty() ? Loc("approval_field_member") : Loc("approval_field_device"),
                             FactsLine({SubjectName(subject), SubjectFacts(subject)})});
    }
  }
  if (IsEnclave(change) && !change.enclave_key_sha256.empty()) {
    facts.facts.push_back({Loc("team_change_enclave_key"), winrt::to_hstring(change.enclave_key_sha256), true});
  }
  // a role of the Team's own, whose rights change
  if (!change.role_name.empty()) facts.facts.push_back({Loc("team_change_role"), NameText(change.role_name)});
  if (!change.role_id.empty()) facts.facts.push_back({Loc("team_change_role"), TeamRole(change.role_id)});
  if (const hstring tags = Selectors(change.tags); !tags.empty()) {
    facts.facts.push_back({Loc("team_change_tags"), tags});
  }
  if (change.roles) {
    for (const auto& role : *change.roles) {
      facts.facts.push_back({role.person ? FactsLine({SubjectName(*role.person), SubjectFacts(*role.person)})
                                         : Loc("approval_field_member"),
                             RoleChangeWords(role)});
    }
  }
  if (0 < change.needed_after) {
    facts.facts.push_back(
        {Loc("team_change_needed"), FromTo(CountText(change.needed_before), CountText(change.needed_after))});
  }
  return facts;
}

std::vector<hstring> ChangeNotes(const Change& change) {
  std::vector<hstring> notes;
  if (IsFollow(change) && SaysChange(change)) {
    const std::wstring role = InSentence(RoleOf(change));
    notes.push_back(change.follows ? Say("team_change_role_follow_to", role, InSentence(change.follow_group))
                                   : Say("team_change_role_follow_none", role));
  }
  if (IsEnclave(change)) {
    notes.push_back(Loc("team_change_enclave_admit_body"));
    if (0 < change.enclave_ends_millis) {
      notes.push_back(Say("team_change_enclave_until", InSentence(DateTimeText(change.enclave_ends_millis))));
    }
  }
  if (change.needs_owner) notes.push_back(Loc("team_sign_owner_needed"));
  if (change.change_id == urnet::SidecarTeamChangeRecoveryCode) {
    // whose it is stands above; the code itself is on no page
    notes.push_back(
        Loc(change.replaces ? "team_change_recovery_code_replaces" : "team_change_recovery_code_first"));
    if (change.compromised) notes.push_back(Loc("team_change_recovery_code_compromised"));
    notes.push_back(Loc("team_change_recovery_code_body"));
  } else if (change.compromised) {
    notes.push_back(Loc("team_change_compromised"));
  }
  // an Owner's own recovery is one that no admin can stop
  if (change.recovery_wait) {
    notes.push_back(Loc(change.recovery_owner ? "team_change_recovery_wait_owner" : "team_change_recovery_wait"));
  }
  return notes;
}

hstring ChangeEnds(const Change& change) {
  if (change.ends_millis <= 0) return {};
  return Say("team_change_ends", InSentence(DateTimeText(change.ends_millis)));
}

kit::Group SignerRows(const Change& change) {
  kit::Group group;
  if (!change.signers) return group;
  for (const Subject& signer : *change.signers) {
    // the person is who signed, and the device says where
    const bool deviceAlone = signer.email.empty() && !signer.device_id.empty();
    group.rows.push_back(
        {.key = "signer-" + std::to_string(group.rows.size()),
         .title = deviceAlone ? SubjectName(signer) : PersonName(signer.email),
         .whole = true,
         .supporting = FactsLine({signer.me ? Loc("team_people_you") : hstring{},
                                  deviceAlone ? hstring{} : NameText(signer.device_name),
                                  signer.recovery ? Loc("team_change_recovery") : hstring{}})});
  }
  return group;
}

hstring ChangeReason(const Change& change) {
  if (change.reason_id == urnet::SidecarTeamChangeSigned) return Loc("team_change_signed");
  if (change.reason_id == urnet::SidecarTeamChangeNotCounted) return Loc("team_change_not_counted");
  if (change.reason_id == urnet::SidecarTeamChangeNotShown) return Loc("team_change_not_shown");
  if (change.reason_id == "superseded") return Loc("team_sign_superseded");
  if (change.reason_id == "all_admins") return Loc("team_sign_all_admins");
  if (change.reason_id == "on_approvals") return Loc("team_sign_on_approvals");
  // somebody who would gain by it has none in the team yet
  if (change.reason_id == "no_device") return Loc("team_right_no_device");
  // before this person can
  if (change.reason_id == "owner_first") return Loc("team_sign_owner_needed");
  // their signature may be there: the change says so once it is opened anew
  if (change.reason_id == urnet::SidecarTeamChangeNoAnswer) return Loc("team_sign_no_answer");
  return TeamReason(change.reason_id);
}

}  // namespace urnw::sidecar::account
