// The Team's people: everyone in it, a person's page, another built-in role for one, and
// taking one out of the Team (TM1).
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/InboxKeys.h"
#include "Sidecar/Areas/Account/TeamGroupWords.h"
#include "Sidecar/Areas/Account/TeamLeaveWords.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamSigning.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamPeopleViewController;
using Snapshot = urnet::SidecarTeamPeopleSnapshot;
using Person = urnet::SidecarTeamPersonRow;
using Removal = urnet::SidecarTeamRemoval;
using Suspension = urnet::SidecarTeamSuspension;
using RoleChange = std::decay_t<decltype(*std::declval<Snapshot>().role_change)>;
using kit::hstring;
using pages::Loc;

// What keeps a person out until now: that their access was ended, a seat, or an admin. The
// sdk never says two of them.
hstring OutsideFor(const Person& person) {
  if (person.suspended) return Loc("team_suspended");
  if (person.waiting_for_seat) return Loc("team_seat_waiting");
  return person.pending ? Loc("team_people_pending") : hstring{};
}

// The person's own mark, what tells one without an address apart, the role, and what is
// not finished about them.
hstring FactsOf(const Person& person) {
  return FactsLine({person.me ? Loc("team_people_you") : hstring{}, PersonId(person.email, person.key),
                    TeamRole(person.role_id), OutsideFor(person)});
}

