// The Team's roles (TM5), and one role's page (TM6): who has a role, what it reaches and
// what it manages, as the policy that the Team signed has them. The policy's groups of
// people and tags of devices have a page like it, and are never called roles. A role of
// the Team's own is written on pages of its own (TeamOwnRoleScreen.cpp), and who is in a
// group on another (TeamGroupScreen.cpp).
//
// Names, notes and what a rule names come from whoever wrote the policy: they stand as
// they are, never as the app's own words.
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

using Controller = urnet::SidecarTeamRolesViewController;
using Snapshot = urnet::SidecarTeamRolesSnapshot;
using Role = urnet::SidecarTeamAccessRoleRow;
// the Team's own roles are written with another controller, which has the draft too
using EditController = urnet::SidecarTeamRoleEditViewController;
using EditSnapshot = std::decay_t<decltype(*std::declval<EditController>().getSnapshot())>;
using RolePage = urnet::SidecarTeamAccessRolePage;
using Rule = urnet::SidecarTeamAccessRuleRow;
using Holder = urnet::SidecarTeamAccessHolderRow;
using kit::hstring;
using pages::Loc;

// How many rows stand without a search over them.
constexpr size_t kSmallListRowCount = 100;

bool IsGroup(const Role& role) { return role.kind_id == urnet::SidecarTeamAccessGroup; }
bool IsTag(const Role& role) { return role.kind_id == urnet::SidecarTeamAccessTag; }
// a role that the Team made itself
bool IsOwn(const Role& role) { return role.kind_id == "own"; }

// Segoe Fluent's Add
constexpr const wchar_t* kGlyphAdd = L"\xE710";

// ---- words ----

hstring RoleName(const Role& role) {
  return role.kind_id == urnet::SidecarTeamAccessBuiltIn ? TeamRole(role.role_id) : NameText(role.name);
}

hstring RoleFacts(const Role& role) {
  std::vector<hstring> facts;
  // what the draft does with it comes first
  facts.push_back(MarkWords(role.mark_id));
  if (IsTag(role)) facts.push_back(Loc("team_role_tag"));
  facts.push_back(IsTag(role) ? SayCount("team_roles_devices", role.device_count, role.device_count)
                              : SayCount("burner_group_people", role.person_count, role.person_count));
  facts.push_back(SayCount("team_roles_rule_count", role.rule_count, role.rule_count));
  if (role.directory) facts.push_back(Loc("team_role_directory"));
  return FactsLine(facts);
}

// What a role manages, "" for one that this version of the app doesn't know.
hstring ManagesWords(const std::string& id) {
  if (id == urnet::SidecarTeamManagesPeople) return Loc("team_people");
  if (id == urnet::SidecarTeamManagesDevices) return Loc("devices");
  if (id == urnet::SidecarTeamManagesAccessRules) return Loc("team_scope_policy");
  if (id == urnet::SidecarTeamManagesAuthKeys) return Loc("team_auth_keys");
  if (id == urnet::SidecarTeamManagesSignIn) return Loc("team_identity_provider");
  if (id == urnet::SidecarTeamManagesDomains) return Loc("team_custom_domain");
  if (id == urnet::SidecarTeamManagesBilling) return Loc("team_billing");
  if (id == urnet::SidecarTeamManagesAuditLog) return Loc("team_audit_log");
  if (id == urnet::SidecarTeamManagesAuditSending) return Loc("team_webhooks");
  if (id == urnet::SidecarTeamManagesDeletion) return Loc("team_delete_action");
  return {};
}

hstring DeviceStateWords(const std::string& id) {
  if (id.empty()) return {};
  if (id == urnet::SidecarTeamAccessDeviceSuspended) return Loc("bridge_device_suspended");
  if (id == urnet::SidecarTeamAccessDeviceParked) return Loc("waiting_for_approval");
  if (id == urnet::SidecarTeamAccessDeviceExpired) return Loc("claim_expired");
  return Loc("sidecar_state_unavailable");
}

// ---- rows ----

// When a rule counts, and what its writer noted.
std::vector<hstring> RuleNotes(const Rule& rule) {
  std::vector<hstring> notes;
  if (rule.kind_id == urnet::SidecarTeamAccessRuleRequest) notes.push_back(Loc("team_role_rule_request"));
  if (rule.expired) {
    notes.push_back(Loc("claim_expired"));
  } else if (0 < rule.expires_millis) {
    notes.push_back(FactsLine({Loc("expires"), DateTimeText(rule.expires_millis)}));
  }
  if (!rule.note.empty()) notes.push_back(NameText(rule.note));
  return notes;
}

