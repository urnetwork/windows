// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/TeamSignInKeys.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamProviderChange.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using kit::hstring;
using pages::Loc;

hstring KeyWords(const urnet::SidecarTeamSignInKey& key) {
  if (key.state_id == urnet::SidecarTeamKeyUsed) return Loc("team_key_in_use");
  if (key.state_id == urnet::SidecarTeamKeyNext) return Loc("team_key_next");
  return Say("team_key_past", InSentence(DateTimeText(key.end_millis)));
}

}  // namespace

bool AsksForKey(const urnet::SidecarTeamSignInChange& change) {
  return change.act_id == urnet::SidecarTeamSignInNewKey || change.act_id == urnet::SidecarTeamSignInUseKey;
}

void AddSignInKeys(std::vector<kit::Item>& items, const urnet::SidecarTeamSignInKeys& keys,
                   const urnet::SidecarTeamSignInChange* change, const SignInKeyActs& acts) {
  const auto& rows = ValuesOf(keys.keys);
  items.push_back({.key = "keys-title", .part = kit::SectionTitle{Loc("team_key_title")}});
  if (rows.empty()) items.push_back(NoteItem("keys-none", Loc("team_key_none")));
  if (!keys.url.empty()) {
    items.push_back({.key = "keys-url",
                     .part = kit::Group{{CopyRow("keys-url", Loc("team_key_address"), NameText(keys.url),
                                                 [copy = acts.copy, url = keys.url] { copy(url); })}}});
    items.push_back(NoteItem("keys-url-note", Loc("team_key_address_text")));
  }
  const bool changes = keys.reason_id.empty();
  kit::Group group;
  for (const auto& key : rows) {
    std::vector<kit::Action> can{{.label = Loc("team_key_copy"), .run = [copy = acts.copy, pem = key.pem] { copy(pem); }}};
    if (changes && key.can_use) {
      can.push_back({.label = Loc("team_key_use"), .run = [use = acts.openUse, id = key.id] { use(id); }});
    }
    kit::Row row{.key = "sign-in-key-" + key.id,
                 .title = KeyWords(key),
                 .whole = true,
                 .supporting = Say("team_key_made", InSentence(DayText(key.made_millis)))};
    row.end = can.size() == 1 ? kit::End::Act(std::move(can.front())) : kit::End::Menu(std::move(can));
    group.rows.push_back(std::move(row));
  }
  if (!group.rows.empty()) items.push_back({.key = "keys", .part = std::move(group)});
  if (!changes) {
    items.push_back(NoteItem("keys-why", TeamReason(keys.reason_id)));
  } else if (keys.can_make || keys.making) {
    items.push_back({.key = "keys-make",
                     .part = kit::Actions{.actions = {{.label = Loc("team_key_make"),
                                                       .run = acts.make,
                                                       .busy = keys.making}}}});
  } else if (keys.can_new) {
    items.push_back({.key = "keys-new",
                     .part = kit::Actions{.actions = {{.label = Loc("team_key_new"), .run = acts.openNew}}}});
  }
  // the first key is made at once, so what went wrong is said here
  if (change && change->act_id == urnet::SidecarTeamSignInMakeKey &&
      change->state_id == urnet::SidecarTeamStepFailed) {
    items.push_back(MessageItem("keys-failed", ProviderRefusedText(*change),
                                kit::Action{.label = Loc("close"), .run = [close = acts.close, id = change->id] {
                                              close(id);
                                            }}));
  }
}

}  // namespace urnw::sidecar::account
