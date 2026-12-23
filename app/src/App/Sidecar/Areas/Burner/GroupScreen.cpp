// A group (B16): its address, its people and the latest of its mail. Who manages it
// adds people (B17), removes them and deletes the group.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Areas/Burner/MailRow.h"
#include "Sidecar/Areas/Burner/PeoplePicker.h"

namespace urnw::sidecar::burner {
namespace {

using MailGroup = urnet::SidecarMailGroupViewController;
using GroupSnapshot = urnet::SidecarMailGroupSnapshot;

class GroupScreen final : public ControllerScreen<MailGroup, GroupSnapshot> {
 public:
  explicit GroupScreen(const ScreenContext& context) : ControllerScreen(context, Loc("burner_group")) { LoadLook(); }

  void Connect() {
    Open([address = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      MailGroup group = sidecar.openMailGroupViewController(api);
      if (group) group.showGroup(address);
      return group;
    });
  }

  void Draw(const GroupSnapshot* snapshot) override {
    if (!snapshot) {
      page().SetMenu({});
      Show({{.key = "read", .part = kit::Read{.view = ViewOf(std::optional<urnet::SidecarReadState>{}, {})}}});
      return;
    }
    // every snapshot is taken, for its lists are only what changed
    held_ = *snapshot;
    persons_.Take(snapshot->person_list, snapshot->persons);
    mail_.Take(snapshot->mail_list, snapshot->mail);
    picker_.Take(snapshot->people_list, snapshot->people_rows);
    if (!snapshot->name.empty()) SetTitle(AddressText(snapshot->name));
    if (snapshot->deleted) {
      sheet_.Close();
      page().SetMenu({});
      Show({MessageItem("deleted", Loc("burner_group_deleted"),
                        kit::Action{.label = Loc("done"), .run = context().back})});
      return;
    }
    ReadWords words;
    words.empty = Localized("burner_group_unavailable");
    words.failed = Localized("load_failed");
    const ReadView view = ViewOf(snapshot->read, words);
    const bool shown = view.body == ReadBody::Content;
    const bool manages = shown && snapshot->manages && snapshot->can_manage;
    page().SetMenu(manages ? std::vector<kit::Action>{{.label = Loc("burner_group_delete"),
                                                      .run = [this] { AskDelete(); },
                                                      .danger = true}}
                           : std::vector<kit::Action>{});
    std::vector<kit::Item> items;
    // what adding came to is said where people are added
    if (!snapshot->people) {
      AddSaid(items, "said",
              TaskText(
                  snapshot->task, [](std::string_view) { return "burner_unavailable"; }, "burner_group_write_unknown"),
              kit::Tone::Caution);
    }
    items.push_back({.key = "read",
                     .part = kit::Read{.view = view, .skeletonRowCount = 5, .retry = [this] { Refresh(); }}});
    if (shown) {
      items.push_back({.key = "address",
                       .part = kit::Group{{{.key = "address",
                                            .title = AddressText(held_.address),
                                            .end = kit::End::Act({.label = Loc("copy"), .run = [this] {
                                                                    Copy(winrt::to_hstring(held_.address));
                                                                  }})}}}});
      AddPersons(items, manages);
      AddMail(items);
    }
    Show(std::move(items));
    DrawAdd();
  }

 private:
  void AddPersons(std::vector<kit::Item>& items, bool manages) {
    items.push_back(
        {.key = "people-title",
         .part = kit::SectionTitle{
             .text = Loc("burner_group_people_heading") + L" " + CountText(held_.person_count),
             .action = manages ? std::optional<kit::Action>(kit::Action{
                                     .label = Loc("burner_group_add_people"),
                                     .run = [this] { Act([](const MailGroup& group) { group.openAddPeople(); }); }})
                               : std::nullopt}});
    if (held_.can_search_persons) {
      items.push_back({.key = "persons-search",
                       .part = kit::Search{.name = Loc("burner_search_title"),
                                           .query = winrt::to_hstring(held_.person_query),
                                           .changed = [this](std::string query) {
                                             Act([query](const MailGroup& group) { group.searchPersons(query); });
                                           }}});
    }
    std::vector<kit::Row> rows;
    for (const auto& person : persons_.rows()) {
      const bool running = IsRunning(held_.task) && held_.act == urnet::SidecarMailGroupActRemove &&
                           held_.act_member_id == person->key;
      kit::Row row{.key = "person:" + person->key, .title = PersonName(*person), .supporting = PersonLine(*person)};
      if (running) {
        row.end = kit::End::Busy(Loc("remove"));
      } else if (person->can_remove && held_.can_manage) {
        row.end = kit::End::Menu(
            {{.label = Loc("remove"), .run = [this, person] { AskRemove(*person); }, .danger = true}});
      }
      rows.push_back(std::move(row));
    }
    if (!rows.empty()) items.push_back({.key = "persons", .part = kit::Group{std::move(rows)}});
    AddMore(items, "persons-more", persons_.end(),
            [this] { Act([](const MailGroup& group) { group.loadMorePersons(); }); });
  }