// One rule: what it reaches, by which ports, and under which conditions.
kit::Row RuleRow(const Rule& rule) {
  hstring lines = Selectors(rule.to);
  const auto add = [&lines](const hstring& line) {
    if (!line.empty()) lines = lines.empty() ? line : lines + L"\n" + line;
  };
  add(FactsLine({Selectors(rule.allow), Selectors(rule.ports)}));
  for (const hstring& note : RuleNotes(rule)) add(note);
  return {.key = "rule-" + rule.key, .title = RuleTitle(rule), .whole = true, .supporting = lines};
}

kit::Row HolderRow(const Holder& holder) {
  if (holder.is_person) {
    return {.key = holder.key,
            .title = PersonName(holder.email),
            .supporting = FactsLine(
                {holder.me ? Loc("team_people_you") : hstring{}, PersonId(holder.email, holder.member_id),
                 0 < holder.device_count
                     ? SayCount("team_roles_devices", holder.device_count, holder.device_count)
                     : hstring{},
                 !holder.in_team    ? Loc("team_role_not_in_team")
                 : !holder.in_force ? Loc("team_role_not_in_force")
                                    : hstring{}})};
  }
  return {.key = holder.key,
          .title = holder.device_name.empty() ? ShortId(holder.device_id) : NameText(holder.device_name),
          .supporting = FactsLine({NameText(holder.address), NameText(holder.email),
                                   holder.ephemeral ? Loc("team_role_temporary_device") : hstring{},
                                   DeviceStateWords(holder.state_id)})};
}

class TeamRolesScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TeamRolesScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("team_roles")),
        list_(Loc("team_roles"), Loc("team_failed"),
              {.row = [this](const Role& role) { return RowOf(role); },
               // the Team's groups and tags are no roles, so they stand under words of
               // their own
               .group = [](const Role& role) { return IsTag(role) ? urnet::SidecarTeamAccessGroup : role.kind_id; },
               .title = [this](const Role& role) {
                 if (IsGroup(role) || IsTag(role)) return Loc("team_roles_policy_groups");
                 if (IsOwn(role)) return Loc("team_own_roles");
                 // alone at the top, the roles that every Team has need no heading
                 return HasOwn() ? Loc("team_roles_built_in") : hstring{};
               }},
              {.loadOlder = [this] { Act([](const Controller& c) { c.loadOlder(); }); }}),
        holders_(Loc("team_role_people"), Loc("team_failed"), {.row = HolderRow},
                 {.loadOlder = [this] { Act([](const Controller& c) { c.loadOlderHolders(); }); }}) {
    SetBody(draft_.root());
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamRolesViewController(api); });
    edit_ = &Hold<EditController, EditSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return sidecar.openTeamRoleEditViewController(api);
        },
        [this](const EditSnapshot* now) { DrawEdit(now); });
  }

  // For a preview: what the second controller has.
  void ShowEditSample(const EditSnapshot& sample) { DrawEdit(&sample); }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional<Snapshot>{*snapshot} : std::nullopt;
    if (shown_) {
      // a snapshot has only what changed since the last one: each is taken here, once, also
      // while no role is open
      list_.Show(shown_->list, shown_->rows);
      holders_.Show(shown_->holders, shown_->holder_rows);
    }
    list_.ShowHead(HeadOf(snapshot));
    DrawRole(snapshot);
  }
  void Mark(const std::string& rowKey) override { list_.Mark(rowKey); }

 private:
  // ---- the Team's own roles ----

  bool CanEdit() const { return edits_ && edits_->edit_reason_id.empty(); }
  void ActEdit(std::function<void(const EditController&)> act) {
    if (edit_) edit_->Act(std::move(act));
  }

  // The plus in the bar and the policy's one draft, which a role is saved with.
  void DrawEdit(const EditSnapshot* now) {
    edits_ = now ? std::optional<EditSnapshot>{*now} : std::nullopt;
    page().SetAction(CanEdit() ? std::optional<kit::Action>(
                                     kit::Action{.label = Loc("team_own_role_new"),
                                                 .run = [this] { context().open({kTeamOwnRole, ""}); },
                                                 .glyph = kGlyphAdd})
                               : std::nullopt);
    page().SetFoot(draft_.Show(
        edits_ ? edits_->draft : std::nullopt,
        {.discard = [this] {
           Ask(DiscardQuestion([this] { ActEdit([](const EditController& c) { c.discardDraft(); }); }));
         },
         .review = [this] { ActEdit([](const EditController& c) { c.review(); }); }}));
    if (edits_ && edits_->change) {
      review_.Show(root(), context(), ReviewSheet(*edits_->change, reviews_), [this, id = edits_->change->id] {
        ActEdit([id](const EditController& c) { c.closeChange(id); });
      });
    } else {
      review_.Close();
    }
    // the open role's menu, and why it can't be removed
    DrawRole(shown_ ? &*shown_ : nullptr);
  }

  // What can be done with a role of the Team's own.
  std::vector<kit::Action> MenuOf(const Role& role) {
    if (!IsOwn(role) || !CanEdit()) return {};
    if (role.mark_id == urnet::SidecarTeamRulesMarkRemoved) {
      return {{.label = Loc("burner_undo"), .run = [this, key = role.key] {
                 ActEdit([key](const EditController& c) {
                   c.openRole(key);
                   c.restoreRole();
                 });
               }}};
    }
    return {{.label = Loc("programs_edit"), .run = [this, key = role.key] { context().open({kTeamOwnRole, key}); }},
            // it goes into the draft, which is reviewed and can be thrown away
            {.label = Loc("team_own_role_remove"),
             .run =
                 [this, key = role.key] {
                   removing_ = key;
                   ActEdit([key](const EditController& c) {
                     c.openRole(key);
                     c.removeRole();
                   });
                 },
             .danger = true}};
  }

  // ---- the list ----

  // Whether the Team has roles of its own, by the rows held and not by those that changed.
  bool HasOwn() const {
    for (size_t i = 0; i < list_.count(); ++i) {
      if (IsOwn(list_.At(i))) return true;
    }
    return false;
  }

  std::vector<kit::Item> HeadOf(const Snapshot* snapshot) {
    std::vector<kit::Item> items;
    const bool shown = snapshot && HasContent(*snapshot);
    if (shown && (!snapshot->query.empty() || kSmallListRowCount < list_.count())) {
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("team_roles_search"),
                                           .query = winrt::to_hstring(snapshot->query),
                                           .changed = [this](std::string words) {
                                             Act([words = std::move(words)](const Controller& c) {
                                               c.setQuery(words);
                                             });
                                           }}});
    }
    items.push_back(ReadItem(snapshot, PolicyReadWords(snapshot ? snapshot->read : std::nullopt)));
    if (!shown) return items;
    if (!snapshot->query.empty()) {
      if (list_.count() == 0) items.push_back(MessageItem("no-match", Loc("bot_agents_no_match")));
      return items;
    }
    if (snapshot->addresses) items.push_back(AddressRows(*snapshot->addresses));
    if (!snapshot->has_policy) items.push_back(NoteItem("default", Loc("team_roles_default_policy")));
    return items;
  }

  static kit::Item AddressRows(const urnet::SidecarTeamAddresses& addresses) {
    return {.key = "addresses",
            .part = kit::Group{std::vector<kit::Row>{
                {.key = "block",
                 .title = Loc("team_roles_block"),
                 .supporting = Say("team_roles_block_taken", addresses.taken_count, addresses.device_limit),
                 .end = kit::End::Value(NameText(addresses.block))},
                {.key = "services",
                 .title = Loc("team_roles_block_services"),
                 .end = kit::End::Value(NameText(addresses.services))}}}};
  }

  kit::Row RowOf(const Role& role) {
    return {.key = role.key,
            .title = RoleName(role),
            .supporting = RoleFacts(role),
            .end = kit::End::Go(),
            .press = [this, key = role.key] { Act([key](const Controller& c) { c.openRole(key); }); }};
  }

  // ---- one role ----

  void DrawRole(const Snapshot* snapshot) {
    if (!snapshot || !snapshot->role) {
      CloseInner();
      return;
    }
    const RolePage& page = *snapshot->role;
    // one that the policy lost while its page is open keeps the name it had
    if (page.row) openName_ = RoleName(*page.row);
    OpenInner(page.key, openName_, [this] { Act([](const Controller& c) { c.closeRole(); }); }, holders_.root());
    inner().SetMenu(page.row ? MenuOf(*page.row) : std::vector<kit::Action>{});
    holders_.ShowHead(page.row ? RoleHead(page, *page.row, snapshot->holder_query)
                               : std::vector<kit::Item>{MessageItem("gone", Loc("team_role_gone"))});
  }

  std::vector<kit::Item> RoleHead(const RolePage& page, const Role& role, const std::string& query) {
    std::vector<kit::Item> items;
    if (removing_ == role.key && edits_ && edits_->error_id == "has_rights") {
      items.push_back(MessageItem("has-rights", Loc("team_own_role_has_rights"),
                                  kit::Action{.label = Loc("team_right_holders"), .run = [this, key = role.key] {
                                                context().open({kTeamRights, key});
                                              }}));
    }
    if (role.range_id == "range") {
      items.push_back({.key = "range",
                       .part = kit::Group{std::vector<kit::Row>{
                           {.key = "range",
                            .title = Loc("team_roles_range"),
                            .supporting = Say("team_roles_block_taken", role.range_taken, role.range_size),
                            .end = kit::End::Value(NameText(role.range))}}}});
    }
    if (role.range_id == urnet::SidecarTeamRangeNone) {
      items.push_back({.key = "range",
                       .part = kit::Facts{{kit::Fact{Loc("team_roles_range"), Loc("team_roles_range_none")}}}});
    }
    if (role.directory) items.push_back(NoteItem("directory", Loc("team_role_directory")));
    AddRules(items, page, role);
    if (IsOwn(role)) {
      // the half that Owners and Admins sign has a page of its own
      const hstring rights = RightNames(page.manages);
      items.push_back({.key = "rights-card",
                       .part = kit::Group{std::vector<kit::Row>{
                           {.key = kTeamRights,
                            .title = Loc("team_role_manages"),
                            .supporting = rights,
                            .end = kit::End::Go(rights.empty() ? Loc("none") : hstring{}),
                            .press = [this, key = role.key] { context().open({kTeamRights, key}); }}}}});
    } else {
      AddLine(items, "manages", Loc("team_role_manages"), ManagedBy(page));
    }
    AddLine(items, "owners", Loc("team_role_tag_owners"), Selectors(page.owners));
    if (page.can_follow) {
      items.push_back({.key = "follows",
                       .part = kit::Group{{{.key = kTeamGroupRoles,
                                            .title = Loc("team_groups_follow"),
                                            .end = kit::End::Go(),
                                            .press = [this] { context().open({kTeamGroupRoles, ""}); }}}}});
    }
    items.push_back({.key = "holders-title",
                     .part = kit::SectionTitle{IsTag(role)     ? Loc("team_role_tag_devices")
                                               : IsGroup(role) ? Loc("team_role_group_people")
                                                               : Loc("team_role_people")}});
    // a group's people are changed on a page of their own, in the policy's one draft
    if ((IsGroup(role) || IsOwn(role)) && !role.directory && CanEdit() &&
        role.mark_id != urnet::SidecarTeamRulesMarkRemoved) {
      items.push_back({.key = "group-card",
                       .part = kit::Group{std::vector<kit::Row>{
                           {.key = kTeamGroup,
                            .title = Loc("team_group_edit"),
                            .end = kit::End::Go(),
                            .press = [this, key = role.key] { context().open({kTeamGroup, key}); }}}}});
    }
    if (!query.empty() || kSmallListRowCount < holders_.count()) {
      items.push_back({.key = "holder-search",
                       .part = kit::Search{.name = Loc("team_people_search"),
                                           .query = winrt::to_hstring(query),
                                           .changed = [this](std::string words) {
                                             Act([words = std::move(words)](const Controller& c) {
                                               c.setHolderQuery(words);
                                             });
                                           }}});
    }
    if (holders_.count() == 0) {
      items.push_back(NoteItem("nobody", !query.empty()  ? Loc("bot_agents_no_match")
                                         : IsTag(role)   ? Loc("team_role_tag_empty")
                                         : IsGroup(role) ? Loc("team_role_group_empty")
                                                         : Loc("team_role_empty")));
    }
    return items;
  }

  static hstring ManagedBy(const RolePage& page) {
    std::vector<hstring> names;
    for (const std::string& id : ValuesOf(page.manages)) names.push_back(ManagesWords(id));
    return FactsLine(names);
  }

  // One card with a line under its title, or nothing.
  static void AddLine(std::vector<kit::Item>& items, const std::string& key, const hstring& title,
                      const hstring& line) {
    if (line.empty()) return;
    items.push_back({.key = key + "-title", .part = kit::SectionTitle{title}});
    items.push_back({.key = key, .part = kit::Group{{{.key = key, .title = line, .whole = true}}}});
  }

  void AddRules(std::vector<kit::Item>& items, const RolePage& page, const Role& role) {
    items.push_back({.key = "rules-title", .part = kit::SectionTitle{Loc("approval_field_reaches")}});
    kit::Group group;
    for (const Rule& rule : ValuesOf(page.rules)) group.rows.push_back(RuleRow(rule));
    const auto shown = static_cast<int64_t>(group.rows.size());
    if (shown == 0) {
      items.push_back(NoteItem("no-rules", Loc("team_role_no_rules")));
      return;
    }
    if (shown < role.rule_count) {
      group.rows.push_back({.key = "all-rules",
                            .title = Loc("bot_agents_show_all"),
                            .end = kit::End::Go(),
                            .press = [this, key = role.key] { context().open({kTeamRules, key}); }});
    }
    items.push_back({.key = "rules", .part = std::move(group)});
    if (shown < role.rule_count) {
      items.push_back(NoteItem("rules-shown", Say("team_role_rules_shown", shown, role.rule_count)));
    }
  }

  std::optional<Snapshot> shown_;
  RowList<Role> list_;
  // who or what has the role whose page is open
  RowList<Holder> holders_;
  DraftBody draft_{list_.root()};
  ControllerHolder<EditController, EditSnapshot>* edit_ = nullptr;
  std::optional<EditSnapshot> edits_;
  const ReviewActs reviews_ = ReviewActsOf<EditController>(
      [this](std::function<void(const EditController&)> act) { ActEdit(std::move(act)); });
  // the role that was last to be removed
  std::string removing_;
  // the name of the role whose page is open
  hstring openName_;
  // last, so it closes while what it draws still stands
  SheetSlot review_;
};

