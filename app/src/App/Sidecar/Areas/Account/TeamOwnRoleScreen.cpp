// A role of the Team's own (TM5, TM6), in its two halves. Its access is one page: what it
// is called, whom and what it is for, and its addresses, which are saved with the rules in
// the policy's one draft (TeamReview.h). Its rights are another: what its people may
// manage in the Team and who of them has that, which Owners and Admins sign.
//
// Nobody gets a right by being added to the role, and an admin can't give one that they
// don't have: the sdk says why, and the page shows such a right off, never leaves it out.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamChangeWords.h"
#include "Sidecar/Areas/Account/TeamGroupWords.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamReview.h"
#include "Sidecar/Areas/Account/TeamRuleWords.h"
#include "Sidecar/Areas/Account/TeamSigning.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamRoleEditViewController;
using Snapshot = std::decay_t<decltype(*std::declval<Controller>().getSnapshot())>;
using OwnRole = std::decay_t<decltype(*std::declval<Snapshot>().role)>;
using Right = std::decay_t<decltype(std::declval<Snapshot>().rights->front())>;
using RightHolder = std::decay_t<decltype(std::declval<Snapshot>().right_holders->front())>;
using RightsChange = std::decay_t<decltype(*std::declval<Snapshot>().rights_change)>;
using TurnOn = std::decay_t<decltype(*std::declval<Snapshot>().turn_on)>;
using kit::hstring;
using pages::Loc;

// How many people stand without a search over them, and how many more each time.
constexpr size_t kSmallListRowCount = 100;

// Why the policy doesn't take the name. A new role has none yet, which is no mistake.
hstring NameErrorWords(const std::string& id) {
  if (id.empty() || id == "empty") return {};
  return id == "taken" ? Loc("team_own_role_name_taken") : Loc("team_own_role_name_bad");
}

hstring RangeWords(int64_t size) { return size == 0 ? Loc("none") : Say("team_own_role_addresses", size); }

// ---- turning own roles on ----

// A Team that is older than own roles turns them on once, before its first one. That
// can't be taken back, and devices with an older version pause.
void ShowTurnOn(SheetSlot& slot, const kit::FrameworkElement& over, const ScreenContext& context,
                const std::optional<TurnOn>& turnOn, const ActsOn<Controller>& act, std::function<void()> left) {
  // once it is on there is nothing to say of it: the page behind goes on with the role
  if (!turnOn || turnOn->state_id == urnet::SidecarTeamStepDone) {
    slot.Close();
    return;
  }
  const std::string& step = turnOn->state_id;
  const int64_t id = turnOn->id;
  const bool failed = step == urnet::SidecarTeamStepFailed;
  const bool asked = step == urnet::SidecarTeamStepConfirm || step == urnet::SidecarTeamStepSending;
  kit::Action confirm;
  if (!failed) {
    confirm = {.label = Loc("turn_on"),
               .run = [act, id] { act([id](const Controller& c) { c.confirmTurnOn(id); }); },
               .enabled = step == urnet::SidecarTeamStepConfirm,
               .busy = step == urnet::SidecarTeamStepSending,
               .agrees = true};
  }
  SheetParts parts = ActParts(Loc("team_own_roles_turn_on"), std::move(confirm));
  if (failed) {
    AddSaid(parts.items, "failed", SigningRefusal(turnOn->error_id, turnOn->presence_id), kit::Tone::Danger);
  } else if (!asked) {
    parts.items.push_back({.key = "reading", .part = kit::Read{.skeletonRowCount = 2}});
  } else {
    parts.items.push_back(WordsItem("about", Loc("team_own_roles_turn_on_about")));
    kit::Group group;
    for (const auto& device : ValuesOf(turnOn->devices)) {
      group.rows.push_back({.key = "device-" + device.device_id,
                            .title = SubjectName(device),
                            .whole = true,
                            .supporting = SubjectFacts(device)});
    }
    if (const auto shown = static_cast<int64_t>(group.rows.size()); 0 < shown) {
      parts.items.push_back(
          {.key = "devices-title", .part = kit::SectionTitle{Loc("team_own_roles_turn_on_devices")}});
      parts.items.push_back({.key = "devices", .part = std::move(group)});
      if (turnOn->more_devices) {
        // the server lists some alone, and no number is known
        parts.items.push_back(NoteItem("more", Loc("team_own_roles_turn_on_more")));
      } else if (shown < turnOn->device_count) {
        parts.items.push_back(NoteItem("more", Say("team_rules_effects_more", turnOn->device_count - shown)));
      }
      parts.items.push_back(WordsItem("removals", Loc("team_own_roles_turn_on_removals")));
    }
    parts.asked = AskedBy(*turnOn, {"state_id", "error_id", "error_message", "presence_id"});
  }
  slot.Show(over, context, std::move(parts), [act, id, left = std::move(left)] {
    act([id](const Controller& c) { c.cancelTurnOn(id); });
    if (left) left();
  });
}