  void AddMail(std::vector<kit::Item>& items) {
    items.push_back({.key = "inbox", .part = kit::SectionTitle{.text = Loc("burner_folder_inbox")}});
    mailCard_.Add(items, "mail", mail_.rows());
    items.push_back(AllMailItem(held_.mail_read, held_.mail_unread, {place::kInbox, JoinParts({held_.address, held_.repo_id})},
                                [this](const Route& route) { context().open(route); }));
  }

  // ---- what is asked once before it is done, of the group the person saw ----

  void AskDelete() {
    Ask({.title = Loc("burner_group_delete"),
         .text = Loc("burner_group_delete_line"),
         .action = {.label = Loc("burner_group_delete"),
                    .run = [this, repo = held_.repo_id] {
                      Act([repo](const MailGroup& group) { group.delete_(repo); });
                    },
                    .danger = true}});
  }

  void AskRemove(const urnet::SidecarMailPerson& person) {
    Ask({.title = Say("burner_group_remove_person_accessibility", std::wstring{PersonName(person)}),
         .text = Loc("burner_group_remove_line"),
         .action = {.label = Loc("remove"),
                    .run = [this, repo = held_.repo_id, key = person.key] {
                      Act([key, repo](const MailGroup& group) { group.removePerson(key, repo); });
                    },
                    .danger = true}});
  }

  // Add people (B17).
  void DrawAdd() {
    if (!held_.people) {
      sheet_.Close();
      return;
    }
    const urnet::SidecarMailPeople& people = *held_.people;
    std::vector<kit::Item> items;
    picker_.Add(items, people);
    const bool adding = held_.act == urnet::SidecarMailGroupActAdd;
    if (adding) {
      AddSaid(items, "add-said",
              TaskText(
                  held_.task, [](std::string_view) { return "burner_group_partial"; }, "burner_group_write_unknown"),
              kit::Tone::Caution);
    }
    // with nobody to choose there is nothing to add
    kit::Action add;
    if (people.scope == urnet::SidecarMailPeopleTeam && 0 < people.count) {
      const bool running = adding && IsRunning(held_.task);
      add = {.label = FactsLine({Loc("burner_group_add_people"),
                                 0 < people.chosen_count ? CountText(people.chosen_count) : hstring{}}),
             .run = [this] { Act([](const MailGroup& group) { group.addChosen(); }); },
             .enabled = held_.can_add || running,
             .busy = running};
    }
    sheet_.Show(root(), context(), Loc("burner_group_add_people"), std::move(items), std::move(add), [this] { CloseAdd(); });
  }

  void CloseAdd() {
    Act([](const MailGroup& group) { group.closeAddPeople(); });
  }

  GroupSnapshot held_;
  HeldList<urnet::SidecarMailPerson> persons_;
  HeldList<urnet::SidecarMailRow> mail_;
  MailCard mailCard_{{.open = [this](const std::string& key) { context().open({place::kMessage, key}); },
                      .copyCode = [this](const hstring& code) { Copy(code, true); }}};
  PeoplePicker picker_{
      {.choose =
           [this](const std::string& member, bool chosen) {
             Act([member, chosen](const MailGroup& group) { group.choosePerson(member, chosen); });
           },
       .search = [this](std::string query) { Act([query](const MailGroup& group) { group.searchPeople(query); }); },
       .more = [this] { Act([](const MailGroup& group) { group.loadMorePeople(); }); },
       .refresh = [this] { Refresh(); },
       .team =
           [this] {
             sheet_.Close();
             CloseAdd();
             OpenTeam(context());
           }}};
  SheetSlot sheet_;
};

}  // namespace

ScreenPtr MakeGroup(const ScreenContext& context) {
  auto screen = std::make_shared<GroupScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewGroup(const ScreenContext& context, const std::string& group) {
  auto screen = std::make_shared<GroupScreen>(context);
  screen->ShowSample(SnapshotOf<GroupSnapshot>(group).value_or(GroupSnapshot{}));
  return screen;
}

}  // namespace urnw::sidecar::burner