// ---- to look at with no account ------------------------------------------------

Role SampleRole(const char* key, const char* kind, const char* name, int64_t people, int64_t devices, int64_t rules) {
  Role role;
  role.key = key;
  role.kind_id = kind;
  (role.kind_id == urnet::SidecarTeamAccessBuiltIn ? role.role_id : role.name) = name;
  role.person_count = people;
  role.device_count = devices;
  role.rule_count = rules;
  role.range_id = urnet::SidecarTeamRangeNone;
  return role;
}

Snapshot Sample() {
  constexpr const char* kBuiltIn = urnet::SidecarTeamAccessBuiltIn;
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.has_policy = true;
  snapshot.addresses = urnet::SidecarTeamAddresses{};
  snapshot.addresses->block = "100.80.0.0/16";
  snapshot.addresses->services = "100.80.0.0/24";
  snapshot.addresses->device_limit = 65'280;
  snapshot.addresses->taken_count = 41;
  urnet::SidecarTeamAccessRoleRowList roles = {
      SampleRole("owner", kBuiltIn, urnet::SidecarTeamRoleOwner, 1, 3, 1),
      SampleRole("admin", kBuiltIn, urnet::SidecarTeamRoleAdmin, 2, 5, 1),
      SampleRole("member", kBuiltIn, urnet::SidecarTeamRoleMember, 20, 33, 2),
      SampleRole("group:design", urnet::SidecarTeamAccessGroup, "group:design", 6, 9, 2),
      SampleRole("tag:db", urnet::SidecarTeamAccessTag, "tag:db", 0, 3, 0)};
  roles[3].directory = true;
  SampleRows(snapshot.list, snapshot.rows, std::move(roles));
  return snapshot;
}