// ---- the access half ----

class TeamOwnRoleScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TeamOwnRoleScreen(const ScreenContext& context) : ControllerScreen(context, Loc("team_own_role_new")) {
    SetBody(draft_.root());
    // without a key it begins a new one
    Open([key = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      Controller controller = sidecar.openTeamRoleEditViewController(api);
      if (key.empty()) {
        controller.newRole();
      } else {
        controller.openRole(key);
      }
      return controller;
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional<Snapshot>{*snapshot} : std::nullopt;
    const OwnRole* role = shown_ && shown_->role ? &*shown_->role : nullptr;
    SetTitle(role && !role->name.empty() ? NameText(role->name) : Loc("team_own_role_new"));
    column_->Show(Items(role));
    page().SetFoot(draft_.Show(
        shown_ ? shown_->draft : std::nullopt,
        {.discard = [this] {
           Ask(DiscardQuestion([this] {
             discards_ = true;
             Act([](const Controller& c) { c.discardDraft(); });
             // a role that was only in the draft is gone with it
             if (route().argument.empty()) Leave();
           }));
         },
         .review = [this] { Act([](const Controller& c) { c.review(); }); }}));
    DrawSizes(role);
    DrawReview();
    ShowTurnOn(turnOn_, root(), context(), shown_ ? shown_->turn_on : std::nullopt, act_,
               // no role begins without it
               [this] {
                 if (route().argument.empty()) Leave();
               });
  }
  void Mark(const std::string& rowKey) override { column_->Mark(rowKey); }
  // the draft goes with the sidecar that has it
  void OnLeavingSidecar() override { roleKey_.clear(); }

 private:
  void Leave() {
    if (canGoBack()) context().back();
  }

  std::vector<kit::Item> Items(const OwnRole* role) {
    std::vector<kit::Item> items;
    const Snapshot* snapshot = shown_ ? &*shown_ : nullptr;
    items.push_back(ReadItem(snapshot, PolicyReadWords(snapshot ? snapshot->read : std::nullopt)));
    if (!snapshot || !HasContent(*snapshot)) return items;
    if (!role) {
      // a new one begins once own roles are on
      if (!route().argument.empty()) items.push_back(MessageItem("gone", Loc("team_role_gone")));
      return items;
    }
    const bool edits = snapshot->edit_reason_id.empty();
    if (const hstring why = PolicyEditReason(snapshot->edit_reason_id); !why.empty()) {
      items.push_back(NoteItem("edit-why", why));
    }
    // another role's name takes the place of what was typed, and the saved one does once the
    // draft is gone
    const bool discarded = discards_ && (!snapshot->draft || snapshot->draft->edit_count == 0);
    if (roleKey_ != role->key || discarded) {
      roleKey_ = role->key;
      discards_ = false;
      ++nameFill_;
    }
    const hstring wrong = NameErrorWords(role->name_error_id);
    items.push_back({.key = "name",
                     .part = kit::Field{.label = Loc("name_label"),
                                        .text = winrt::to_hstring(role->name),
                                        .fill = nameFill_,
                                        .enabled = edits,
                                        .line = wrong,
                                        .tone = wrong.empty() ? kit::Tone::Neutral : kit::Tone::Danger,
                                        .edited = [this](std::string text) {
                                          Act([text = std::move(text)](const Controller& c) { c.setName(text); });
                                        }}});
    items.push_back(
        {.key = "for",
         .part = kit::Group{std::vector<kit::Row>{
             {.key = "people",
              .title = Loc("team_own_role_people"),
              .supporting = role->for_people && !role->for_devices ? Loc("team_own_role_for_one") : hstring{},
              .end = kit::End::Switch(role->for_people,
                                      [this](bool on) { Act([on](const Controller& c) { c.setForPeople(on); }); }),
              // a role is for one of the two at least
              .enabled = edits && (!role->for_people || role->for_devices)},
             {.key = "devices",
              .title = Loc("team_own_role_devices"),
              .supporting = role->for_devices && !role->for_people ? Loc("team_own_role_for_one") : hstring{},
              .end = kit::End::Switch(role->for_devices,
                                      [this](bool on) { Act([on](const Controller& c) { c.setForDevices(on); }); }),
              .enabled = edits && (!role->for_devices || role->for_people)}}}});
    items.push_back({.key = "range-card",
                     .part = kit::Group{std::vector<kit::Row>{{.key = "range",
                                                               .title = Loc("team_roles_range"),
                                                               .end = kit::End::Go(RangeWords(role->range_size)),
                                                               .enabled = edits,
                                                               .press = [this] {
                                                                 sizing_ = true;
                                                                 DrawSizes(&*shown_->role);
                                                               }}}}});
    items.push_back(NoteItem("shared", Loc("team_own_role_shared")));
    AddFollowsGroup(items, NameText(role->name), role->follows_group);
    return items;
  }

  // How many addresses are kept for it. An address proves nothing, and the sheet says so.
  void DrawSizes(const OwnRole* role) {
    if (!role) sizing_ = false;
    if (!sizing_) {
      sizes_.Close();
      return;
    }
    std::vector<int64_t> sizes{0, role->range_size};
    for (const int64_t size : ValuesOf(role->range_sizes)) sizes.push_back(size);
    std::sort(sizes.begin(), sizes.end());
    sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());
    kit::Group group;
    for (const int64_t size : sizes) {
      group.rows.push_back({.key = "size-" + std::to_string(size),
                            .title = RangeWords(size),
                            .end = kit::End::Choice(size == role->range_size),
                            .press = [this, size] {
                              Act([size](const Controller& c) { c.setRangeSize(size); });
                              sizing_ = false;
                              sizes_.Close();
                            }});
    }
    SheetParts parts{.title = Loc("team_roles_range")};
    parts.items.push_back({.key = "sizes", .part = std::move(group)});
    parts.items.push_back(NoteItem("about", Loc("team_own_role_addresses_about")));
    parts.leave = Loc("cancel");
    sizes_.Show(root(), context(), std::move(parts), [this] { sizing_ = false; });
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
  const std::shared_ptr<kit::Column> column_ = kit::Column::Make();
  DraftBody draft_{column_->root()};
  const ActsOn<Controller> act_ = [this](std::function<void(const Controller&)> act) { Act(std::move(act)); };
  const ReviewActs reviews_ = ReviewActsOf<Controller>(act_);
  std::string roleKey_;
  int64_t nameFill_ = 0;
  // Discard was pressed, and the draft isn't gone yet
  bool discards_ = false;
  bool sizing_ = false;
  // last, so they close while what they draw still stands
  SheetSlot sizes_;
  SheetSlot review_;
  SheetSlot turnOn_;
};

// ---- the rights ----

class TeamRightsScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TeamRightsScreen(const ScreenContext& context) : ControllerScreen(context, Loc("team_role_manages")) {
    Open([key = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      Controller controller = sidecar.openTeamRoleEditViewController(api);
      controller.openRole(key);
      return controller;
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional<Snapshot>{*snapshot} : std::nullopt;
    DrawPage();
    DrawChange();
    ShowTurnOn(turnOn_, root(), context(), shown_ ? shown_->turn_on : std::nullopt, act_, {});
  }

  // What is chosen and not signed is kept by nothing.
  bool AsksToLeave() override {
    if (!Chose()) return false;
    Ask({.title = Loc("team_rules_discard_title"),
         .text = Loc("team_right_discard_body"),
         .action = {.label = Loc("programs_discard"),
                    .run =
                        [this] {
                          if (canGoBack()) context().back();
                        },
                    .danger = true}});
    return true;
  }

 private:
  // A tick that isn't signed. rights_moved is false while no person or no right is chosen
  // yet, and what was chosen by then is lost all the same.
  bool Chose() const {
    if (!shown_) return false;
    const auto differs = [](const auto& row) { return row.on != row.chosen; };
    const auto& rights = ValuesOf(shown_->rights);
    const auto& people = ValuesOf(shown_->right_holders);
    return std::any_of(rights.begin(), rights.end(), differs) || std::any_of(people.begin(), people.end(), differs);
  }

  void DrawPage() {
    const bool there = shown_ && HasContent(*shown_) && shown_->role;
    Show(Items());
    page().SetFoot(there ? std::vector<kit::Action>{{.label = Loc("team_right_review"),
                                                     .run =
                                                         [this] {
                                                           Act([](const Controller& c) { c.openRightsChange(); });
                                                         },
                                                     .enabled = shown_->rights_moved}}
                         : std::vector<kit::Action>{});
  }

  std::vector<kit::Item> Items() {
    std::vector<kit::Item> items;
    const Snapshot* snapshot = shown_ ? &*shown_ : nullptr;
    items.push_back(ReadItem(snapshot, PolicyReadWords(snapshot ? snapshot->read : std::nullopt)));
    if (!snapshot || !HasContent(*snapshot)) return items;
    if (!snapshot->role) {
      items.push_back(MessageItem("gone", Loc("team_role_gone")));
      return items;
    }
    items.push_back(NoteItem("halves", Loc("team_own_role_halves")));
    kit::Group rights;
    for (const Right& right : ValuesOf(snapshot->rights)) {
      const hstring name = RightName(right.right_id);
      if (name.empty()) continue;
      rights.rows.push_back(
          {.key = "right-" + right.right_id,
           .title = name,
           .whole = true,
           .supporting = RightReason(right.reason_id),
           .end = kit::End::Switch(right.chosen,
                                   [this, id = right.right_id](bool on) {
                                     Act([id, on](const Controller& c) { c.setRight(id, on); });
                                   }),
           .enabled = right.reason_id.empty()});
    }
    items.push_back({.key = "rights", .part = std::move(rights)});
    items.push_back({.key = "holders-title", .part = kit::SectionTitle{Loc("team_right_holders")}});
    AddHolders(items, ValuesOf(snapshot->right_holders));
    return items;
  }

  // The sdk gives everybody, so the page looks among them and draws a part at a time.
  void AddHolders(std::vector<kit::Item>& items, const std::vector<RightHolder>& holders) {
    if (kSmallListRowCount < holders.size() || !query_.empty()) {
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("team_people_search"),
                                           .query = winrt::to_hstring(query_),
                                           .changed = [this](std::string words) {
                                             query_ = std::move(words);
                                             shownCount_ = kSmallListRowCount;
                                             DrawPage();
                                           }}});
    }
    kit::Group group;
    size_t found = 0;
    for (const RightHolder& holder : holders) {
      if (!Matches(holder)) continue;
      if (++found <= shownCount_) group.rows.push_back(HolderRow(holder));
    }
    if (group.rows.empty()) {
      items.push_back(MessageItem("nobody", holders.empty() ? Loc("team_role_empty") : Loc("bot_agents_no_match")));
      return;
    }
    items.push_back({.key = "holders", .part = std::move(group)});
    if (shownCount_ < found) {
      items.push_back({.key = "more",
                       .part = kit::Actions{.actions = std::vector<kit::Action>{{.label = Loc("bot_run_show_more"),
                                                                                 .run = [this] {
                                                                                   shownCount_ += kSmallListRowCount;
                                                                                   DrawPage();
                                                                                 }}}}});
    }
  }

  // By address, or by the start of the id that stands for one.
  bool Matches(const RightHolder& holder) const {
    const auto lower = [](std::string text) {
      std::transform(text.begin(), text.end(), text.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      return text;
    };
    const std::string words = lower(query_);
    return words.empty() || lower(holder.email).find(words) != std::string::npos ||
           lower(holder.member_id).rfind(words, 0) == 0;
  }

  kit::Row HolderRow(const RightHolder& holder) {
    hstring state;
    if (holder.has_access_only) state = Loc("team_right_access_only");
    // what was signed for one who left the role counts until it is taken
    if (holder.on && !holder.in_role) state = Loc("team_right_left_role");
    return {.key = "holder-" + holder.member_id,
            .title = PersonName(holder.email),
            .whole = true,
            .supporting = FactsLine({MeWords(holder.me), PersonId(holder.email, holder.member_id), state,
                                     RightReason(holder.reason_id)}),
            .end = kit::End::Switch(holder.chosen,
                                    [this, id = holder.member_id](bool on) {
                                      Act([id, on](const Controller& c) { c.setRightHolder(id, on); });
                                    }),
            // what somebody has can still be taken from them
            .enabled = holder.reason_id.empty() || holder.on || holder.chosen};
  }

  // Who gets and who loses what: that is what the admin signs.
  void DrawChange() {
    if (!shown_ || !shown_->rights_change) {
      change_.Close();
      return;
    }
    const RightsChange& change = *shown_->rights_change;
    const std::string& step = change.state_id;
    const int64_t id = change.id;
    const bool done = step == urnet::SidecarTeamStepDone;
    const bool failed = step == urnet::SidecarTeamStepFailed;
    const bool sending = step == urnet::SidecarTeamStepSending;
    const bool asked = sending || step == urnet::SidecarTeamStepConfirm;
    kit::Group people = RightsRows(change.people);
    kit::Group role = RoleRightsRows(shown_->role ? shown_->role->name : std::string(), change);
    // nobody signs what the page can't say, or for nothing
    const bool says = SaysRightsChange(change);
    kit::Action act;
    if (!done && !failed) {
      act = {.label = Loc("change"),
             .run = [this, id] { Act([id](const Controller& c) { c.confirmRightsChange(id); }); },
             .enabled = step == urnet::SidecarTeamStepConfirm && says,
             .busy = sending,
             .agrees = true};
    }
    SheetParts parts = ActParts(Loc("team_right_change"), std::move(act));
    if (done) {
      AddSigned(parts.items, change.signature_id, Loc("team_right_done"), change.ends_millis);
      if (change.needs_owner) parts.items.push_back(WordsItem("owner", Loc("team_sign_owner_needed")));
    } else if (failed) {
      AddSaid(parts.items, "failed", SigningRefusal(change.error_id, change.presence_id), kit::Tone::Danger);
    } else if (!asked) {
      parts.items.push_back({.key = "reading", .part = kit::Read{.skeletonRowCount = 3}});
    } else {
      if (!role.rows.empty()) parts.items.push_back({.key = "role", .part = std::move(role)});
      if (!people.rows.empty()) parts.items.push_back({.key = "people", .part = std::move(people)});
      if (!says) parts.items.push_back(WordsItem("not-shown", Loc("team_change_not_shown")));
      if (shown_->role) AddFollowsGroup(parts.items, NameText(shown_->role->name), change.follows_group);
      AddSignatures(parts.items, change.signatures_needed, change.replaces_waiting);
      if (change.needs_owner) parts.items.push_back(WordsItem("owner", Loc("team_sign_owner_needed")));
      parts.asked = AskedBy(change, {"state_id", "error_id", "error_message", "presence_id"});
    }
    change_.Show(root(), context(), std::move(parts),
                 [this, id] { Act([id](const Controller& c) { c.cancelRightsChange(id); }); });
  }

  std::optional<Snapshot> shown_;
  const ActsOn<Controller> act_ = [this](std::function<void(const Controller&)> act) { Act(std::move(act)); };
  std::string query_;
  size_t shownCount_ = kSmallListRowCount;
  // last, so they close while what they draw still stands
  SheetSlot change_;
  SheetSlot turnOn_;
};

