// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/TeamSigning.h"

#include <algorithm>

#include "PageContext.h"
#include "Sidecar/Areas/Account/TeamChangeWords.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;

namespace {

// Why the person's unlock gave no signature: once more helps, or only another device does.
hstring PresenceWords(const std::string& id) {
  const bool again = id == urnet::SidecarPresenceKeyRefused || id == urnet::SidecarPresenceKeyFailed ||
                     id == urnet::SidecarPresenceKeyLockedOut;
  return again ? Loc("set_up_error_presence") : Loc("other_device_no_key_here");
}

}  // namespace

hstring RightName(const std::string& id) {
  if (id == "read") return Loc("team_right_read");
  if (id == "policy") return Loc("team_right_policy");
  if (id == "devices") return Loc("team_right_devices");
  if (id == "people") return Loc("team_right_people");
  if (id == "keys") return Loc("team_right_keys");
  if (id == "billing") return Loc("team_right_billing");
  return {};
}

hstring RightNames(const std::optional<urnet::StringList>& ids) {
  std::wstring line;
  for (const std::string& id : ValuesOf(ids)) {
    const hstring name = RightName(id);
    // a right's name has commas of its own
    if (!name.empty()) line += (line.empty() ? L"" : L"; ") + std::wstring(name);
  }
  return hstring{line};
}

bool SaysRightIds(const std::optional<urnet::StringList>& ids) {
  const auto& all = ValuesOf(ids);
  return std::none_of(all.begin(), all.end(), [](const std::string& id) { return RightName(id).empty(); });
}

urnet::StringList OnlyIn(const std::optional<urnet::StringList>& ids, const std::optional<urnet::StringList>& others) {
  urnet::StringList only;
  const auto& known = ValuesOf(others);
  for (const std::string& id : ValuesOf(ids)) {
    if (std::find(known.begin(), known.end(), id) == known.end()) only.push_back(id);
  }
  return only;
}

hstring RightReason(const std::string& id) {
  if (id == "not_yours") return Loc("team_right_not_yours");
  if (id == "no_admin") return Loc("team_right_no_admin");
  if (id == "too_few") return Loc("team_right_too_few");
  if (id == "needs_read") return Loc("team_right_needs_read");
  if (id == "no_people") return Loc("team_right_no_people");
  if (id == "no_device") return Loc("team_right_no_device");
  if (id == "off") return Loc("team_right_off");
  if (id == "not_saved") return Loc("team_right_not_saved");
  return TeamReason(id);
}

hstring WhoElse(const std::string& roleId, const std::optional<urnet::SidecarTeamAccessSubjectList>& devices) {
  std::vector<hstring> facts;
  if (!roleId.empty()) facts.push_back(TeamRole(roleId));
  for (const auto& device : ValuesOf(devices)) facts.push_back(SubjectName(device));
  return FactsLine(facts);
}

hstring AddressWords(const std::string& addressId) {
  return addressId.empty() ? hstring{} : Loc("team_address_unconfirmed");
}

hstring MeWords(bool me) { return me ? Loc("team_people_you") : hstring{}; }

hstring SigningRefusal(const std::string& errorId, const std::string& presenceId) {
  if (errorId == "last_owner") return Loc("team_role_change_last_owner");
  if (errorId == "member_first") return Loc("team_role_change_member_first");
  if (errorId == "no_device") return Loc("team_role_change_no_device");
  if (errorId == "not_admitted") return Loc("team_role_not_let_in");
  if (errorId == "too_few_admins") return Loc("team_role_change_too_few");
  if (errorId == "address_unconfirmed") return Loc("team_address_unconfirmed");
  if (errorId == "presence") return PresenceWords(presenceId);
  if (errorId == urnet::SidecarTeamAccessUpgrade) return Loc("sidecar_update_required");
  // offline, or the server doesn't take a team's own roles yet
  if (errorId == "not_yet") return Loc("sidecar_state_unavailable");
  // no answer came: it may be signed
  if (errorId == urnet::SidecarTeamErrorUnknown) return Loc("connections_check");
  return RefusalText(errorId, {});
}

void AddSigned(std::vector<kit::Item>& items, const std::string& signatureId, const hstring& done,
               int64_t endsMillis) {
  const bool waits = signatureId == urnet::SidecarTeamSignatureProposed;
  AddSaid(items, "signed",
          waits                                                ? Loc("team_sign_waits")
          : signatureId == urnet::SidecarTeamSignaturePending ? Loc("team_sign_pending")
                                                               : done,
          kit::Tone::Neutral);
  if (waits && 0 < endsMillis) {
    items.push_back(NoteItem("ends", Say("team_change_ends", std::wstring(DateTimeText(endsMillis)))));
  }
}

void AddSignatures(std::vector<kit::Item>& items, int64_t needed, bool replacesWaiting) {
  if (1 < needed) items.push_back(WordsItem("signatures", Say("team_role_change_signatures", needed)));
  if (replacesWaiting) items.push_back(WordsItem("replaces", Loc("team_role_change_replaces")));
}

}  // namespace urnw::sidecar::account
