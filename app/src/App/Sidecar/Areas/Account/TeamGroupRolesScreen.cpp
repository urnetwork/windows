// "Groups and roles": a role follows a group at the Team's sign-in provider. Who joins the
// group gets the role once an admin confirms them, and who leaves it loses it. Nothing here
// is changed without the person's press in the sheet that says what it does.
//
// The names of groups and people are the provider's: text, never the app's own words.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/InboxKeys.h"
#include "Sidecar/Areas/Account/TeamGroupWords.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamReview.h"
#include "Sidecar/Areas/Account/TeamSigning.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/RowList.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamGroupRolesViewController;
using Snapshot = urnet::SidecarTeamGroupRolesSnapshot;
using ProviderGroup = urnet::SidecarTeamProviderGroup;
using Person = urnet::SidecarTeamGroupPerson;
using Change = urnet::SidecarTeamGroupRolesChange;
using kit::hstring;
using pages::Loc;

hstring RoleOf(const std::optional<urnet::SidecarTeamAccessChoice>& role) {
  return role ? AccessChoiceName(*role) : hstring{};
}

hstring GroupCaution(const ProviderGroup& group) {
  if (group.gone) return Loc("team_groups_gone");
  return group.unsigned_ ? Loc("team_groups_unsigned") : hstring{};
}

hstring PeopleText(int64_t count) { return SayCount("team_groups_people", count, count); }

hstring ChangeTitle(const Change& change) {
  if (change.act_id == urnet::SidecarTeamGroupFollow) {
    return Say("team_groups_follow_title", InSentence(RoleOf(change.role)), InSentence(change.group));
  }
  if (change.act_id == urnet::SidecarTeamGroupUnfollow) {
    return Say("team_groups_unfollow_title", InSentence(RoleOf(change.role)), InSentence(change.group));
  }
  return Loc(change.act_id == urnet::SidecarTeamGroupGive ? "team_groups_give_title" : "team_groups_take_title");
}

class TeamGroupRolesScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TeamGroupRolesScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("team_groups_title")),
        list_(Loc("team_groups_title"), Loc("team_failed"),
              {.row = [this](const ProviderGroup& group) { return RowOf(group); }},
              {.loadOlder = [this] { Act([](const Controller& c) { c.loadOlder(); }); }}) {
    SetBody(list_.root());
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openTeamGroupRolesViewController(api);
    });
  }

 protected:
  void Mark(const std::string& rowKey) override { list_.Mark(rowKey); }

  void Draw(const Snapshot* snapshot) override {
    if (snapshot) list_.Show(snapshot->list, snapshot->groups);
    list_.ShowHead(Head(snapshot));
    ShowGroup(snapshot);
    ShowChange(snapshot && snapshot->change ? &*snapshot->change : nullptr);
  }

 private:
  std::vector<kit::Item> Head(const Snapshot* snapshot) {
    std::vector<kit::Item> items;
    items.push_back(ReadItem(snapshot, TeamReadWords(snapshot ? snapshot->read : std::nullopt)));
    if (!snapshot || !HasContent(*snapshot)) return items;
    if (!snapshot->connected) {
      items.push_back(MessageItem("none", Loc("team_groups_none"),
                                  kit::Action{.label = Loc("team_provider_connect"),
                                              .run = [this] { context().open({kTeamSignIn, ""}); }}));
      return items;
    }
    if (snapshot->sign_ins_only) items.push_back(NoteItem("sign-ins-only", Loc("team_groups_sign_ins_only")));
    if (const hstring why = TeamReason(snapshot->change_reason_id); !why.empty()) {
      items.push_back(NoteItem("why", why));
    }
    AddWaiting(items, *snapshot);
    AddLeaving(items, *snapshot);
    if (list_.count() == 0 && snapshot->query.empty()) {
      items.push_back(MessageItem("empty", Loc("team_groups_empty")));
      return items;
    }
    items.push_back({.key = "search",
                     .part = kit::Search{.name = Loc("team_groups_search"),
                                         .query = winrt::to_hstring(snapshot->query),
                                         .changed = [this](std::string words) {
                                           Act([words = std::move(words)](const Controller& c) { c.setQuery(words); });
                                         }}});
    if (list_.count() == 0) items.push_back(MessageItem("no-match", Loc("bot_agents_no_match")));
    return items;
  }

  // Who joined a group whose role they don't have: an admin looks at the names, then says yes.
  void AddWaiting(std::vector<kit::Item>& items, const Snapshot& now) {
    const auto& waiting = ValuesOf(now.waiting);
    if (waiting.empty()) return;
    const bool can = now.change_reason_id.empty();
    items.push_back({.key = "waiting-title", .part = kit::SectionTitle{Loc("team_groups_waiting")}});
    items.push_back(NoteItem("waiting-text", Loc("team_groups_waiting_text")));
    std::vector<kit::Row> rows;
    int64_t open = 0;
    for (const Person& person : waiting) {
      kit::Row row{.key = "waiting-" + person.key,
                   .title = PersonName(person.email),
                   .whole = true,
                   .supporting = FactsLine({RoleOf(person.role), NameText(person.group), GroupPersonNote(person)})};
      if (can && person.reason_id.empty()) {
        ++open;
        row.end = kit::End::Switch(person.chosen, [this, key = person.key](bool on) {
          Act([key, on](const Controller& c) { c.choosePerson(key, on); });
        });
      }
      rows.push_back(std::move(row));
    }
    if (1 < open) {
      rows.insert(rows.begin(), {.key = "waiting-all",
                                 .title = Loc("burner_all"),
                                 .end = kit::End::Switch(now.chosen_count == open, [this](bool on) {
                                   Act([on](const Controller& c) { c.chooseAll(on); });
                                 })});
    }
    items.push_back({.key = "waiting", .part = kit::Group{std::move(rows)}});
    if (now.has_more) items.push_back(NoteItem("waiting-more", Loc("team_late_more")));
    if (0 < open) {
      items.push_back({.key = "give",
                       .part = kit::Actions{.actions = {{.label = SayCount("team_groups_give", now.chosen_count,
                                                                           now.chosen_count),
                                                         .run = [this] { Act([](const Controller& c) { c.openGive(); }); },
                                                         .enabled = 0 < now.chosen_count}}}});
    }
  }

  void AddLeaving(std::vector<kit::Item>& items, const Snapshot& now) {
    const auto& leaving = ValuesOf(now.leaving);
    if (leaving.empty()) return;
    items.push_back({.key = "leaving-title", .part = kit::SectionTitle{Loc("team_groups_leaving")}});
    items.push_back(NoteItem("leaving-text", Loc("team_groups_leaving_text")));
    std::vector<kit::Row> rows;
    for (const Person& person : leaving) {
      kit::Row row{.key = "leaving-" + person.key,
                   .title = PersonName(person.email),
                   .whole = true,
                   .supporting = FactsLine({RoleOf(person.role), NameText(person.group), GroupPersonNote(person)})};
      if (person.can_take) {
        row.end = kit::End::Act({.label = Loc("team_groups_take"),
                                 .run = [this, key = person.key] {
                                   Act([key](const Controller& c) { c.openTake(key); });
                                 },
                                 .danger = true});
      }
      rows.push_back(std::move(row));
    }
    items.push_back({.key = "leaving", .part = kit::Group{std::move(rows)}});
  }

  kit::Row RowOf(const ProviderGroup& group) {
    const hstring caution = GroupCaution(group);
    return {.key = group.key,
            .title = NameText(group.name),
            .supporting = FactsLine({PeopleText(group.person_count),
                                     group.role ? RoleOf(group.role) : Loc("team_groups_no_role"), caution}),
            .supportingTone = caution.empty() ? kit::Tone::Neutral : kit::Tone::Caution,
            .end = kit::End::Go(),
            .press = [this, key = group.key] { Act([key](const Controller& c) { c.openGroup(key); }); }};
  }

  // One group: its people, and the role that follows it.
  void ShowGroup(const Snapshot* snapshot) {
    if (!snapshot || !snapshot->group) {
      CloseInner();
      return;
    }
    const ProviderGroup& group = *snapshot->group;
    OpenInner(group.key, NameText(group.name), [this] { Act([](const Controller& c) { c.closeGroup(); }); });
    std::vector<kit::Item> items;
    items.push_back({.key = "people",
                     .part = kit::Words{group.outside_count == 0
                                            ? PeopleText(group.person_count)
                                            : FactsLine({PeopleText(group.person_count),
                                                         SayCount("team_groups_outside", group.outside_count,
                                                                  group.outside_count)})}});
    AddSaid(items, "caution", GroupCaution(group), kit::Tone::Caution);
    items.push_back({.key = "roles-title", .part = kit::SectionTitle{Loc("team_change_role")}});
    const bool can = snapshot->change_reason_id.empty();
    const std::string chosen = group.role ? group.role->key : std::string();
    kit::Group roles;
    const auto add = [&](const std::string& key, const hstring& title) {
      roles.rows.push_back({.key = "role-" + key,
                            .title = title,
                            .end = kit::End::Choice(key == chosen),
                            .enabled = can,
                            .press = [this, key] { Act([key](const Controller& c) { c.chooseRole(key); }); }});
    };
    add({}, Loc("none"));
    for (const auto& role : ValuesOf(snapshot->roles)) add(role.key, AccessChoiceName(role));
    items.push_back({.key = "roles", .part = std::move(roles)});
    items.push_back(NoteItem("never-owner", Loc("team_groups_never_owner")));
    if (!can) items.push_back(NoteItem("roles-why", TeamReason(snapshot->change_reason_id)));
    ShowInner(std::move(items));
  }

  // ---- the sheet of a change ----

  void ShowChange(const Change* change) {
    if (!change) {
      sheet_.Close();
      return;
    }
    const int64_t id = change->id;
    const bool done = change->state_id == urnet::SidecarTeamStepDone;
    if (done && !change->waits && !change->pending) {
      // the page shows what is so now
      sheet_.Close();
      Act([id](const Controller& c) { c.closeChange(id); });
      return;
    }
    // where the answer was lost it may be done all the same: it isn't sent again
    const bool ended = done || (change->state_id == urnet::SidecarTeamStepFailed &&
                                change->error_id == urnet::SidecarTeamErrorUnknown);
    kit::Action act;
    if (!ended) {
      act = {.label = ActLabel(*change),
             .run = [this, id] { Act([id](const Controller& c) { c.confirmChange(id); }); },
             .danger = change->act_id == urnet::SidecarTeamGroupTake,
             .enabled = change->can_send && SaysWarnings(change->warnings) && SaysAddresses(change->addresses),
             .busy = change->state_id == urnet::SidecarTeamStepSending,
             // who gets or loses what is agreed to
             .agrees = true};
    }
    SheetParts parts = ActParts(ChangeTitle(*change), std::move(act));
    parts.asked = AskedBy(*change, {"state_id", "can_send", "waits", "pending", "understood", "loses_keys", "error_id",
                                    "error_message", "presence_id"});
    if (done) {
      if (change->pending) parts.items.push_back(WordsItem("pending", Loc("team_sign_pending")));
      if (change->waits) parts.items.push_back(WordsItem("waits", Loc("team_groups_waits")));
    } else {
      AddEffect(parts.items, *change);
      AddAddresses(parts.items, change->addresses);
      AddInboxKeysLosses(parts.items, change->inbox_keys, Loc("team_loses_title"));
      if (change->asks_lose_keys) {
        parts.items.push_back(LoseKeysItem(Loc("team_role_change_anyway"), change->loses_keys,
                                           change->state_id != urnet::SidecarTeamStepSending,
                                           [this, id](bool on) {
                                             Act([id, on](const Controller& c) { c.setChangeLosesKeys(id, on); });
                                           }));
      }
      AddWarnings(parts.items, change->warnings,
                  {.needed = change->needs_understood,
                   .is = change->understood,
                   .enabled = change->state_id != urnet::SidecarTeamStepSending,
                   .set = [this, id](bool on) { Act([id, on](const Controller& c) { c.setChangeUnderstood(id, on); }); }});
    }
    AddSaid(ended ? parts.items : parts.foot, "refused", Refusal(*change),
            kit::Tone::Danger);
    sheet_.Show(root(), context(), std::move(parts),
                [this, id] { Act([id](const Controller& c) { c.closeChange(id); }); });
  }

  static hstring Refusal(const Change& change) {
    if (change.error_id == urnet::SidecarTeamGroupErrorPolicy) return Loc("team_groups_error_policy");
    return change.error_message.empty() ? SigningRefusal(change.error_id, change.presence_id)
                                        : RefusalText(change.error_id, change.error_message);
  }

  static hstring ActLabel(const Change& change) {
    if (change.act_id == urnet::SidecarTeamGroupTake) return Loc("team_groups_take");
    if (change.act_id != urnet::SidecarTeamGroupGive) return Loc("continue_txt");
    const int64_t count = static_cast<int64_t>(ValuesOf(change.people).size());
    return SayCount("team_groups_give", count, count);
  }

  static void AddEffect(std::vector<kit::Item>& items, const Change& change) {
    if (change.act_id == urnet::SidecarTeamGroupFollow) {
      items.push_back(WordsItem("effect", Loc("team_groups_follow_effect")));
      if (change.manages) items.push_back(WordsItem("manages", Loc("team_groups_follow_manages")));
      AddGroupLosses(items, change.losing, change.by_sign_in);
      if (0 < change.lack_count) {
        items.push_back(WordsItem("lack", SayCount("team_groups_follow_lack", change.lack_count, change.lack_count)));
      }
      if (0 < change.beside_count) {
        items.push_back(
            WordsItem("beside", SayCount("team_groups_follow_beside", change.beside_count, change.beside_count)));
      }
    } else if (change.act_id == urnet::SidecarTeamGroupUnfollow) {
      items.push_back(WordsItem("effect", Loc("team_groups_unfollow_effect")));
    } else if (change.act_id == urnet::SidecarTeamGroupTake) {
      items.push_back(WordsItem("effect", Loc("team_groups_take_effect")));
    }
    // whole, however many they are
    std::vector<kit::Row> people;
    for (const Person& person : ValuesOf(change.people)) {
      people.push_back({.key = person.key,
                        .title = PersonName(person.email),
                        .whole = true,
                        .supporting = FactsLine({RoleOf(person.role), NameText(person.group)})});
    }
    if (!people.empty()) items.push_back({.key = "people", .part = kit::Group{std::move(people)}});
    if (1 < change.needed_count) {
      items.push_back(
          WordsItem("signatures", SayCount("team_groups_signatures", change.needed_count, change.needed_count)));
    }
  }

  RowList<ProviderGroup> list_;
  // last, so it closes while what it draws still stands
  SheetSlot sheet_;
};

