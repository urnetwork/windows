// The Team's roles (TM5), and one role's page (TM6): who has a role, what it reaches and
// what it manages, as the policy that the Team signed has them. The policy's groups of
// people and tags of devices have a page like it, and are never called roles. Nothing
// here changes any of it.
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
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/RowList.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamRolesViewController;
using Snapshot = urnet::SidecarTeamRolesSnapshot;
using Role = urnet::SidecarTeamAccessRoleRow;
using RolePage = urnet::SidecarTeamAccessRolePage;
using Rule = urnet::SidecarTeamAccessRuleRow;
using Holder = urnet::SidecarTeamAccessHolderRow;
using kit::hstring;
using pages::Loc;

// How many rows stand without a search over them.
constexpr size_t kSmallListRowCount = 12;

bool IsGroup(const Role& role) { return role.kind_id == urnet::SidecarTeamAccessGroup; }
bool IsTag(const Role& role) { return role.kind_id == urnet::SidecarTeamAccessTag; }

// ---- words ----

hstring RoleName(const Role& role) {
  return role.kind_id == urnet::SidecarTeamAccessBuiltIn ? TeamRole(role.role_id) : NameText(role.name);
}

hstring RoleFacts(const Role& role) {
  std::vector<hstring> facts;
  if (IsGroup(role)) facts.push_back(Loc("approval_field_group"));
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
  if (id == urnet::SidecarTeamAccessDeviceSuspended) return Loc("connections_suspended");
  if (id == urnet::SidecarTeamAccessDeviceParked) return Loc("bot_wait_parked");
  if (id == urnet::SidecarTeamAccessDeviceExpired) return Loc("claim_expired");
  return {};
}

// Why this device can't show the policy, in the place of the common words for it.
ReadWords WordsOf(const Snapshot* snapshot) {
  ReadWords words = TeamReadWords(snapshot ? snapshot->read : std::nullopt);
  const std::string error = snapshot && snapshot->read ? snapshot->read->error_id : std::string();
  hstring why;
  if (error == urnet::SidecarTeamAccessNotHeld) why = Loc("team_roles_not_held");
  if (error == urnet::SidecarTeamAccessUpgrade) why = Loc("team_roles_upgrade");
  if (error == urnet::SidecarTeamAccessForked) why = Loc("team_roles_forked");
  if (!why.empty()) words.failed = words.unavailable = why;
  return words;
}

std::vector<hstring> NamesOf(const std::optional<urnet::StringList>& names) {
  std::vector<hstring> shown;
  for (const std::string& name : ValuesOf(names)) shown.push_back(NameText(name));
  return shown;
}

// ---- rows ----

// One rule: what it reaches, by which ports, and under which conditions.
kit::Row RuleRow(const Rule& rule) {
  hstring lines = FactsLine(NamesOf(rule.to));
  const auto add = [&lines](const hstring& line) {
    if (!line.empty()) lines = lines.empty() ? line : lines + L"\n" + line;
  };
  if (std::vector<hstring> ports = NamesOf(rule.ports); !ports.empty()) {
    ports.insert(ports.begin(), Loc("approval_field_ports"));
    add(FactsLine(ports));
  }
  add(FactsLine(NamesOf(rule.allow)));
  add(FactsLine(
      {rule.kind_id == urnet::SidecarTeamAccessRuleRequest ? Loc("team_role_rule_request") : hstring{},
       rule.expired               ? Loc("claim_expired")
       : 0 < rule.expires_millis ? Say("bot_thr_until", std::wstring{DateTimeText(rule.expires_millis)})
                                  : hstring{}}));
  add(NameText(rule.note));
  return {.key = "rule-" + rule.key,
          .title = rule.name.empty() ? Say("team_role_rule_number", rule.number) : NameText(rule.name),
          .whole = true,
          .supporting = lines};
}

