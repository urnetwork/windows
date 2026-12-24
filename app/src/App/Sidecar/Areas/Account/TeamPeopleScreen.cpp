// The Team's people: everyone in it, a person's page, and taking one out of it (TM1).
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamPeopleViewController;
using Snapshot = urnet::SidecarTeamPeopleSnapshot;
using Person = urnet::SidecarTeamPersonRow;
using Removal = urnet::SidecarTeamRemoval;
using kit::hstring;
using pages::Loc;

// What keeps a person out until now: a seat, or an admin. The sdk never says both.
hstring OutsideFor(const Person& person) {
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
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamPeopleViewController(api); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    // the rows first: one that is owed a signature has its address from them
    if (snapshot) list().Show(snapshot->list, snapshot->rows);
    std::vector<kit::Item> head;
    if (snapshot) AddOwed(head, *snapshot);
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
    if (snapshot && snapshot->person && snapshot->person->row) {
      ShowPerson(*snapshot->person->row, snapshot->person->remove_reason_id);
    } else {
      CloseInner();
    }
    ShowRemoval(snapshot && snapshot->removal ? &*snapshot->removal : nullptr);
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
    for (const std::string& id : ValuesOf(snapshot.owed_member_ids)) {
      const Person* person = list().Find(id);
      const std::string email = person ? person->email : std::string();
      items.push_back({.key = "owed-" + id,
                       .part = kit::Attention{.title = PersonName(email),
                                              .text = FactsLine({PersonId(email, id), Loc("team_removal_owed")}),
                                              .actions = {{.label = Loc("other_device_review"), .run = [this, id] {
                                                             Act([id](const Controller& c) { c.openRemoval(id); });
                                                           }}}}});
    }
  }

  void ShowPerson(const Person& person, const std::string& reason) {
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
    if (reason != urnet::SidecarTeamNotRole && reason != urnet::SidecarTeamNotMe) {
      kit::Row remove{.key = "remove",
                      .title = Loc("team_remove"),
                      .supporting = TeamReason(reason),
                      .enabled = reason.empty()};
      if (reason.empty()) {
        remove.end = kit::End::Go();
        remove.press = [this, key = person.key] { Act([key](const Controller& c) { c.openRemoval(key); }); };
      }
      items.push_back({.key = "acts", .part = kit::Group{{std::move(remove)}}});
    }
    ShowInner(std::move(items));
  }

  // What removing the person signs, asked once, and then what became of it.
  void ShowRemoval(const Removal* removal) {
    if (!removal) {
      removal_.Close();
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
             .enabled = step == urnet::SidecarTeamStepConfirm,
             .busy = step == urnet::SidecarTeamStepSending};
    }
    SheetParts parts = ActParts(removal->email.empty()
                                    ? Loc("team_remove")
                                    : Say("models_remove_title", InSentence(PersonName(removal->email))),
                                std::move(act));
    if (removal->email.empty()) parts.items.push_back(NoteItem("who", ShortId(removal->member_id)));
    if (step == urnet::SidecarTeamStepChecking) {
      parts.items.push_back({.key = "reading", .part = kit::Read{.skeletonRowCount = 1}});
    } else if (step == urnet::SidecarTeamStepFailed) {
      AddSaid(parts.items, "failed", RefusalText(removal->error_id, removal->error_message), kit::Tone::Danger);
    } else if (told) {
      AddRemoved(parts.items, *removal);
    } else {
      AddEffect(parts.items, *removal);
    }
    removal_.Show(root(), context(), std::move(parts),
                  [this, id] { Act([id](const Controller& c) { c.cancelRemoval(id); }); });
  }

  static void AddRemoved(std::vector<kit::Item>& items, const Removal& removal) {
    AddSaid(items, "removed",
            removal.signature_id == urnet::SidecarTeamSignatureProposed  ? Loc("other_device_pending")
            : removal.signature_id == urnet::SidecarTeamSignaturePending ? Loc("team_remove_pending")
                                                                        : Loc("team_removed"),
            kit::Tone::Neutral);
    if (removal.key_still_admits) items.push_back(WordsItem("key", Loc("team_remove_key_admits")));
  }

  static void AddEffect(std::vector<kit::Item>& items, const Removal& removal) {
    items.push_back(WordsItem("effect", Loc("team_remove_effect")));
    items.push_back(WordsItem("invites", Loc("team_remove_invites")));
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

  // last, so it closes while what it draws still stands
  SheetSlot removal_;
};

// ---- to look at with no account ------------------------------------------------

Person SamplePerson(const char* key, const char* email, const char* role) {
  Person person;
  person.key = key;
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
  removal.signature_id = urnet::SidecarTeamSignaturePending;
  removal.key_still_admits = true;
  snapshot.removal = std::move(removal);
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
  Snapshot owed = Sample();
  owed.owed_member_ids = urnet::StringList{owed.rows->at(3).key};
  add("team-people-owed", std::move(owed));
  add("team-person", SampleOpen(2, ""));
  add("team-person-off", SampleOpen(3, urnet::SidecarTeamNotOffline));
  add("team-person-waits", SampleOpen(4, ""));
  add("team-remove", SampleRemoval(urnet::SidecarTeamStepConfirm));
  add("team-removed", SampleRemoval(urnet::SidecarTeamStepDone));
  Snapshot refused;
  refused.read = SampleRead("not_allowed");
  add("team-people-refused", std::move(refused));
}

}  // namespace urnw::sidecar::account
