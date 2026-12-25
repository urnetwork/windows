// Who is in one group of the Team's access policy (TM6), opened from the group's page.
// An admin adds and takes out people of the Team by their address. That goes into the one
// draft of the policy, which is reviewed and saved with the rules (TeamReview.h).
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamReview.h"
#include "Sidecar/Areas/Account/TeamRuleParts.h"
#include "Sidecar/Areas/Account/TeamRuleWords.h"
#include "Sidecar/Areas/Account/TeamSigning.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/RowList.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamGroupViewController;
using Snapshot = urnet::SidecarTeamGroupSnapshot;
using Person = urnet::SidecarTeamGroupPersonRow;
using Part = urnet::SidecarTeamRulePart;
using kit::hstring;
using pages::Loc;

// How many rows stand without a search over them.
constexpr size_t kSmallListRowCount = 100;
// Segoe Fluent's Add
constexpr const wchar_t* kGlyphAdd = L"\xE710";

class TeamGroupScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TeamGroupScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("team_role_group_people")),
        list_(Loc("team_role_group_people"), Loc("team_failed"),
              {.row = [this](const Person& person) { return RowOf(person); }},
              {.loadOlder = [this] { Act([](const Controller& c) { c.loadOlder(); }); }}) {
    SetBody(draft_.root());
    Open([key = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openTeamGroupViewController(api, key);
    });
  }

  // For a preview: the sheet that adds people.
  void OpenAdd() { ShowAdd(true); }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional<Snapshot>{*snapshot} : std::nullopt;
    if (shown_ && shown_->role) SetTitle(NameText(shown_->role->name));
    if (shown_) list_.Show(shown_->list, shown_->rows);
    list_.ShowHead(Head());
    // whether a row has a button is the page's to say
    if (const bool edits = CanEdit(); edits != edited_) {
      edited_ = edits;
      list_.Redraw();
    }
    page().SetAction(CanEdit() ? std::optional<kit::Action>(kit::Action{.label = Loc("team_group_add"),
                                                                        .run = [this] { ShowAdd(true); },
                                                                        .glyph = kGlyphAdd})
                               : std::nullopt);
    page().SetFoot(draft_.Show(
        shown_ ? shown_->draft : std::nullopt,
        {.discard = [this] {
           Ask(DiscardQuestion([this] { Act([](const Controller& c) { c.discardDraft(); }); }));
         },
         .review = [this] { Act([](const Controller& c) { c.review(); }); }}));
    DrawAdd();
    DrawReview();
  }
  void Mark(const std::string& rowKey) override { list_.Mark(rowKey); }

 private:
  bool CanEdit() const {
    return shown_ && HasContent(*shown_) && shown_->role && shown_->edit_reason_id.empty();
  }

  std::vector<kit::Item> Head() {
    std::vector<kit::Item> items;
    const Snapshot* snapshot = shown_ ? &*shown_ : nullptr;
    items.push_back(ReadItem(snapshot, PolicyReadWords(snapshot ? snapshot->read : std::nullopt)));
    if (!snapshot || !HasContent(*snapshot)) return items;
    if (!snapshot->role) {
      items.push_back(MessageItem("gone", Loc("team_role_gone")));
      return items;
    }
    if (const hstring why = PolicyEditReason(snapshot->edit_reason_id); !why.empty()) {
      items.push_back(NoteItem("edit-why", why));
    }
    if (!snapshot->query.empty() || kSmallListRowCount < list_.count()) {
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("team_group_search"),
                                           .query = winrt::to_hstring(snapshot->query),
                                           .changed = [this](std::string words) {
                                             Act([words = std::move(words)](const Controller& c) {
                                               c.setQuery(words);
                                             });
                                           }}});
    }
    if (list_.count() == 0) {
      items.push_back(
          MessageItem("none", snapshot->query.empty() ? Loc("team_group_empty") : Loc("bot_agents_no_match")));
    }
    return items;
  }

  kit::Row RowOf(const Person& person) {
    kit::Row row{.key = person.key,
                 .title = PersonName(person.email),
                 .whole = true,
                 .supporting = FactsLine({MarkWords(person.mark_id), person.me ? Loc("team_people_you") : hstring{},
                                          person.gone ? Loc("team_rule_person_gone") : hstring{},
                                          AddressWords(person.address_id)})};
    if (!CanEdit()) return row;
    if (person.mark_id.empty()) {
      row.end = kit::End::Act({.label = Loc("remove"), .run = [this, key = person.key] {
                                 Act([key](const Controller& c) { c.removePerson(key); });
                               }});
    } else {
      row.end = kit::End::Act({.label = Loc("burner_undo"), .run = [this, key = person.key] {
                                 Act([key](const Controller& c) { c.undoPerson(key); });
                               }});
    }
    return row;
  }

  // ---- adding people ----

  void ShowAdd(bool open) {
    adds_ = open;
    // the next time starts from everybody
    Act([](const Controller& c) { c.setChoices({}); });
    DrawAdd();
  }

  void DrawAdd() {
    if (!CanEdit()) adds_ = false;
    if (!adds_) {
      add_.Close();
      return;
    }
    SheetParts parts{.title = Loc("team_group_add")};
    parts.items.push_back({.key = "search",
                           .part = kit::Search{.name = Loc("team_group_search"),
                                               .query = winrt::to_hstring(shown_->choice_query),
                                               .changed = [this](std::string words) {
                                                 Act([words = std::move(words)](const Controller& c) {
                                                   c.setChoices(words);
                                                 });
                                               }}});
    kit::Group group;
    for (const Part& part : ValuesOf(shown_->choices)) {
      group.rows.push_back({.key = "choice-" + part.text,
                            .title = PartName(part),
                            .whole = true,
                            .supporting = PartFacts(part),
                            .end = kit::End::Act({.label = Loc("add"), .run = [this, email = part.name] {
                                                    Act([email](const Controller& c) { c.addPerson(email); });
                                                  }})});
    }
    if (group.rows.empty()) {
      parts.items.push_back(NoteItem("none", Loc("team_group_none")));
    } else {
      parts.items.push_back({.key = "choices", .part = std::move(group)});
    }
    if (shown_->more_choices) parts.items.push_back(NoteItem("more", Loc("team_rules_more")));
    if (shown_->problem) AddSaid(parts.foot, "problem", ProblemWords(*shown_->problem), kit::Tone::Danger);
    // each one is in the draft at once
    parts.leave = Loc("done");
    add_.Show(root(), context(), std::move(parts), [this] { adds_ = false; });
  }

  void DrawReview() {
    if (!shown_ || !shown_->change) {
      review_.Close();
      return;
    }
    review_.Show(root(), context(), ReviewSheet(*shown_->change, reviews_),
                 [this, id = shown_->change->id] { Act([id](const Controller& c) { c.closeChange(id); }); });
  }

  std::optional<Snapshot> shown_;
  RowList<Person> list_;
  DraftBody draft_{list_.root()};
  const ReviewActs reviews_ = ReviewActsOf<Controller>(
      [this](std::function<void(const Controller&)> act) { Act(std::move(act)); });
  bool edited_ = false;
  bool adds_ = false;
  // last, so they close while what they draw still stands
  SheetSlot add_;
  SheetSlot review_;
};