// ---- to look at with no account ------------------------------------------------

urnet::SidecarTeamAccessChoice SampleBuilt(const char* id, const char* name) {
  urnet::SidecarTeamAccessChoice role;
  role.key = id;
  role.kind_id = urnet::SidecarTeamAccessGroup;
  role.name = name;
  return role;
}

Person SampleMember(const char* id, const char* email, const char* reason = "") {
  Person person;
  person.key = id;
  person.email = email;
  person.group = "Design";
  person.role = SampleBuilt("group:design", "Design");
  person.reason_id = reason;
  return person;
}

Snapshot Sample(bool connected) {
  Snapshot now;
  now.read = SampleRead("content");
  now.connected = connected;
  if (!connected) return now;
  ProviderGroup design;
  design.key = "1";
  design.name = "Design";
  design.person_count = 12;
  design.outside_count = 3;
  design.role = SampleBuilt("group:design", "Design");
  ProviderGroup left = design;
  left.key = "2";
  left.name = "Contractors of the office in the north";
  left.role.reset();
  left.gone = true;
  SampleRows(now.list, now.groups, urnet::SidecarTeamProviderGroupList{design, left});
  now.roles = urnet::SidecarTeamAccessChoiceList{SampleBuilt("group:design", "Design"), SampleBuilt("group:ops", "Ops")};
  Person ada = SampleMember("1", "ada@northwind.example");
  ada.chosen = true;
  now.waiting = urnet::SidecarTeamGroupPersonList{
      ada, SampleMember("2", "tomas@northwind.example"),
      SampleMember("3", "mei.lin@northwind.example", urnet::SidecarTeamGroupNoDevice)};
  now.chosen_count = 1;
  Person gone = SampleMember("4", "jo@northwind.example", urnet::SidecarTeamGroupSignatures);
  gone.can_take = true;
  now.leaving = urnet::SidecarTeamGroupPersonList{gone};
  return now;
}