class TeamPeopleScreen final : public ListScreen<Controller, Snapshot, Person> {
 public:
  explicit TeamPeopleScreen(const ScreenContext& context)
      : ListScreen(context, Loc("team_people"), Loc("team_failed"),
                   {.row = [this](const Person& person) { return RowOf(person); }},
                   {.atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewest(at); }); }}) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openTeamPeopleViewController(api);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    // the rows first: one that is owed a signature has its address from them
    if (snapshot) list().Show(snapshot->list, snapshot->rows);
    std::vector<kit::Item> head;
    if (snapshot) AddOwed(head, *snapshot);
    if (snapshot && snapshot->admins_standing_id == urnet::SidecarTeamAdminsShort) {
      AddSaid(head, "admins-short", Loc("team_admins_short"), kit::Tone::Caution);
    }
    // with nobody left to sign for a new one
    if (snapshot && snapshot->one_owner) head.push_back(NoteItem("one-owner", Loc("team_one_owner_advice")));
    if (snapshot && snapshot->show_search) {
      head.push_back({.key = "search",
                      .part = kit::Search{.name = Loc("team_people_search"),
                                          .query = winrt::to_hstring(snapshot->query),
                                          .changed = [this](std::string query) {
                                            Act([query = std::move(query)](const Controller& c) { c.setQuery(query); });
                                          }}});
    }
    ReadWords words = TeamReadWords(snapshot ? snapshot->read : std::nullopt, Loc("team_people_empty"));
    words.notAllowed = Loc("team_people_role_refused");
    head.push_back(ReadItem(snapshot, words));
    list().ShowHead(std::move(head));
    const Suspension* suspension = snapshot && snapshot->suspension ? &*snapshot->suspension : nullptr;
    const urnet::SidecarTeamPerson* open =
        snapshot && snapshot->person && snapshot->person->row ? &*snapshot->person : nullptr;
    if (open) {
      ShowPerson(*open, suspension);
    } else {
      CloseInner();
    }
    // the one follows the other in the same sheet
    const Removal* removal = snapshot && snapshot->removal ? &*snapshot->removal : nullptr;
    if (!removal || !removal->can_suspend) asksSuspension_ = 0;
    const bool suspends = suspension && suspension->suspends;
    if (removal || suspends || !open || !open->can_suspend || open->row->key != endsFor_) endsFor_.clear();
    if (!removal && suspends) {
      ShowSuspension(*suspension);
    } else if (!endsFor_.empty()) {
      AskSuspension(open->row->email, endsFor_, [this] { endsFor_.clear(); });
    } else {
      ShowRemoval(removal);
    }
    ShowRoleChange(snapshot && snapshot->role_change ? &*snapshot->role_change : nullptr);
  }

 private:
  kit::Row RowOf(const Person& person) {
    return {.key = person.key,
            .title = PersonName(person.email),
            .supporting = FactsOf(person),
            .end = kit::End::Go(),
            .press = [this, key = person.key] { Act([key](const Controller& c) { c.openPerson(key); }); }};
  }

  // A person the server removed, whose devices keep their access until this person signs it.
  void AddOwed(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    const bool last = snapshot.admins_standing_id == urnet::SidecarTeamAdminsOneLeft;
    for (const std::string& id : ValuesOf(snapshot.owed_member_ids)) {
      const Person* person = list().Find(id);
      const std::string email = person ? person->email : std::string();
      items.push_back({.key = "owed-" + id,
                       .part = kit::Attention{.title = PersonName(email),
                                              .text = bot::Paragraphs(
                                                  {FactsLine({PersonId(email, id), Loc("team_removal_owed")}),
                                                   last ? Loc("team_admins_one_left") : hstring{}}),
                                              .actions = {{.label = Loc("other_device_review"), .run = [this, id] {
                                                             Act([id](const Controller& c) { c.openRemoval(id); });
                                                           }}}}});
    }
  }

  // An act on the person, which stands off with why it can't be done now. Nothing is said
  // of one that isn't for this person at all.
  static void AddAct(kit::Group& acts, const char* key, const hstring& title, const std::string& reason,
                     std::function<void()> press) {
    if (reason == urnet::SidecarTeamNotRole || reason == urnet::SidecarTeamNotMe) return;
    kit::Row row{.key = key, .title = title, .supporting = TeamReason(reason), .enabled = reason.empty()};
    if (reason.empty()) {
      row.end = kit::End::Go();
      row.press = std::move(press);
    }
    acts.rows.push_back(std::move(row));
  }

  void ShowPerson(const urnet::SidecarTeamPerson& open, const Suspension* suspension) {
    const Person& person = *open.row;
    OpenInner(person.key, PersonName(person.email), [this] { Act([](const Controller& c) { c.closePerson(); }); });
    std::vector<kit::Item> items;
    items.push_back(
        {.key = "person",
         .part = kit::Group{
             {{.key = "role",
               .title = TeamRole(person.role_id),
               .supporting = FactsLine({person.me ? Loc("team_people_you") : hstring{},
                                        person.role_signed ? Loc("team_people_signed_role") : hstring{},
                                        OutsideFor(person)})},
              // the page's name is cut where it is long, and this one never
              {.key = "address", .title = Loc("site_app_email"), .supporting = PersonName(person.email)},
              {.key = "id", .title = Loc("team_people_member_id"), .supporting = NameText(person.key)}}}});
    if (person.suspended && person.removal_waits) {
      items.push_back(WordsItem("removal-waits", Loc("team_suspended_removal_waits")));
    }
    AddRestore(items, open, suspension);
    kit::Group acts;
    AddAct(acts, "role-change", Loc("team_role_change"), open.role_reason_id,
           [this, key = person.key] { Act([key](const Controller& c) { c.openRoleChange(key); }); });
    AddAct(acts, "remove", Loc("team_remove"), open.remove_reason_id,
           [this, key = person.key] { Act([key](const Controller& c) { c.openRemoval(key); }); });
    // the access alone, which can be given back
    if (open.can_suspend) {
      acts.rows.push_back({.key = "suspend",
                           .title = Loc("team_suspend"),
                           .end = kit::End::Go(),
                           .press = [this, key = person.key, email = person.email] {
                             endsFor_ = key;
                             AskSuspension(email, key, [this] { endsFor_.clear(); });
                           }});
    }
    if (!acts.rows.empty()) items.push_back({.key = "acts", .part = std::move(acts)});
    ShowInner(std::move(items));
  }

  // The access of a person whom it was ended for, back. It takes nothing from anybody, so
  // nothing is asked first.
  void AddRestore(std::vector<kit::Item>& items, const urnet::SidecarTeamPerson& open, const Suspension* suspension) {
    const std::string& key = open.row->key;
    const bool own = suspension && !suspension->suspends && suspension->member_id == key;
    const bool sending = own && suspension->state_id == urnet::SidecarTeamStepSending;
    if (own && suspension->state_id == urnet::SidecarTeamStepFailed) {
      AddSaid(items, "restore-failed", RefusalText(suspension->error_id, suspension->error_message), kit::Tone::Danger);
    }
    if (!open.can_restore && !sending) return;
    items.push_back({.key = "restore",
                     .part = kit::Actions{{{.label = Loc("team_restore"),
                                            .run = [this, key] { Act([key](const Controller& c) { c.restorePerson(key); }); },
                                            .busy = sending}}}});
  }

  // Which role instead, what that signs, and then what became of it.
  void ShowRoleChange(const RoleChange* change) {
    if (!change) {
      role_.Close();
      return;
    }
    const std::string& step = change->state_id;
    const int64_t id = change->id;
    const bool done = step == urnet::SidecarTeamStepDone;
    const bool sending = step == urnet::SidecarTeamStepSending;
    kit::Action act;
    if (!done) {
      act = {.label = Loc("team_role_change"),
             .run = [this, id] { Act([id](const Controller& c) { c.confirmRoleChange(id); }); },
             .enabled = change->can_confirm,
             .busy = sending,
             .agrees = true};
    }
    SheetParts parts = ActParts(PersonName(change->email), std::move(act));
    if (change->email.empty()) parts.items.push_back(NoteItem("who", ShortId(change->member_id)));
    if (!done) AddWhose(parts.items, *change);
    if (done) {
      AddSigned(parts.items, change->signature_id, Loc("team_role_change_done"), change->ends_millis);
      if (change->needs_owner) parts.items.push_back(WordsItem("owner", Loc("team_sign_owner_needed")));
    } else {
      // They stay after a refusal too: another one may go through. Not where the last one
      // may be signed.
      const bool unsure = change->error_id == urnet::SidecarTeamErrorUnknown;
      kit::Group roles;
      for (const std::string& role : ValuesOf(change->choices)) {
        roles.rows.push_back({.key = "role-" + role,
                              .title = TeamRole(role),
                              .whole = true,
                              .end = kit::End::Choice(role == change->to_role_id),
                              .enabled = !sending && !unsure,
                              .press = [this, id, role] {
                                Act([id, role](const Controller& c) { c.chooseRole(id, role); });
                              }});
      }
      parts.items.push_back({.key = "roles", .part = std::move(roles)});
      if (step == urnet::SidecarTeamStepChecking) {
        parts.items.push_back({.key = "reading", .part = kit::Read{.skeletonRowCount = 1}});
      } else if (step == urnet::SidecarTeamStepFailed) {
        AddSaid(parts.items, "failed", SigningRefusal(change->error_id, change->presence_id), kit::Tone::Danger);
      } else if (sending || step == urnet::SidecarTeamStepConfirm) {
        AddRoleEffect(parts.items, *change);
        AddInboxKeysLosses(parts.items, change->inbox_keys, Loc("team_loses_title"));
        if (change->asks_lose_keys) {
          parts.items.push_back(LoseKeysItem(Loc("team_role_change_anyway"), change->loses_keys, !sending, [this, id](bool on) {
            Act([id, on](const Controller& c) { c.setRoleChangeLosesKeys(id, on); });
          }));
        }
        parts.asked =
            AskedBy(*change, {"state_id", "can_confirm", "loses_keys", "error_id", "error_message", "presence_id"});
      }
    }
    role_.Show(root(), context(), std::move(parts),
               [this, id] { Act([id](const Controller& c) { c.cancelRoleChange(id); }); });
  }

  // Whom it is about, by more than the address.
  static void AddWhose(std::vector<kit::Item>& items, const RoleChange& change) {
    if (const hstring devices = WhoElse({}, change.devices); !devices.empty()) {
      items.push_back({.key = "devices", .part = kit::Facts{{kit::Fact{Loc("devices"), devices}}}});
    }
    const hstring address = AddressWords(change.address_id);
    // a refusal says the same
    if (!address.empty() && change.error_id.empty()) AddSaid(items, "address", address, kit::Tone::Caution);
  }

  static void AddRoleEffect(std::vector<kit::Item>& items, const RoleChange& change) {
    items.push_back({.key = "effect",
                     .part = kit::Facts{{kit::Fact{
                         Loc("team_change_role"), Say("team_change_from_to", InSentence(TeamRole(change.from_role_id)),
                                                      InSentence(TeamRole(change.to_role_id)))}}}});
    AddFollowsGroup(items, TeamRole(change.to_role_id), change.follows_group);
    if (change.ends_invites) items.push_back(WordsItem("invites", Loc("team_role_change_invites")));
    AddSignatures(items, change.signatures_needed, change.replaces_waiting);
    if (change.needs_owner) items.push_back(WordsItem("owner", Loc("team_sign_owner_needed")));
    if (0 < change.needed_after) {
      items.push_back(WordsItem("needed", Say("team_role_change_needed", change.needed_before, change.needed_after)));
    }
  }

  // What removing the person signs, asked once, and then what became of it.
  void ShowRemoval(const Removal* removal) {
    if (!removal) {
      removal_.Close();
      return;
    }
    if (asksSuspension_ != 0 && asksSuspension_ == removal->id) {
      AskInstead(*removal);
      return;
    }
    const std::string& step = removal->state_id;
    const int64_t id = removal->id;
    const bool told = step == urnet::SidecarTeamStepDone || step == urnet::SidecarTeamStepFailed;
    kit::Action act;
    if (!told) {
      act = {.label = Loc("remove"),
             .run = [this, id] { Act([id](const Controller& c) { c.confirmRemoval(id); }); },
             .danger = true,
             .enabled = removal->can_confirm,
             .busy = step == urnet::SidecarTeamStepSending,
             // what is lost for good is what is agreed to
             .agrees = removal->asks_lose_keys};
    } else if (removal->can_suspend) {
      // nobody was removed, and the access can end without that
      act = {.label = Loc("team_suspend"),
             .run =
                 [this, waits = *removal] {
                   asksSuspension_ = waits.id;
                   AskInstead(waits);
                 },
             .danger = true};
    }
    SheetParts parts = ActParts(removal->email.empty()
                                    ? Loc("team_remove")
                                    : Say("models_remove_title", InSentence(PersonName(removal->email))),
                                std::move(act));
    if (removal->email.empty()) parts.items.push_back(NoteItem("who", ShortId(removal->member_id)));
    if (step == urnet::SidecarTeamStepChecking) {
      parts.items.push_back({.key = "reading", .part = kit::Read{.skeletonRowCount = 1}});
    } else if (step == urnet::SidecarTeamStepFailed) {
      const char* waits = removal->can_suspend ? RemovalWaitsKey(removal->error_id) : nullptr;
      AddSaid(parts.items, "failed",
              waits ? Loc(waits) : RefusalText(removal->error_id, removal->error_message), kit::Tone::Danger);
      AddUnsigned(parts.items, *removal);
    } else if (told) {
      AddRemoved(parts.items, *removal);
    } else {
      AddEffect(parts.items, *removal);
      AddInboxKeysLosses(parts.items, removal->inbox_keys, Loc("team_loses_title"));
      if (removal->asks_lose_keys) {
        parts.items.push_back(LoseKeysItem(Loc("team_remove_anyway"), removal->loses_keys,
                                           step == urnet::SidecarTeamStepConfirm, [this, id](bool on) {
                                             Act([id, on](const Controller& c) { c.setRemovalLosesKeys(id, on); });
                                           }));
        parts.asked = AskedBy(*removal, {"state_id", "can_confirm", "loses_keys", "error_id", "error_message"});
      }
    }
    removal_.Show(root(), context(), std::move(parts),
                  [this, id] { Act([id](const Controller& c) { c.cancelRemoval(id); }); });
  }

  // Whose removals the admins sign first, each a press away.
  void AddUnsigned(std::vector<kit::Item>& items, const Removal& removal) {
    kit::Group rows;
    for (const std::string& id : ValuesOf(removal.unsigned_member_ids)) {
      const Person* person = list().Find(id);
      const std::string email = person ? person->email : std::string();
      rows.rows.push_back({.key = "unsigned-" + id,
                           .title = PersonName(email),
                           .supporting = FactsLine({PersonId(email, id), Loc("team_removal_owed")}),
                           .end = kit::End::Go(),
                           .press = [this, id] { Act([id](const Controller& c) { c.openRemoval(id); }); }});
    }
    if (!rows.rows.empty()) items.push_back({.key = "unsigned", .part = std::move(rows)});
  }

  // What the end of a person's access does, asked before it is sent.
  void AskSuspension(const std::string& email, const std::string& member, std::function<void()> left) {
    SheetParts parts = SuspensionParts(email, member,
                                       {.label = Loc("team_suspend"),
                                        .run = [this, member] {
                                          Act([member](const Controller& c) { c.suspendPerson(member); });
                                        },
                                        .danger = true});
    AddSuspensionEffect(parts.items);
    removal_.Show(root(), context(), std::move(parts), std::move(left));
  }
  // In the place of a removal that waits.
  void AskInstead(const Removal& removal) {
    AskSuspension(removal.email, removal.member_id,
                  [this, id = removal.id] { Act([id](const Controller& c) { c.cancelRemoval(id); }); });
  }

  // While it is sent, and what became of it.
  void ShowSuspension(const Suspension& suspension) {
    const Person* person = list().Find(suspension.member_id);
    const bool sending = suspension.state_id == urnet::SidecarTeamStepSending;
    kit::Action act;
    if (sending) act = {.label = Loc("team_suspend"), .run = [] {}, .danger = true, .enabled = false, .busy = true};
    SheetParts parts = SuspensionParts(person ? person->email : std::string(), suspension.member_id, std::move(act));
    if (sending) {
      AddSuspensionEffect(parts.items);
    } else if (suspension.state_id == urnet::SidecarTeamStepFailed) {
      AddSaid(parts.items, "failed", RefusalText(suspension.error_id, suspension.error_message), kit::Tone::Danger);
    } else {
      AddSaid(parts.items, "suspended", Loc("team_suspended"), kit::Tone::Neutral);
    }
    removal_.Show(root(), context(), std::move(parts),
                  [this] { Act([](const Controller& c) { c.closeSuspension(); }); });
  }

  static SheetParts SuspensionParts(const std::string& email, const std::string& memberId, kit::Action act) {
    SheetParts parts = ActParts(Loc("team_suspend"), std::move(act));
    parts.items.push_back(NoteItem("who", email.empty() ? ShortId(memberId) : PersonName(email)));
    return parts;
  }

  static void AddSuspensionEffect(std::vector<kit::Item>& items) {
    items.push_back(WordsItem("effect", Loc("team_suspend_effect")));
    items.push_back(WordsItem("keeps", Loc("team_suspend_keeps")));
  }

  static void AddRemoved(std::vector<kit::Item>& items, const Removal& removal) {
    AddSaid(items, "removed",
            removal.signature_id == urnet::SidecarTeamSignatureProposed  ? Loc("other_device_pending")
            : removal.signature_id == urnet::SidecarTeamSignaturePending ? Loc("team_remove_pending")
                                                                        : Loc("team_removed"),
            kit::Tone::Neutral);
    if (removal.needs_owner) items.push_back(WordsItem("owner", Loc("team_sign_owner_needed")));
    if (removal.key_still_admits) items.push_back(WordsItem("key", Loc("team_remove_key_admits")));
  }

  static void AddEffect(std::vector<kit::Item>& items, const Removal& removal) {
    items.push_back(WordsItem("effect", Loc("team_remove_effect")));
    items.push_back(WordsItem("invites", Loc("team_remove_invites")));
    items.push_back(WordsItem("keeps", Loc("team_remove_keeps")));
    items.push_back(WordsItem("services", Loc("team_remove_services")));
    if (removal.needs_owner) items.push_back(WordsItem("owner", Loc("team_sign_owner_needed")));
    kit::Facts facts{{{Loc("team_remove_devices"), CountText(removal.device_count)}}};
    if (0 < removal.agent_count) facts.facts.push_back({Loc("team_remove_agents"), CountText(removal.agent_count)});
    if (0 < removal.project_count) {
      facts.facts.push_back({Loc("team_remove_projects"), CountText(removal.project_count)});
    }
    if (1 < removal.signatures_needed) {
      facts.facts.push_back({Loc("other_device_signatures"), CountText(removal.signatures_needed)});
    }
    items.push_back({.key = "facts", .part = std::move(facts)});
  }

  // the removal that waits whose person the end of the access is asked for, 0 for none
  int64_t asksSuspension_ = 0;
  // the person whose page is open and whose access the question is about, "" for none
  std::string endsFor_;
  // last, so it closes while what it draws still stands
  SheetSlot removal_;
  SheetSlot role_;
};