// ---- to look at with no account ------------------------------------------------

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  OwnRole role;
  role.key = "own:support";
  role.name = "Support";
  role.for_people = true;
  role.range_size = 256;
  role.range_sizes = std::vector<int64_t>{16, 256, 4'096};
  snapshot.role = std::move(role);
  snapshot.draft = urnet::SidecarTeamRulesDraftState{};
  std::vector<Right> rights(6);
  constexpr const char* kIds[] = {"read", "policy", "devices", "people", "keys", "billing"};
  for (size_t i = 0; i < rights.size(); ++i) rights[i].right_id = kIds[i];
  rights[0].on = rights[0].chosen = rights[2].on = rights[2].chosen = true;
  rights[0].reason_id = "needs_read";
  rights[5].reason_id = "not_yours";
  snapshot.rights = std::move(rights);
  std::vector<RightHolder> holders(3);
  constexpr const char* kPeople[] = {"ana@northwind.example", "lee@northwind.example", "kim@northwind.example"};
  for (size_t i = 0; i < holders.size(); ++i) {
    holders[i].member_id = std::to_string(i + 1);
    holders[i].email = kPeople[i];
    holders[i].in_role = i != 2;
    holders[i].on = holders[i].chosen = i != 1;
  }
  holders[1].has_access_only = true;
  snapshot.right_holders = std::move(holders);
  return snapshot;
}