// ---- to look at with no account ------------------------------------------------

Person SamplePerson(const char* key, const char* email, const char* mark = "") {
  Person person;
  person.key = key;
  person.email = email;
  person.member_id = key;
  person.mark_id = mark;
  return person;
}

Part SamplePart(const char* email) {
  Part part;
  part.text = std::string("user:") + email;
  part.kind_id = urnet::SidecarTeamRulePartPerson;
  part.name = email;
  return part;
}

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  urnet::SidecarTeamAccessChoice role;
  role.key = "group:design";
  role.kind_id = urnet::SidecarTeamAccessGroup;
  role.name = "group:design";
  snapshot.role = std::move(role);
  snapshot.draft = urnet::SidecarTeamRulesDraftState{};
  urnet::SidecarTeamGroupPersonRowList people{SamplePerson("1", "sam@northwind.example"),
                                              SamplePerson("2", "ana@northwind.example"),
                                              SamplePerson("3", "kim@northwind.example")};
  people[0].me = true;
  people[2].gone = true;
  SampleRows(snapshot.list, snapshot.rows, std::move(people));
  snapshot.choices = urnet::SidecarTeamRulePartList{SamplePart("lee@northwind.example"),
                                                    SamplePart("noor@northwind.example")};
  return snapshot;
}

Snapshot SampleDraft() {
  Snapshot snapshot = Sample();
  snapshot.draft->edit_count = 2;
  auto people = *snapshot.rows;
  people[1].mark_id = urnet::SidecarTeamRulesMarkRemoved;
  people.push_back(SamplePerson("4", "lee@northwind.example", urnet::SidecarTeamRulesMarkAdded));
  SampleRows(snapshot.list, snapshot.rows, std::move(people));
  return snapshot;
}

}  // namespace

void AddTeamGroup(Areas& areas) {
  areas.AddScreen(kTeamGroup, MakesScreen<TeamGroupScreen>());
  const auto add = [&areas](const char* name, Snapshot sample, bool adds = false) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail =
                                [sample = std::move(sample), adds](const ScreenContext& context) {
                                  auto screen = std::make_shared<TeamGroupScreen>(context);
                                  screen->ShowSample(sample);
                                  if (adds) screen->OpenAdd();
                                  return screen;
                                },
                            .at = {{kTeam, ""}, {kTeamRoles, ""}, {kTeamGroup, "group:design"}}});
  };
  add("team-group", Sample());
  add("team-group-draft", SampleDraft());
  add("team-group-add", Sample(), true);
  Snapshot empty = Sample();
  SampleRows(empty.list, empty.rows, urnet::SidecarTeamGroupPersonRowList{});
  add("team-group-empty", std::move(empty));
  Snapshot kept = Sample();
  kept.edit_reason_id = urnet::SidecarTeamRuleProblemDirectory;
  add("team-group-directory", std::move(kept));
  Snapshot gone = Sample();
  gone.role.reset();
  SampleRows(gone.list, gone.rows, urnet::SidecarTeamGroupPersonRowList{});
  add("team-group-gone", std::move(gone));
}

}  // namespace urnw::sidecar::account