// ---- to look at with no account ------------------------------------------------

Person SamplePerson(const char* id, const char* email, const char* role) {
  Person person;
  person.key = id;
  person.email = email;
  person.role_id = role;
  person.role_signed = true;
  return person;
}

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.show_search = true;
  urnet::SidecarTeamPersonRowList people = {
      SamplePerson("0190a1f2-88f1-7a4f-9d10-2f6c1b7e0001", "sam@northwind.example", urnet::SidecarTeamRoleOwner),
      SamplePerson("0190a1f2-88f1-7a4f-9d10-2f6c1b7e0002", "dana@northwind.example", urnet::SidecarTeamRoleAdmin),
      SamplePerson("0190a1f2-88f1-7a4f-9d10-2f6c1b7e0003",
                   "somebody.with-a-very-long-address@design.northwind.example", urnet::SidecarTeamRoleMember),
      SamplePerson("4be81c70-88f1-7a4f-9d10-2f6c1b7e0004", "", urnet::SidecarTeamRoleMember),
      SamplePerson("0190a1f2-88f1-7a4f-9d10-2f6c1b7e0005", "lee@northwind.example", urnet::SidecarTeamRoleAuditor)};
  people[0].me = true;
  people[3].pending = true;
  people[4].waiting_for_seat = true;
  SampleRows(snapshot.list, snapshot.rows, std::move(people));
  return snapshot;
}