kit::Row HolderRow(const Holder& holder) {
  if (holder.is_person) {
    return {.key = holder.key,
            .title = PersonName(holder.email),
            .supporting = FactsLine(
                {holder.me ? Loc("team_people_you") : hstring{}, PersonId(holder.email, holder.member_id),
                 holder.in_team ? hstring{} : Loc("team_role_not_in_team"),
                 holder.in_team && !holder.in_force ? Loc("team_role_not_in_force") : hstring{},
                 0 < holder.device_count
                     ? SayCount("team_roles_devices", holder.device_count, holder.device_count)
                     : hstring{}})};
  }
  return {.key = holder.key,
          .title = holder.device_name.empty() ? ShortId(holder.device_id) : NameText(holder.device_name),
          .supporting = FactsLine({NameText(holder.email), NameText(holder.address),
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
               // their own. A kind that a later sdk adds keeps its place in the sdk's order
               .group = [](const Role& role) { return IsTag(role) ? urnet::SidecarTeamAccessGroup : role.kind_id; },
               .title = [](const Role& role) {
                 return IsGroup(role) || IsTag(role) ? Loc("team_roles_policy_groups") : hstring{};
               }},
              {.loadOlder = [this] { Act([](const Controller& c) { c.loadOlder(); }); }}) {
    SetBody(list_.root());
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamRolesViewController(api); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (snapshot) list_.Show(snapshot->list, snapshot->rows);
    list_.ShowHead(HeadOf(snapshot));
    DrawRole(snapshot);
  }
  void Mark(const std::string& rowKey) override { list_.Mark(rowKey); }

 private:
  // ---- the list ----

  std::vector<kit::Item> HeadOf(const Snapshot* snapshot) {
    std::vector<kit::Item> items;
    const bool shown = snapshot && HasContent(*snapshot);
    if (shown && (!snapshot->query.empty() || kSmallListRowCount < list_.count())) {
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("team_roles_search"),
                                           .query = winrt::to_hstring(snapshot->query),
                                           .changed = [this](std::string query) {
                                             Act([query = std::move(query)](const Controller& c) { c.setQuery(query); });
                                           }}});
    }
    items.push_back(ReadItem(snapshot, WordsOf(snapshot)));
    if (!shown) return items;
    if (!snapshot->has_policy) items.push_back(NoteItem("default", Loc("team_roles_default_policy")));
    if (snapshot->addresses) items.push_back(AddressFacts(*snapshot->addresses));
    return items;
  }

  static kit::Item AddressFacts(const urnet::SidecarTeamAddresses& addresses) {
    return {.key = "addresses",
            .part = kit::Facts{{{Loc("team_roles_block"), NameText(addresses.block), true},
                                {Loc("team_roles_block_services"), NameText(addresses.services), true},
                                {Loc("team_roles_range"),
                                 Say("team_roles_block_taken", addresses.taken_count, addresses.device_limit)}}}};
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
      holders_.reset();
      openKey_.clear();
      return;
    }
    const RolePage& page = *snapshot->role;
    // one that the policy lost while its page is open keeps the name it had
    if (page.row) openName_ = RoleName(*page.row);
    if (openKey_ != page.key || !holders_) {
      openKey_ = page.key;
      holders_ = std::make_unique<RowList<Holder>>(
          openName_, Loc("team_failed"), RowList<Holder>::Draws{.row = HolderRow},
          RowList<Holder>::Asks{.loadOlder = [this] { Act([](const Controller& c) { c.loadOlderHolders(); }); }});
    }
    OpenInner(page.key, openName_, [this] { Act([](const Controller& c) { c.closeRole(); }); }, holders_->root());
    holders_->Show(snapshot->holders, snapshot->holder_rows);
    holders_->ShowHead(page.row ? RoleHead(page, *page.row, snapshot->holder_query)
                                : std::vector<kit::Item>{MessageItem("gone", Loc("team_role_gone"))});
  }

  std::vector<kit::Item> RoleHead(const RolePage& page, const Role& role, const std::string& query) {
    std::vector<kit::Item> items;
    kit::Facts facts;
    if (IsGroup(role)) facts.facts.push_back({Loc("approval_field_group"), NameText(role.name)});
    if (IsTag(role)) facts.facts.push_back({Loc("team_role_tag"), NameText(role.name)});
    if (role.range_id == urnet::SidecarTeamRangeNone) {
      facts.facts.push_back({Loc("team_roles_range"), Loc("team_roles_range_none")});
    }
    if (!facts.facts.empty()) items.push_back({.key = "facts", .part = std::move(facts)});
    if (role.directory) items.push_back(NoteItem("directory", Loc("team_role_directory")));

    AddNames(items, "manages", Loc("team_role_manages"), ManagedBy(page));
    AddNames(items, "owners", Loc("team_role_tag_owners"), NamesOf(page.owners));
    AddRules(items, page, role);

    items.push_back({.key = "holders-title",
                     .part = kit::SectionTitle{IsTag(role)     ? Loc("team_role_tag_devices")
                                               : IsGroup(role) ? Loc("team_role_group_people")
                                                               : Loc("team_role_people")}});
    if (!query.empty() || kSmallListRowCount < holders_->count()) {
      items.push_back({.key = "holder-search",
                       .part = kit::Search{.name = IsTag(role) ? Loc("bridge_search_devices") : Loc("team_people_search"),
                                           .query = winrt::to_hstring(query),
                                           .changed = [this](std::string text) {
                                             Act([text = std::move(text)](const Controller& c) { c.setHolderQuery(text); });
                                           }}});
    }
    if (query.empty() && holders_->count() == 0) {
      items.push_back(NoteItem("nobody", IsTag(role)     ? Loc("team_role_tag_empty")
                                         : IsGroup(role) ? Loc("team_role_group_empty")
                                                         : Loc("team_role_empty")));
    }
    return items;
  }

  static std::vector<hstring> ManagedBy(const RolePage& page) {
    std::vector<hstring> names;
    for (const std::string& id : ValuesOf(page.manages)) {
      if (hstring name = ManagesWords(id); !name.empty()) names.push_back(std::move(name));
    }
    return names;
  }

  // One card of names under its title, or nothing.
  static void AddNames(std::vector<kit::Item>& items, const std::string& key, const hstring& title,
                       const std::vector<hstring>& names) {
    if (names.empty()) return;
    items.push_back({.key = key + "-title", .part = kit::SectionTitle{title}});
    kit::Group group;
    for (const hstring& name : names) {
      group.rows.push_back({.key = key + "-" + std::to_string(group.rows.size()), .title = name, .whole = true});
    }
    items.push_back({.key = key, .part = std::move(group)});
  }

  static void AddRules(std::vector<kit::Item>& items, const RolePage& page, const Role& role) {
    items.push_back({.key = "rules-title", .part = kit::SectionTitle{Loc("approval_field_reaches")}});
    kit::Group group;
    for (const Rule& rule : ValuesOf(page.rules)) group.rows.push_back(RuleRow(rule));
    const auto shown = static_cast<int64_t>(group.rows.size());
    if (shown == 0) {
      items.push_back(NoteItem("no-rules", Loc("team_role_no_rules")));
      return;
    }
    items.push_back({.key = "rules", .part = std::move(group)});
    if (shown < role.rule_count) {
      items.push_back(NoteItem("rules-shown", Say("team_role_rules_shown", shown, role.rule_count)));
    }
  }

  RowList<Role> list_;
  // the role whose page is open, and who or what has it
  std::string openKey_;
  hstring openName_;
  std::unique_ptr<RowList<Holder>> holders_;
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
  add("team-role", SampleOpen(1));
  add("team-role-group", SampleOpen(3));
  add("team-role-tag", SampleOpen(4));
  Snapshot gone = SampleOpen(3);
  gone.role->row.reset();
  add("team-role-gone", std::move(gone));
}

}  // namespace urnw::sidecar::account