Rule SampleRule(const char* key, int64_t number, const char* name, urnet::StringList to, urnet::StringList ports) {
  Rule rule;
  rule.key = key;
  rule.kind_id = urnet::SidecarTeamAccessRuleGrant;
  rule.number = number;
  rule.name = name;
  rule.to = std::move(to);
  rule.ports = std::move(ports);
  return rule;
}

// The page of row `at`, with its holders.
Snapshot SampleOpen(size_t at) {
  Snapshot snapshot = Sample();
  RolePage page;
  page.row = (*snapshot.rows)[at];
  page.key = page.row->key;
  if (page.row->role_id == urnet::SidecarTeamRoleAdmin) {
    page.manages = urnet::StringList{urnet::SidecarTeamManagesPeople, urnet::SidecarTeamManagesDevices,
                                     urnet::SidecarTeamManagesAccessRules, urnet::SidecarTeamManagesAuthKeys};
  }
  if (IsTag(*page.row)) page.owners = urnet::StringList{"group:design"};
  if (0 < page.row->rule_count) {
    urnet::SidecarTeamAccessRuleRowList rules{SampleRule("1", 1, "db-for-design", {"tag:db"}, {"5432"})};
    if (1 < page.row->rule_count) {
      rules.push_back(SampleRule("2", 4, "", {"tag:web"}, {"80", "443"}));
      rules.back().kind_id = urnet::SidecarTeamAccessRuleRequest;
    }
    page.rules = std::move(rules);
  }
  snapshot.role = std::move(page);
  urnet::SidecarTeamAccessHolderRowList holders(2);
  holders[0].key = "1";
  holders[1].key = "2";
  if (IsTag(*snapshot.role->row)) {
    holders[0].device_name = "db-1";
    holders[0].address = "100.80.1.7";
    holders[1].device_name = "db-2";
    holders[1].ephemeral = true;
    holders[1].state_id = urnet::SidecarTeamAccessDeviceSuspended;
  } else {
    holders[0].is_person = holders[0].me = holders[0].in_team = holders[0].in_force = true;
    holders[0].email = "sam@northwind.example";
    holders[0].device_count = 2;
    holders[1].is_person = holders[1].in_team = true;
    holders[1].email = "ana@northwind.example";
  }
  SampleRows(snapshot.holders, snapshot.holder_rows, std::move(holders));
  return snapshot;
}

}  // namespace