Snapshot SampleOpen(size_t index, const char* reason) {
  Snapshot snapshot = Sample();
  snapshot.person = urnet::SidecarTeamPerson{};
  snapshot.person->row = snapshot.rows->at(index);
  snapshot.person->remove_reason_id = reason;
  snapshot.person->can_suspend = index == 2;
  return snapshot;
}

Snapshot SampleRemoval(const char* step) {
  Snapshot snapshot = SampleOpen(2, "");
  Removal removal;
  removal.id = 1;
  removal.member_id = snapshot.person->row->key;
  removal.email = snapshot.person->row->email;
  removal.state_id = step;
  removal.device_count = 3;
  removal.agent_count = 2;
  removal.signatures_needed = 2;
  removal.can_confirm = removal.state_id == urnet::SidecarTeamStepConfirm;
  removal.signature_id = urnet::SidecarTeamSignaturePending;
  removal.key_still_admits = true;
  snapshot.removal = std::move(removal);
  return snapshot;
}

// Keys that nobody else has, and a yes of its own to that.
urnet::SidecarInboxKeysLossList SampleLosses() {
  const auto loss = [](const char* kind, const char* name, const char* keys) {
    urnet::SidecarInboxKeysLoss lost;
    lost.kind_id = kind;
    lost.name = name;
    lost.keys_id = keys;
    lost.holds = true;
    return lost;
  };
  return {loss(urnet::SidecarInboxKindGroup, "", urnet::SidecarInboxKeysNobody),
          loss(urnet::SidecarInboxKindRecord, "", urnet::SidecarInboxKeysOthers),
          loss(urnet::SidecarInboxKindMoved, "website-with-a-very-long-name-of-its-own", urnet::SidecarInboxKeysUnread)};
}

