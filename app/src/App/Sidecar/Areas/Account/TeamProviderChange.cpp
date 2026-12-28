// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/TeamProviderChange.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::account {
namespace {

using Change = urnet::SidecarTeamSignInChange;
using kit::hstring;
using pages::Loc;

hstring TitleOf(const Change& change) {
  if (change.act_id == urnet::SidecarTeamSignInRenew) return Loc("team_provider_renew");
  if (change.act_id == urnet::SidecarTeamSignInRemove) {
    return Say("team_provider_remove_title", InSentence(change.issuer));
  }
  if (change.act_id == urnet::SidecarTeamSignInRequire) return Loc("team_provider_require_title");
  if (change.act_id == urnet::SidecarTeamSignInNotRequire) return Loc("team_provider_not_require_title");
  if (change.act_id == urnet::SidecarTeamSignInNewKey) return Loc("team_key_new_title");
  if (change.act_id == urnet::SidecarTeamSignInUseKey) return Loc("team_key_use_title");
  return Loc("team_late_confirm");
}

hstring ActOf(const Change& change) {
  if (change.act_id == urnet::SidecarTeamSignInRenew) return Loc("save");
  if (change.act_id == urnet::SidecarTeamSignInRemove) return Loc("team_provider_remove");
  if (change.act_id == urnet::SidecarTeamSignInRequire) return Loc("team_provider_require");
  if (change.act_id == urnet::SidecarTeamSignInNotRequire) return Loc("continue_txt");
  if (change.act_id == urnet::SidecarTeamSignInNewKey) return Loc("team_key_new");
  if (change.act_id == urnet::SidecarTeamSignInUseKey) return Loc("team_key_use");
  return Loc("team_late_let_in");
}

hstring EffectOf(const Change& change) {
  if (change.act_id == urnet::SidecarTeamSignInRenew) return Loc("team_provider_renew_text");
  if (change.act_id == urnet::SidecarTeamSignInRemove) return Loc("team_provider_remove_effect");
  if (change.act_id == urnet::SidecarTeamSignInRequire) return Loc("team_provider_require_effect");
  if (change.act_id == urnet::SidecarTeamSignInNotRequire) return Loc("team_provider_not_require_effect");
  if (change.act_id == urnet::SidecarTeamSignInNewKey) return Loc("team_key_new_text");
  if (change.act_id == urnet::SidecarTeamSignInUseKey) return Loc("team_key_use_text");
  return Loc("team_late_effect");
}

// What came of one that was done. "" where the switch beside it says so itself.
hstring DoneText(const Change& change) {
  if (change.act_id == urnet::SidecarTeamSignInRenew) return Loc("team_provider_renewed");
  if (change.act_id == urnet::SidecarTeamSignInRemove) return Loc("team_provider_removed");
  if (change.act_id == urnet::SidecarTeamSignInNewKey) return Loc("team_key_new_done");
  if (change.act_id == urnet::SidecarTeamSignInUseKey) return Loc("team_key_use_done");
  if (change.act_id == urnet::SidecarTeamSignInReadmit) {
    return SayCount("team_late_done", change.let_in_count, change.let_in_count);
  }
  return {};
}

// Whose access stays open without the provider, which nothing else ends. Said before the
// yes, and again once it is gone.
void AddProviderEffect(std::vector<kit::Item>& items, const urnet::SidecarTeamProviderEffect& effect) {
  if (0 < effect.open_count) {
    AddSaid(items, "open", Say("team_idp_open", effect.open_count), kit::Tone::Caution);
    kit::Group open;
    for (const auto& person : ValuesOf(effect.open)) {
      open.rows.push_back({.key = "open-" + person.member_id,
                           .title = PersonName(person.email),
                           .whole = true,
                           .supporting = FactsLine({TeamRole(person.role_id), PersonId(person.email, person.member_id)})});
    }
    if (!open.rows.empty()) items.push_back({.key = "open-people", .part = std::move(open)});
    if (effect.has_more_open) items.push_back(NoteItem("open-more", Loc("team_idp_open_more")));
  }
  if (0 < effect.bounded_count) items.push_back(WordsItem("bounded", Say("team_idp_bounded", effect.bounded_count)));
  if (0 < effect.over_count) items.push_back(WordsItem("over", Say("team_idp_over", effect.over_count)));
  if (effect.ends_sync) items.push_back(WordsItem("sync", Loc("team_idp_sync_ends")));
}

}  // namespace

hstring ProviderRefusedText(const Change& change) {
  const std::string& id = change.error_id;
  if (id == urnet::SidecarTeamErrorKeyGone) return Loc("team_key_error_gone");
  if (id == urnet::SidecarTeamErrorKeyWaits) return Loc("team_key_error_waits");
  if (id == urnet::SidecarTeamErrorOwnSignInFirst) return Loc("team_provider_error_own_sign_in");
  if (id == urnet::SidecarTeamErrorProviderGone || id == urnet::SidecarTeamErrorNoProvider) {
    return Loc("team_provider_error_gone");
  }
  if (id == urnet::TeamRepairErrorUsed) return Loc("team_repair_used");
  if (id == urnet::TeamRepairErrorOtherOwner) return Loc("team_repair_other_owner");
  return RefusalText(id, change.error_message);
}

