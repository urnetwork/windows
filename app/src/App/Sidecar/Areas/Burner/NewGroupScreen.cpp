// New group (B15): its address, what it is called, whether only its people see it, and
// the first of them.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Areas/Burner/PeoplePicker.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

using NewGroup = urnet::SidecarNewGroupViewController;
using NewGroupSnapshot = urnet::SidecarNewGroupSnapshot;

class NewGroupScreen final : public ControllerScreen<NewGroup, NewGroupSnapshot> {
 public:
  explicit NewGroupScreen(const ScreenContext& context) : ControllerScreen(context, Loc("burner_new_group")) {
    LoadLook();
  }

  void Connect() {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openNewGroupViewController(api); });
  }

  void Draw(const NewGroupSnapshot* snapshot) override {
    if (!snapshot) {
      page().SetFoot({});
      Show({{.key = "read", .part = kit::Read{.view = ViewOf(std::optional<urnet::SidecarReadState>{}, {})}}});
      return;
    }
    held_ = *snapshot;
    picker_.Take(snapshot->people_list, snapshot->people_rows);
    Redraw();
  }

 private:
  void Redraw() {
    ReadWords words;
    words.empty = Localized("burner_mail_off");
    words.failed = Localized("load_failed");
    const ReadView view = ViewOf(held_.read, words);
    std::vector<kit::Item> items;
    items.push_back({.key = "read",
                     .part = kit::Read{.view = view, .skeletonRowCount = 4, .retry = [this] { Refresh(); }}});
    const bool made = held_.created && !held_.created->address.empty();
    SetTitle(Loc(made ? "burner_group_created" : "burner_new_group"));
    std::vector<kit::Action> foot;
    if (view.body != ReadBody::Content) {
      // nothing more to say
    } else if (made) {
      AddCreated(items, *held_.created);
      foot.push_back({.label = Loc("burner_group_open"), .run = [this, address = held_.created->address] {
                        context().open({place::kGroup, address});
                      }});
    } else if (held_.receiver && held_.receiver->mode == urnet::SidecarMailPlaceElsewhere) {
      items.push_back({.key = "elsewhere",
                       .part = MailElsewhere(
                           held_.receiver, [this] { OpenPairing(context()); }, [this] { OpenStoreIndexer(context()); })});
    } else if (!held_.offered) {
      items.push_back(MessageItem("unavailable", Loc("burner_unavailable")));
    } else {
      const urnet::SidecarAddressForm form = Form();
      AddForm(items, form);
      foot.push_back(CreateAction(form, "burner_group_create", [this] { Create(); }));
    }
    page().SetFoot(std::move(foot));
    Show(std::move(items));
  }

  // Create works for what the form and the people say together.
  urnet::SidecarAddressForm Form() const {
    urnet::SidecarAddressForm form = held_.form.value_or(urnet::SidecarAddressForm{});
    form.can_create = held_.can_create;
    return form;
  }

  static void AddCreated(std::vector<kit::Item>& items, const urnet::SidecarMailNewGroup& made) {
    items.push_back(
        {.key = "made", .part = kit::Group{{{.key = "made", .title = AddressText(made.address)}}}});
    if (0 < made.failed_count) items.push_back({.key = "partial", .part = kit::Note{Loc("burner_group_partial")}});
  }

  void AddForm(std::vector<kit::Item>& items, const urnet::SidecarAddressForm& form) {
    address_.Add(items, "address", form);
    items.push_back({.key = "name",
                     .part = kit::Field{.label = Loc("burner_inbox_name"),
                                        .enabled = !form.creating,
                                        .edited = [this](std::string text) {
                                          Act([text](const NewGroup& group) { group.editName(text); });
                                        }}});
    items.push_back({.key = "settings",
                     .part = kit::Group{{{.key = "private",
                                          .title = Loc("burner_group_private"),
                                          .end = kit::End::Switch(held_.private_,
                                                                  [this](bool on) {
                                                                    Act([on](const NewGroup& group) {
                                                                      group.setPrivate(on);
                                                                    });
                                                                  }),
                                          .enabled = !form.creating}}}});
    items.push_back({.key = "line", .part = kit::Note{Loc("burner_group_new_line")}});
    if (!held_.people) return;
    items.push_back({.key = "people-title", .part = kit::SectionTitle{.text = Loc("burner_group_people_heading")}});
    picker_.Add(items, *held_.people);
  }

  void Create() {
    Act([](const NewGroup& group) { group.create(); });
  }

  NewGroupSnapshot held_;
  AddressField address_{
      {.edit = [this](std::string name) { Act([name](const NewGroup& group) { group.editAddress(name); }); },
       .checkAgain = [this] { Refresh(); },
       .create = [this] { Create(); },
       .redraw = [this] { Redraw(); },
       .approvals = [this] { context().follow(Section::Account, {{"settings"}, {"pending_approvals"}}); }}};
  PeoplePicker picker_{
      {.choose =
           [this](const std::string& member, bool chosen) {
             Act([member, chosen](const NewGroup& group) { group.choosePerson(member, chosen); });
           },
       .search = [this](std::string query) { Act([query](const NewGroup& group) { group.searchPeople(query); }); },
       .more = [this] { Act([](const NewGroup& group) { group.loadMorePeople(); }); },
       .refresh = [this] { Refresh(); },
       .team = [this] { OpenTeam(context()); }}};
};

}  // namespace

ScreenPtr MakeNewGroup(const ScreenContext& context) {
  auto screen = std::make_shared<NewGroupScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewNewGroup(const ScreenContext& context, const std::string& group) {
  auto screen = std::make_shared<NewGroupScreen>(context);
  screen->ShowSample(SnapshotOf<NewGroupSnapshot>(group).value_or(NewGroupSnapshot{}));
  return screen;
}

}  // namespace urnw::sidecar::burner