Snapshot SampleRoleChange(const char* step) {
  Snapshot snapshot = SampleOpen(2, "");
  RoleChange change;
  change.id = 1;
  change.member_id = snapshot.person->row->key;
  change.email = snapshot.person->row->email;
  change.state_id = step;
  change.choices = urnet::StringList{urnet::SidecarTeamRoleOwner, urnet::SidecarTeamRoleAdmin,
                                     urnet::SidecarTeamRoleAuditor};
  change.from_role_id = urnet::SidecarTeamRoleMember;
  if (change.state_id != "edit") change.to_role_id = urnet::SidecarTeamRoleAdmin;
  change.signatures_needed = 2;
  change.needed_before = 2;
  change.needed_after = 3;
  change.replaces_waiting = true;
  change.follows_group = "Design";
  change.signature_id = urnet::SidecarTeamSignatureProposed;
  change.ends_millis = 1'798'000'000'000;
  if (change.state_id == urnet::SidecarTeamStepFailed) change.error_id = "no_device";
  urnet::SidecarTeamAccessSubject device;
  device.device_id = "1";
  device.device_name = "Studio";
  change.devices = urnet::SidecarTeamAccessSubjectList{std::move(device)};
  snapshot.role_change = std::move(change);
  return snapshot;
}

}  // namespace