Snapshot SampleRightsChange(const char* step) {
  Snapshot snapshot = Sample();
  snapshot.right_holders->at(1).chosen = true;
  snapshot.rights->at(3).chosen = true;
  snapshot.rights_moved = true;
  RightsChange change;
  change.id = 1;
  change.state_id = step;
  change.signatures_needed = 2;
  change.replaces_waiting = true;
  change.follows_group = "Design";
  change.signature_id = urnet::SidecarTeamSignatureProposed;
  change.ends_millis = 1'798'000'000'000;
  change.error_id = "presence";
  std::decay_t<decltype(*change.people)> people(1);
  people[0].member_id = "2";
  people[0].email = "lee@northwind.example";
  people[0].role_id = urnet::SidecarTeamRoleMember;
  people[0].gains = std::vector<std::string>{"read", "devices", "people"};
  change.people = std::move(people);
  change.rights_before = std::vector<std::string>{"read", "devices"};
  change.rights_after = std::vector<std::string>{"read", "devices", "people"};
  snapshot.rights_change = std::move(change);
  return snapshot;
}

Snapshot SampleTurnOn() {
  Snapshot snapshot = Sample();
  snapshot.role.reset();
  TurnOn turnOn;
  turnOn.id = 1;
  turnOn.state_id = urnet::SidecarTeamStepConfirm;
  urnet::SidecarTeamAccessSubject device;
  device.device_id = "1";
  device.device_name = "Studio";
  device.email = "ana@northwind.example";
  turnOn.devices = urnet::SidecarTeamAccessSubjectList{std::move(device)};
  turnOn.device_count = 4;
  snapshot.turn_on = std::move(turnOn);
  return snapshot;
}

}  // namespace

