// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/TeamWords.h"

#include <algorithm>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Settings/ApprovalWords.h"
#include "Sidecar/Shell/Words.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;

namespace {

constexpr size_t kShortIdLength = 8;  // as Sessions has it

}  // namespace

hstring TeamRole(const std::string& id) {
  if (id == urnet::SidecarTeamRoleOwner) return Loc("team_people_role_owner");
  if (id == urnet::SidecarTeamRoleAdmin) return Loc("team_people_role_admin");
  if (id == urnet::SidecarTeamRoleNetworkAdmin) return Loc("team_people_role_network_admin");
  if (id == urnet::SidecarTeamRoleItAdmin) return Loc("team_people_role_it_admin");
  if (id == urnet::SidecarTeamRoleBillingAdmin) return Loc("team_people_role_billing_admin");
  if (id == urnet::SidecarTeamRoleAuditor) return Loc("team_people_role_auditor");
  if (id == urnet::SidecarTeamRoleMember) return Loc("team_people_role_member");
  return Loc("team_people_role_unavailable");
}

hstring TeamTier(const std::string& id) {
  if (id == "free") return Loc("free");
  if (id == "pro") return Loc("supporter");
  if (id == "team") return Loc("account_team");
  return {};
}

hstring PersonName(const std::string& email) {
  return email.empty() ? Loc("team_person_no_email") : NameText(email);
}

hstring ShortId(const std::string& id) {
  return id.empty() ? hstring{} : Say("sessions_id", InSentence(id.substr(0, kShortIdLength)));
}

hstring PersonId(const std::string& email, const std::string& id) { return email.empty() ? ShortId(id) : hstring{}; }

hstring AccessChoiceName(const urnet::SidecarTeamAccessChoice& choice) {
  if (choice.kind_id == urnet::SidecarTeamAccessBuiltIn) return TeamRole(choice.role_id);
  if (choice.kind_id == urnet::SidecarTeamAccessDevice && choice.name.empty()) return Loc("approval_field_device");
  return NameText(choice.name);
}

hstring LetInWords(const std::optional<urnet::SidecarDeviceLetIn>& letIn) {
  if (!letIn) return {};
  const std::string& way = letIn->way_id;
  if (way == urnet::SidecarLetInFirst) return Loc("device_let_in_first");
  if (way == urnet::SidecarLetInOwn) return Loc("device_let_in_own");
  if (way == urnet::SidecarLetInPerson) return Say("device_let_in_person", InSentence(letIn->person));
  if (way != urnet::SidecarLetInKey) return {};
  const std::wstring key = letIn->key_name.empty() ? InSentence(Loc("team_key_unnamed")) : InSentence(letIn->key_name);
  return bot::RowLines({Say("device_let_in_key", key, InSentence(letIn->person)),
                        letIn->role.empty() ? hstring{} : Say("device_let_in_role", InSentence(letIn->role)),
                        letIn->key_stands ? Loc("device_let_in_key_stands") : hstring{}});
}

hstring TeamReason(const std::string& id) {
  if (id.empty()) return {};
  if (id == urnet::SidecarTeamNotRole) return Loc("team_reason_role");
  if (id == urnet::SidecarTeamNotUnsigned) return Loc("team_reason_unsigned");
  if (id == urnet::SidecarTeamNotOffline) return Loc("bot_agent_status_offline");
  if (id == urnet::SidecarViewNotBuilt) return Loc("coming_soon");
  // the program behind the app is from before this
  if (id == urnet::SidecarViewUpdateRequired) return Loc("sidecar_update_required");
  // nobody has let the person in yet, so there is no role to change
  if (id == "not_admitted") return Loc("team_role_not_let_in");
  if (id == urnet::SidecarTeamErrorAddressUnconfirmed) return Loc("team_address_unconfirmed");
  return Loc("sidecar_state_unavailable");
}

hstring RefusalText(const std::string& errorId, const std::string& message) {
  if (errorId.empty()) return {};
  // letting in a device takes this computer's own unlock too (owner decision 1489)
  if (!urnet::sidecarUnlockKindOf(errorId).empty()) return settings::NotUnlocked(errorId);
  if (!message.empty()) return NameText(message);
  if (errorId == urnet::SidecarTeamErrorUnknown) return Loc("product_updates_email_outcome_unknown");
  if (errorId == urnet::SidecarTeamErrorChanged) return Loc("team_error_changed");
  if (errorId == urnet::SidecarTeamErrorSignedOut) return Loc("sidecar_state_not_signed_in");
  // nothing was done, and the same press works after a new sign-in
  if (errorId == urnet::SidecarTeamErrorSignInAgain) return Loc("api_error_sign_in_again");
  if (errorId == urnet::SidecarViewUpdateRequired) return Loc("sidecar_update_required");
  return Loc("storage_act_refused");
}

ReadWords TeamReadWords(const std::string& errorId, const hstring& empty) {
  ReadWords words{.empty = std::wstring(empty), .failed = std::wstring(Loc("team_failed"))};
  words.notAllowed = Loc("team_reason_role");
  if (errorId == urnet::SidecarTeamErrorSignedOut) words.unavailable = Loc("sidecar_state_not_signed_in");
  if (errorId == urnet::SidecarViewNotBuilt) words.unavailable = Loc("coming_soon");
  if (errorId == urnet::SidecarViewUpdateRequired) words.unavailable = Loc("sidecar_update_required");
  return words;
}

hstring DaysText(int64_t days) {
  const int64_t count = std::max<int64_t>(0, days);
  return SayCount("days_count", count, count);
}

hstring LetsPersonIn(const std::string& email, const std::string& roleId) {
  return Say("team_waiting_invited_note", InSentence(PersonName(email)), InSentence(TeamRole(roleId)));
}

}  // namespace urnw::sidecar::account