void AddProvider(std::vector<kit::Row>& rows, const urnet::SidecarTeamProviderRow& provider, bool several,
                 bool required, ProviderActs acts) {
  rows.push_back({.key = provider.id,
                  .title = NameText(provider.issuer),
                  .whole = true,
                  .supporting = FactsLine({NameText(provider.client_id),
                                           several && provider.used ? Loc("team_provider_used") : hstring{},
                                           required ? Loc("team_provider_required") : hstring{}})});
  if (acts.renew) {
    rows.push_back({.key = "renew-" + provider.id,
                    .title = Loc("team_provider_renew"),
                    .end = kit::End::Go(),
                    .press = std::move(acts.renew)});
  }
  if (acts.remove) {
    rows.push_back({.key = "remove-" + provider.id,
                    .title = Loc("team_provider_remove"),
                    .end = kit::End::Go(),
                    .press = std::move(acts.remove)});
  }
}

hstring LateFacts(const urnet::SidecarTeamLatePerson& person, const hstring& reason) {
  return FactsLine({TeamRole(person.role_id),
                    0 < person.end_millis ? Say("team_late_ended", InSentence(DayText(person.end_millis))) : hstring{},
                    reason});
}

void ProviderChangeSheet::Show(const kit::FrameworkElement& over, const Change* change) {
  if (!change) {
    sheet_.Close();
    return;
  }
  if (change->state_id == urnet::SidecarTeamStepDone && DoneText(*change).empty()) {
    sheet_.Close();
    acts_.close(change->id);
    return;
  }
  sheet_.Show(over, context_, PartsOf(*change), [this, id = change->id] { acts_.close(id); });
}

SheetParts ProviderChangeSheet::PartsOf(const Change& change) {
  const int64_t id = change.id;
  const bool done = change.state_id == urnet::SidecarTeamStepDone;
  // where the answer was lost it may be done all the same: it isn't sent again
  const bool ended = done || (change.state_id == urnet::SidecarTeamStepFailed &&
                              change.error_id == urnet::SidecarTeamErrorUnknown);
  const bool sending = change.state_id == urnet::SidecarTeamStepSending;
  const bool removes = change.act_id == urnet::SidecarTeamSignInRemove;
  // whose access would stay open isn't known: there is nothing to agree to
  const bool unknown = removes && change.state_id == urnet::SidecarTeamStepFailed && !change.effect;
  kit::Action act;
  if (!ended && !unknown) {
    act = {.label = ActOf(change),
           .run = [this, id] { acts_.confirm(id); },
           .danger = removes,
           .enabled = change.can_send,
           .busy = sending,
           // the names are what is agreed to
           .agrees = removes || change.act_id == urnet::SidecarTeamSignInReadmit};
  }
  SheetParts parts = ActParts(TitleOf(change), std::move(act));
  if (!ended) AddAsked(parts, change, !sending);
  if (done) {
    parts.items.push_back(WordsItem("done", DoneText(change)));
    if (removes && change.effect) AddProviderEffect(parts.items, *change.effect);
  }
  AddSaid(ended ? parts.items : parts.foot, "refused", ProviderRefusedText(change), kit::Tone::Danger);
  return parts;
}

void ProviderChangeSheet::AddAsked(SheetParts& parts, const Change& change, bool enabled) {
  parts.items.push_back(WordsItem("effect", EffectOf(change)));
  // a provider that reads the address may have the old one for that long
  if (change.key_fresh) AddSaid(parts.items, "fresh", Loc("team_key_use_fresh"), kit::Tone::Caution);
  if (change.ends_required) {
    parts.items.push_back(WordsItem("ends-required", Loc("team_provider_remove_ends_required")));
  }
  if (change.effect_unknown) {
    parts.items.push_back(WordsItem("effect-unknown", Loc("team_provider_remove_effect_unknown")));
  }
  if (change.state_id == urnet::SidecarTeamStepChecking) {
    parts.items.push_back({.key = "reading", .part = kit::Read{.skeletonRowCount = 2}});
  }
  if (change.act_id == urnet::SidecarTeamSignInRemove && change.effect) {
    AddProviderEffect(parts.items, *change.effect);
    parts.asked = AskedBy(change, {"state_id", "can_send", "error_id", "error_message"});
  }
  if (change.needs_secret) {
    // the controller let go of a secret that was sent, so it is typed again
    if (change.id != shown_ || (hadSecret_ && !change.has_secret)) ++secretFill_;
    shown_ = change.id;
    hadSecret_ = change.has_secret;
    parts.items.push_back(
        {.key = "secret",
         .part = kit::Field{.label = Loc("team_auth_client_secret"),
                            .fill = secretFill_,
                            .secret = true,
                            .enabled = enabled,
                            .edited = [this, id = change.id](std::string text) {
                              acts_.setSecret(id, std::move(text));
                            }}});
  }
  std::vector<kit::Row> people;
  for (const auto& person : ValuesOf(change.people)) {
    people.push_back({.key = person.member_id,
                      .title = PersonName(person.email),
                      .whole = true,
                      .supporting = LateFacts(person, PersonId(person.email, person.member_id))});
  }
  if (!people.empty()) {
    parts.items.push_back({.key = "people", .part = kit::Group{std::move(people)}});
    parts.asked = AskedBy(change, {"state_id", "can_send", "let_in_count", "error_id", "error_message"});
  }
}

}  // namespace urnw::sidecar::account