void AddTeamOwnRole(Areas& areas) {
  areas.AddScreen(kTeamOwnRole, MakesScreen<TeamOwnRoleScreen>());
  areas.AddScreen(kTeamRights, MakesScreen<TeamRightsScreen>());
  const auto add = [&areas](const char* name, Areas::Factory make, const char* page, const char* key) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = std::move(make),
                            .at = {{kTeam, ""}, {kTeamRoles, ""}, {page, key}}});
  };
  add("team-own-role", MakesSample<TeamOwnRoleScreen>(Sample()), kTeamOwnRole, "own:support");
  Snapshot taken = Sample();
  taken.role->name = "Admin";
  taken.role->name_error_id = "taken";
  taken.draft->edit_count = 1;
  taken.draft->review_reason_id = urnet::SidecarTeamNotOffline;
  add("team-own-role-taken", MakesSample<TeamOwnRoleScreen>(std::move(taken)), kTeamOwnRole, "own:support");
  add("team-own-role-turn-on", MakesSample<TeamOwnRoleScreen>(SampleTurnOn()), kTeamOwnRole, "");
  add("team-rights", MakesSample<TeamRightsScreen>(Sample()), kTeamRights, "own:support");
  add("team-rights-change", MakesSample<TeamRightsScreen>(SampleRightsChange(urnet::SidecarTeamStepConfirm)),
      kTeamRights, "own:support");
  // nobody has the role's rights yet
  Snapshot alone = SampleRightsChange(urnet::SidecarTeamStepConfirm);
  alone.right_holders.reset();
  alone.rights_change->people.reset();
  add("team-rights-change-alone", MakesSample<TeamRightsScreen>(std::move(alone)), kTeamRights, "own:support");
  add("team-rights-signed", MakesSample<TeamRightsScreen>(SampleRightsChange(urnet::SidecarTeamStepDone)),
      kTeamRights, "own:support");
  add("team-rights-refused", MakesSample<TeamRightsScreen>(SampleRightsChange(urnet::SidecarTeamStepFailed)),
      kTeamRights, "own:support");
}

}  // namespace urnw::sidecar::account