Snapshot SampleChange(const char* act) {
  Snapshot now = Sample(true);
  Change change;
  change.id = 1;
  change.act_id = act;
  change.state_id = urnet::SidecarTeamStepConfirm;
  change.group = "Design";
  change.role = SampleBuilt("group:design", "Design");
  change.manages = true;
  change.lack_count = 4;
  change.beside_count = 2;
  change.needed_count = 2;
  change.can_send = true;
  if (change.act_id == urnet::SidecarTeamGroupGive) change.people = now.waiting;
  if (change.act_id == urnet::SidecarTeamGroupTake) {
    change.people = now.leaving;
    urnet::SidecarInboxKeysLoss lost;
    lost.kind_id = urnet::SidecarInboxKindAdmin;
    lost.keys_id = urnet::SidecarInboxKeysNobody;
    change.inbox_keys = urnet::SidecarInboxKeysLossList{lost};
    change.asks_lose_keys = true;
    change.can_send = false;
  }
  if (change.act_id == urnet::SidecarTeamGroupFollow) {
    change.losing = now.leaving;
    change.losing->front().keys_until_millis = 1'798'000'000'000;
    change.by_sign_in = true;
  }
  now.change = std::move(change);
  return now;
}

}  // namespace

void AddTeamGroupRoles(Areas& areas) {
  areas.AddScreen(kTeamGroupRoles, MakesScreen<TeamGroupRolesScreen>());
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<TeamGroupRolesScreen>(std::move(sample)),
                            .at = {{kTeam, ""}, {kTeamSignIn, ""}, {kTeamGroupRoles, ""}}});
  };
  add("team-groups", Sample(true));
  add("team-groups-none", Sample(false));
  Snapshot open = Sample(true);
  open.group = open.groups->front();
  add("team-groups-one", std::move(open));
  add("team-groups-follow", SampleChange(urnet::SidecarTeamGroupFollow));
  add("team-groups-unfollow", SampleChange(urnet::SidecarTeamGroupUnfollow));
  add("team-groups-give", SampleChange(urnet::SidecarTeamGroupGive));
  add("team-groups-take", SampleChange(urnet::SidecarTeamGroupTake));
}

}  // namespace urnw::sidecar::account