void AddTeamRoles(Areas& areas) {
  areas.AddScreen(kTeamRoles, MakesScreen<TeamRolesScreen>());
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<TeamRolesScreen>(std::move(sample)),
                            .at = {{kTeam, ""}, {kTeamRoles, ""}}});
  };
  add("team-roles", Sample());
  Snapshot plain = Sample();
  plain.has_policy = false;
  plain.rows->resize(3);
  SampleRows(plain.list, plain.rows, *plain.rows);
  add("team-roles-default", std::move(plain));
  const auto refused = [&add](const char* name, const char* error) {
    Snapshot sample;
    sample.read = SampleRead("unavailable");
    sample.read->error_id = error;
    add(name, std::move(sample));
  };
  refused("team-roles-not-held", urnet::SidecarTeamAccessNotHeld);
  refused("team-roles-upgrade", urnet::SidecarTeamAccessUpgrade);
  refused("team-roles-forked", urnet::SidecarTeamAccessForked);
  const auto edits = [&areas](const char* name, Snapshot sample, const char* error = "") {
    EditSnapshot edit;
    edit.draft = urnet::SidecarTeamRulesDraftState{};
    edit.draft->edit_count = 1;
    edit.error_id = error;
    areas.AddPreview(name, {.section = Section::Account,
                            .detail =
                                [sample = std::move(sample), edit](const ScreenContext& context) {
                                  auto screen = std::make_shared<TeamRolesScreen>(context);
                                  screen->ShowSample(sample);
                                  screen->ShowEditSample(edit);
                                  return screen;
                                },
                            .at = {{kTeam, ""}, {kTeamRoles, ""}}});
  };
  Snapshot own = Sample();
  auto ownRoles = *own.rows;
  ownRoles.insert(ownRoles.begin(), {SampleRole("own:support", "own", "Support", 4, 0, 2),
                                     SampleRole("own:build", "own", "Build", 0, 3, 1)});
  ownRoles[0].range_id = "range";
  ownRoles[0].range = "100.80.16.0/24";
  ownRoles[0].range_size = 256;
  ownRoles[0].range_taken = 4;
  ownRoles[1].mark_id = urnet::SidecarTeamRulesMarkAdded;
  SampleRows(own.list, own.rows, std::move(ownRoles));
  edits("team-roles-own", own);
  RolePage support;
  support.row = own.rows->front();
  support.key = support.row->key;
  support.manages = urnet::StringList{"read", "devices"};
  own.role = std::move(support);
  edits("team-role-own", std::move(own), "has_rights");
  add("team-role", SampleOpen(1));
  add("team-role-group", SampleOpen(3));
  add("team-role-tag", SampleOpen(4));
  Snapshot gone = SampleOpen(3);
  gone.role->row.reset();
  add("team-role-gone", std::move(gone));
}

}  // namespace urnw::sidecar::account