void AddTeamPeople(Areas& areas) {
  areas.AddScreen(kTeamPeople, MakesScreen<TeamPeopleScreen>());
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<TeamPeopleScreen>(std::move(sample)),
                            .at = {{kTeam, ""}, {kTeamPeople, ""}}});
  };
  add("team-people", Sample());
  Snapshot oneOwner = Sample();
  oneOwner.one_owner = true;
  add("team-people-one-owner", std::move(oneOwner));
  Snapshot owed = Sample();
  owed.owed_member_ids = urnet::StringList{owed.rows->at(3).key};
  add("team-people-owed", std::move(owed));
  add("team-person", SampleOpen(2, ""));
  add("team-person-off", SampleOpen(3, urnet::SidecarTeamNotOffline));
  add("team-person-waits", SampleOpen(4, ""));
  add("team-remove", SampleRemoval(urnet::SidecarTeamStepConfirm));
  Snapshot loses = SampleRemoval(urnet::SidecarTeamStepConfirm);
  loses.removal->inbox_keys = SampleLosses();
  loses.removal->asks_lose_keys = true;
  loses.removal->can_confirm = false;
  add("team-remove-loses", std::move(loses));
  Snapshot roleLoses = SampleRoleChange(urnet::SidecarTeamStepConfirm);
  roleLoses.role_change->inbox_keys = SampleLosses();
  roleLoses.role_change->asks_lose_keys = true;
  add("team-role-loses", std::move(roleLoses));
  add("team-removed", SampleRemoval(urnet::SidecarTeamStepDone));
  Snapshot waits = SampleRemoval(urnet::SidecarTeamStepFailed);
  waits.removal->error_id = urnet::SidecarTeamErrorAdminsUnsigned;
  waits.removal->can_suspend = true;
  waits.removal->unsigned_member_ids = urnet::StringList{waits.rows->at(3).key};
  waits.owed_member_ids = waits.removal->unsigned_member_ids;
  waits.admins_standing_id = urnet::SidecarTeamAdminsOneLeft;
  add("team-remove-waits", waits);
  Snapshot suspended = Sample();
  suspended.admins_standing_id = urnet::SidecarTeamAdminsShort;
  suspended.rows->at(1).suspended = suspended.rows->at(1).removal_waits = true;
  suspended.person = urnet::SidecarTeamPerson{};
  suspended.person->row = suspended.rows->at(1);
  suspended.person->can_restore = true;
  add("team-person-suspended", suspended);
  suspended.person.reset();
  suspended.suspension = Suspension{};
  suspended.suspension->member_id = suspended.rows->at(1).key;
  suspended.suspension->suspends = true;
  suspended.suspension->state_id = urnet::SidecarTeamStepSending;
  add("team-suspend", suspended);
  add("team-role-choose", SampleRoleChange("edit"));
  add("team-role-change", SampleRoleChange(urnet::SidecarTeamStepConfirm));
  // an Admin makes somebody an Owner
  Snapshot owner = SampleRoleChange(urnet::SidecarTeamStepConfirm);
  owner.role_change->to_role_id = urnet::SidecarTeamRoleOwner;
  owner.role_change->needs_owner = true;
  add("team-role-owner", std::move(owner));
  add("team-role-refused", SampleRoleChange(urnet::SidecarTeamStepFailed));
  add("team-role-signed", SampleRoleChange(urnet::SidecarTeamStepDone));
  Snapshot unsure = SampleRoleChange(urnet::SidecarTeamStepFailed);
  unsure.role_change->error_id = urnet::SidecarTeamErrorUnknown;
  add("team-role-unsure", std::move(unsure));
  Snapshot refused;
  refused.read = SampleRead("not_allowed");
  add("team-people-refused", std::move(refused));
}

}  // namespace urnw::sidecar::account
