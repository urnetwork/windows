// Team (TM1): what waits for the person first, then the Team with its people, its ways in
// and its settings, each a page of its own; and in a network of the person's own what a
// Team adds (A4), and the way to buy it. The network switcher (A3) is a page over it.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamPlan.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Links.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamViewController;
using Snapshot = urnet::SidecarTeamSnapshot;
using TeamRow = urnet::SidecarTeamRow;
using Network = urnet::SidecarTeamNetworkRow;
using Charges = urnet::SidecarTeamCharges;
using AskSnapshot = urnet::SidecarTeamAskSnapshot;
using kit::hstring;
using pages::Loc;

constexpr const char* kServicesUrl = "https://ur.io/services";

hstring RowTitle(const std::string& id) {
  if (id == urnet::SidecarTeamRowPeople) return Loc("team_people");
  if (id == urnet::SidecarTeamRowDevices) return Loc("devices");
  if (id == urnet::SidecarTeamRowWaiting) return Loc("waiting_for_approval");
  if (id == urnet::SidecarTeamRowAuthKeys) return Loc("team_auth_keys");
  if (id == urnet::SidecarTeamRowOauthClients) return Loc("team_oauth_clients");
  if (id == urnet::SidecarTeamRowRoles) return Loc("team_roles");
  if (id == urnet::SidecarTeamRowAccessRules) return Loc("team_scope_policy");
  if (id == urnet::SidecarTeamRowIdentityProvider) return Loc("team_identity_provider");
  if (id == urnet::SidecarTeamRowCustomDomain) return Loc("team_custom_domain");
  if (id == urnet::SidecarTeamRowAuditLog) return Loc("team_audit_log");
  if (id == urnet::SidecarTeamRowBilling) return Loc("team_billing");
  return {};
}

// The page of a row, "" for one that has none here.
std::string RowPage(const std::string& id) {
  if (id == urnet::SidecarTeamRowPeople) return kTeamPeople;
  if (id == urnet::SidecarTeamRowWaiting) return kTeamWaiting;
  if (id == urnet::SidecarTeamRowAuthKeys) return kTeamAuthKeys;
  if (id == urnet::SidecarTeamRowOauthClients) return kTeamOauthClients;
  if (id == urnet::SidecarTeamRowRoles) return kTeamRoles;
  if (id == urnet::SidecarTeamRowAccessRules) return kTeamRules;
  if (id == urnet::SidecarTeamRowIdentityProvider) return kTeamSignIn;
  if (id == urnet::SidecarTeamRowCustomDomain) return kTeamDomains;
  if (id == urnet::SidecarTeamRowAuditLog) return kTeamAudit;
  if (id == urnet::SidecarTeamRowBilling) return kTeamPlan;
  return {};
}

// Whether the row leads anywhere here. One that doesn't isn't shown: the sdk names every
// row that the role has, also one whose page this app hasn't got.
bool Leads(const std::string& id) { return id == urnet::SidecarTeamRowDevices || !RowPage(id).empty(); }

hstring SectionTitle(const std::string& id) {
  if (id == urnet::SidecarTeamSectionAccess) return Loc("team_access");
  if (id == urnet::SidecarTeamSectionSettings) return Loc("settings");
  return {};
}

// A tally past which the server counted no further: "100+".
hstring Tally(const TeamRow& row) {
  if (!row.has_count) return {};
  return row.count_over ? CountText(row.count) + L"+" : CountText(row.count);
}

class TeamScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TeamScreen(const ScreenContext& context) : ControllerScreen(context, Loc("account_team")) {
    SetBody(column_.root());
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamViewController(api); });
    HoldWithoutSidecar<PlanController, PlanSnapshot>(OpensPlan(context),
                                                     [this](const PlanSnapshot* plan) { ShowPlan(plan); });
    Hold<urnet::SidecarTeamAskViewController, AskSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamAskViewController(api); },
        [this](const AskSnapshot* ask) { ShowOutside(ask); });
  }

  // Whether the Team's network has this device: until then nothing of the Team is verified
  // here, and the way in stands first.
  void ShowOutside(const AskSnapshot* ask) {
    const std::string device = ask ? ask->device_id : std::string();
    if (device == outside_) return;
    outside_ = device;
    DrawNow();
  }

  // What the plan's own controller says, beside the Team's.
  void ShowPlan(const PlanSnapshot* plan) {
    plan_ = plan ? std::optional(*plan) : std::nullopt;
    DrawNow();
  }

  bool FocusRow(const Route& closed) override { return column_.FocusRow(closed); }

 protected:
  void Draw(const Snapshot* snapshot) override {
    now_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    DrawNow();
  }

 private:
  void DrawNow() {
    const Snapshot* snapshot = now_ ? &*now_ : nullptr;
    std::vector<kit::Item> items;
    items.push_back(ReadItem(snapshot, TeamReadWords(snapshot ? snapshot->read : std::nullopt)));
    const bool shown = snapshot && HasContent(*snapshot);
    if (shown) AddContent(items, *snapshot);
    column_.Show(std::move(items));
    const bool adds = shown && snapshot->show_add;
    column_.SetWords(adds ? TeamReason(snapshot->add_reason_id) : hstring{});
    if (adds) {
      page().SetFoot({{.label = Loc("team_add"),
                       .run = [this] { context().open({kTeamAdd}); },
                       .enabled = snapshot->add_reason_id.empty()}});
    } else {
      page().SetFoot({});
    }
    AskCharges(shown && snapshot->charges ? snapshot->charges->change : std::nullopt);
  }

  void AddContent(std::vector<kit::Item>& items, const Snapshot& now) {
    if (now.account_id == urnet::SidecarTeamAccountMember) AddOutside(items);
    AddWaits(items, now);
    if (now.show_join) {
      items.push_back({.key = "join", .part = kit::Group{{PageRow(kTeamJoin, Loc("team_join"))}}});
    }
    if (now.account_id == urnet::SidecarTeamAccountStanding) {
      items.push_back(MessageItem("standing", Loc("team_standing")));
    }
    if (now.account_id == urnet::SidecarTeamAccountPersonal) {
      const bool soon = plan_ && plan_->button && plan_->button->reason == urnet::SidecarTeamReasonComingSoon;
      if (soon) items.push_back(NoteItem("soon", Loc("coming_soon")));
      items.push_back(WordsItem("plan", Loc("team_create_features")));
      // not before it is known whether it is for sale
      if (!soon && PlanAnswered()) {
        items.push_back({.key = "buy", .part = kit::Group{{PageRow(kTeamPlan, Loc("team_create_upgrade"))}}});
      }
    }
    if (now.account_id == urnet::SidecarTeamAccountMember) {
      items.push_back(
          {.key = "team",
           .part = kit::Group{{{.key = "network",
                                .title = NameText(now.network_name),
                                .whole = true,
                                .supporting = FactsLine(
                                    {TeamRole(now.role_id), TeamTier(now.tier_id),
                                     now.seats_known ? Say("team_seats_used", now.seats_used, now.seats_paid)
                                                     : hstring{}})}}}});
      // in the sdk's order
      for (const auto& section : ValuesOf(now.sections)) AddSection(items, section, now);
    }
    std::vector<kit::Row> more{PageRow(kTeamNetworks, Loc("team_network_switch"))};
    if (now.show_services) {
      more.push_back({.key = "services",
                      .title = Loc("team_plan_services"),
                      .end = kit::End::Go(),
                      .press = [] { OpenLink(kServicesUrl); }});
    }
    items.push_back({.key = "more", .part = kit::Group{std::move(more)}});
  }

  kit::Row PageRow(const char* page, const hstring& title) {
    return {.key = page, .title = title, .end = kit::End::Go(), .press = [this, page] { context().open({page}); }};
  }

  // What the plan's own controller says of it, under Billing. "" until it is read.
  hstring BillingWords() const {
    if (!PlanAnswered() || plan_->read->state != urnet::SidecarReadContent) return {};
    const int64_t waiting = plan_->seats ? plan_->seats->waiting_count : 0;
    return FactsLine({plan_->plan_on ? hstring{} : Loc("team_plan_none"),
                      0 < waiting ? Say("team_seats_waiting", waiting) : hstring{},
                      plan_->payment_due ? Loc("team_plan_payment_due") : hstring{}});
  }

  bool PlanAnswered() const { return plan_ && plan_->read && plan_->read->state != urnet::SidecarReadLoading; }

  void AddOutside(std::vector<kit::Item>& items) {
    const bool waits = outside_ == urnet::SidecarTeamAskWaits;
    if (!waits && outside_ != urnet::SidecarTeamAskNone) return;
    kit::Row row = PageRow(kTeamAsk, Loc("team_ask"));
    if (waits) row.supporting = Loc("team_ask_waits");
    items.push_back({.key = "ask", .part = kit::Group{{std::move(row)}}});
  }

  // The most urgent first. A person removed at the server keeps their devices' access
  // until this one signs it, and a device waits for someone to look at it.
  void AddWaits(std::vector<kit::Item>& items, const Snapshot& now) {
    for (const auto& waits : ValuesOf(now.attention)) {
      const bool removals = waits.id == urnet::SidecarTeamAttentionRemovals;
      // changes of other admins that this person's signature is asked for
      const bool changes = waits.id == "changes";
      // one of a newer sdk has no words here
      if (!removals && !changes && waits.id != urnet::SidecarTeamAttentionWaiting) continue;
      items.push_back(
          {.key = "waits-" + waits.id,
           .part = kit::Attention{
               .title = FactsLine({removals  ? Loc("team_removals_owed")
                                   : changes ? Loc("team_sign_owed")
                                             : Loc("waiting_for_approval"),
                                   CountText(waits.count)}),
               .text = removals ? Loc("team_removal_owed") : hstring{},
               .actions = {{.label = Loc("other_device_review"),
                            .run = [this, page = removals ? kTeamPeople : changes ? kTeamRules : kTeamWaiting] {
                              context().open({page});
                            }}}}});
    }
  }

  void AddSection(std::vector<kit::Item>& items, const urnet::SidecarTeamSection& section, const Snapshot& now) {
    std::vector<kit::Row> rows;
    for (const TeamRow& row : ValuesOf(section.rows)) {
      if (row.id == urnet::SidecarTeamRowCharges) {
        if (now.charges) rows.push_back(ChargesRow(*now.charges));
      } else if (Leads(row.id)) {
        rows.push_back(RowOf(row));
      }
    }
    if (rows.empty()) return;
    if (const hstring title = SectionTitle(section.id); !title.empty()) {
      items.push_back({.key = section.id + "-title", .part = kit::SectionTitle{title}});
    }
    items.push_back({.key = section.id, .part = kit::Group{std::move(rows)}});
  }

  kit::Row RowOf(const TeamRow& state) {
    const std::string page = RowPage(state.id);
    kit::Row row{.key = page.empty() ? state.id : page,
                 .title = RowTitle(state.id),
                 .supporting = TeamReason(state.reason_id),
                 .enabled = state.enabled};
    if (!state.enabled) return row;
    if (state.id == urnet::SidecarTeamRowBilling && row.supporting.empty()) row.supporting = BillingWords();
    row.end = kit::End::Go(Tally(state));
    if (state.id == urnet::SidecarTeamRowDevices) {
      row.press = [this] { host().ShowDevices(); };
    } else {
      row.press = [this, page] { context().open({page}); };
    }
    return row;
  }

  // Whether the Team pays for its members' data on other people's sites. The server says
  // who may change it: for anyone else the row only shows it, and who can.
  kit::Row ChargesRow(const Charges& charges) {
    const auto& change = charges.change;
    const bool busy = charges.reason_id == urnet::SidecarTeamNotBusy;
    hstring now;
    if (change && !change->error_id.empty()) {
      now = RefusalText(change->error_id, change->error_message);
    } else if (change && change->state_id == urnet::SidecarTeamStepDone) {
      now = Loc("team_charges_off_done");
    } else if (charges.reason_id == urnet::SidecarTeamNotRole) {
      now = Loc("team_charges_who");
    } else if (!busy) {
      now = TeamReason(charges.reason_id);
    }
    const hstring about = Loc("team_charges_about");
    kit::Row row{.key = urnet::SidecarTeamRowCharges,
                 .title = Loc("team_charges"),
                 .whole = true,
                 .supporting = now.empty() ? about : about + L"\n" + now};
    if (busy) {
      row.end = kit::End::Busy(row.title);
    } else if (charges.reason_id.empty()) {
      row.end = kit::End::Switch(charges.allowed,
                                 [this](bool on) { Act([on](const Controller& c) { c.openCharges(on); }); });
    } else if (charges.reason_id != urnet::SidecarTeamNotUnread) {
      // of one that couldn't be read the row says neither
      row.end = kit::End::Value(charges.allowed ? Loc("on") : Loc("off"));
    }
    return row;
  }

  // Off is asked first: it ends what members agreed to. What came of it the row says.
  void AskCharges(const std::optional<urnet::SidecarTeamChargesChange>& change) {
    if (!change || change->state_id != urnet::SidecarTeamStepConfirm) {
      sheet_.Close();
      return;
    }
    const int64_t id = change->id;
    SheetParts parts =
        ActParts(Loc("team_charges_off_title"),
                 {.label = Loc("turn_off"),
                  .run = [this, id] { Act([id](const Controller& c) { c.confirmCharges(id); }); },
                  .danger = true});
    parts.items.push_back(WordsItem("effect", Loc("team_charges_off_effect")));
    sheet_.Show(root(), context(), std::move(parts),
                [this, id] { Act([id](const Controller& c) { c.closeCharges(id); }); });
  }

  std::optional<Snapshot> now_;
  std::optional<PlanSnapshot> plan_;
  // this device's standing with the Team's network, as the asking's controller says it
  std::string outside_;
  FootedColumn column_;
  // last, so it closes while what it draws still stands
  SheetSlot sheet_;
};

// ---- the person's networks (A3) ------------------------------------------------

class TeamNetworksScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TeamNetworksScreen(const ScreenContext& context) : ControllerScreen(context, Loc("team_network_switch")) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamViewController(api); },
         [](const Controller& c) { c.openNetworks(); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    const urnet::SidecarTeamSwitch* change = snapshot && snapshot->switching ? &*snapshot->switching : nullptr;
    // the person stayed, and may choose again
    if (!change) went_ = false;
    if (change && !change->by_jwt.empty() && !went_) {
      went_ = true;
      host().SwitchNetwork(change->by_jwt, [this, weak = weak_from_this()] {
        if (weak.lock()) Act([](const Controller& c) { c.stayHere(); });
      });
    }
    std::vector<kit::Item> items;
    kit::Read read;
    if (snapshot) {
      // before they are asked for there is nothing to say of them yet
      if (snapshot->networks_read) read.view = ViewOf(snapshot->networks_read, TeamReadWords(snapshot->networks_read));
    } else {
      read.view.body = ReadBody::Message;
      read.view.message = Localized("sidecar_state_unavailable");
    }
    read.retry = [this] { Act([](const Controller& c) { c.openNetworks(); }); };
    const bool shown = snapshot && read.view.body == ReadBody::Content;
    items.push_back({.key = "read", .part = std::move(read)});
    if (change) AddSaid(items, "refused", RefusalText(change->error_id, change->error_message), kit::Tone::Danger);
    if (shown) {
      const bool going = went_ || (change && change->error_id.empty());
      std::vector<kit::Row> rows;
      for (const Network& network : ValuesOf(snapshot->networks)) {
        rows.push_back(RowOf(network, snapshot->network_name, going,
                             going && change && change->network_id == network.network_id));
      }
      if (!rows.empty()) items.push_back({.key = "networks", .part = kit::Group{std::move(rows)}});
    }
    Show(std::move(items));
  }

 private:
  kit::Row RowOf(const Network& network, const std::string& leaves, bool going, bool chosen) {
    const hstring name = NameText(network.name);
    return {.key = network.network_id,
            .title = name,
            .whole = true,
            // a network of the person's own has no roles to tell
            .supporting = FactsLine(
                {network.tier_id == "team" ? TeamRole(network.role_id) : hstring{}, TeamTier(network.tier_id)}),
            .end = chosen ? kit::End::Busy(name) : kit::End::Choice(network.current),
            .enabled = !going,
            .press = [this, network, leaves] {
              if (!network.current) AskSwitch(network, leaves);
            }};
  }

  void AskSwitch(const Network& network, const std::string& leaves) {
    Ask({.title = NameText(network.name),
         .text = Say("team_switch_effect", InSentence(leaves)),
         .action = {.label = Loc("team_network_switch"), .run = [this, id = network.network_id] {
                      Act([id](const Controller& c) { c.switchNetwork(id); });
                    }}});
  }

  // to another network: this one's pages are on their way out
  bool went_ = false;
};

// ---- to look at with no account ------------------------------------------------

TeamRow SampleRow(const char* id, int64_t count = -1, bool over = false, const char* reason = "") {
  TeamRow row;
  row.id = id;
  row.has_count = 0 <= count;
  row.count = std::max<int64_t>(0, count);
  row.count_over = over;
  row.reason_id = reason;
  row.enabled = row.reason_id.empty();
  return row;
}

Snapshot SampleOf(const char* account) {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.account_id = account;
  snapshot.network_name = "northwind";
  return snapshot;
}

Snapshot SampleTeam(const char* role) {
  Snapshot snapshot = SampleOf(urnet::SidecarTeamAccountMember);
  const bool owner = std::string(role) == urnet::SidecarTeamRoleOwner;
  snapshot.role_id = role;
  snapshot.tier_id = "team";
  snapshot.show_services = true;
  snapshot.show_add = owner;
  urnet::SidecarTeamSectionList sections;
  const auto add = [&sections](const char* id, urnet::SidecarTeamRowList rows) {
    urnet::SidecarTeamSection section;
    section.id = id;
    section.rows = std::move(rows);
    sections.push_back(std::move(section));
  };
  add(urnet::SidecarTeamSectionPeople,
      {SampleRow(urnet::SidecarTeamRowPeople, 23), SampleRow(urnet::SidecarTeamRowDevices, 100, true)});
  if (owner) {
    snapshot.seats_known = true;
    snapshot.seats_paid = 25;
    snapshot.seats_used = 23;
    urnet::SidecarTeamAttention waiting;
    waiting.id = urnet::SidecarTeamAttentionWaiting;
    waiting.count = 2;
    urnet::SidecarTeamAttention removals;
    removals.id = urnet::SidecarTeamAttentionRemovals;
    removals.count = 1;
    snapshot.attention = urnet::SidecarTeamAttentionList{removals, waiting};
    add(urnet::SidecarTeamSectionAccess,
        {SampleRow(urnet::SidecarTeamRowAuthKeys, 4), SampleRow(urnet::SidecarTeamRowOauthClients),
         SampleRow(urnet::SidecarTeamRowRoles), SampleRow(urnet::SidecarTeamRowAccessRules)});
    add(urnet::SidecarTeamSectionSettings,
        {SampleRow(urnet::SidecarTeamRowIdentityProvider), SampleRow(urnet::SidecarTeamRowCustomDomain, 1),
         SampleRow(urnet::SidecarTeamRowAuditLog), SampleRow(urnet::SidecarTeamRowBilling),
         SampleRow(urnet::SidecarTeamRowCharges)});
  } else {
    add(urnet::SidecarTeamSectionSettings, {SampleRow(urnet::SidecarTeamRowCharges)});
  }
  snapshot.sections = std::move(sections);
  snapshot.charges = Charges{};
  snapshot.charges->allowed = true;
  snapshot.charges->reason_id = owner ? "" : urnet::SidecarTeamNotRole;
  return snapshot;
}

Snapshot SampleNetworks() {
  Snapshot snapshot = SampleOf(urnet::SidecarTeamAccountMember);
  snapshot.networks_read = SampleRead("content");
  urnet::SidecarTeamNetworkRowList networks;
  const auto add = [&networks](const char* name, const char* role, const char* tier) {
    Network network;
    network.network_id = network.name = name;
    network.role_id = role;
    network.tier_id = tier;
    network.current = networks.empty();
    networks.push_back(network);
  };
  add("northwind", urnet::SidecarTeamRoleOwner, "team");
  add("sam", "", "pro");
  add("a-second-team-with-a-long-name-of-its-own", urnet::SidecarTeamRoleBillingAdmin, "team");
  snapshot.networks = std::move(networks);
  return snapshot;
}

}  // namespace

void AddTeam(Areas& areas) {
  areas.AddScreen(kTeam, MakesScreen<TeamScreen>());
  areas.AddScreen(kTeamNetworks, MakesScreen<TeamNetworksScreen>());

  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<TeamScreen>(std::move(sample)),
                            .at = {{kTeam, ""}}});
  };
  const auto addWithPlan = [&areas](const char* name, Snapshot sample, PlanSnapshot plan) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail =
                                [sample = std::move(sample), plan = std::move(plan)](const ScreenContext& context) {
                                  auto screen = std::make_shared<TeamScreen>(context);
                                  screen->ShowSample(sample);
                                  screen->ShowPlan(&plan);
                                  return screen;
                                },
                            .at = {{kTeam, ""}}});
  };
  add("team", SampleTeam(urnet::SidecarTeamRoleOwner));
  PlanSnapshot plan;
  plan.read = SampleRead("content");
  plan.team = plan.plan_on = true;
  plan.seats = urnet::SidecarTeamPlanSeats{};
  plan.seats->waiting_count = 2;
  addWithPlan("team-billing", SampleTeam(urnet::SidecarTeamRoleOwner), plan);
  add("team-member", SampleTeam(urnet::SidecarTeamRoleMember));
  const auto addOutside = [&areas](const char* name, const char* device) {
    // nothing of the Team is verified on a device that isn't in its network
    AskSnapshot ask;
    ask.device_id = device;
    areas.AddPreview(name, {.section = Section::Account,
                            .detail =
                                [sample = SampleTeam(""), ask = std::move(ask)](const ScreenContext& context) {
                                  auto screen = std::make_shared<TeamScreen>(context);
                                  screen->ShowSample(sample);
                                  screen->ShowOutside(&ask);
                                  return screen;
                                },
                            .at = {{kTeam, ""}}});
  };
  addOutside("team-outside", urnet::SidecarTeamAskNone);
  addOutside("team-outside-waits", urnet::SidecarTeamAskWaits);
  Snapshot asks = SampleTeam(urnet::SidecarTeamRoleOwner);
  asks.charges->change = urnet::SidecarTeamChargesChange{};
  asks.charges->change->id = 1;
  asks.charges->change->state_id = urnet::SidecarTeamStepConfirm;
  add("team-charges", asks);
  Snapshot off = SampleTeam(urnet::SidecarTeamRoleOwner);
  off.attention.reset();
  off.add_reason_id = urnet::SidecarTeamNotOffline;
  off.charges->allowed = false;
  off.charges->change = asks.charges->change;
  off.charges->change->state_id = urnet::SidecarTeamStepDone;
  add("team-offline", std::move(off));
  Snapshot personal = SampleOf(urnet::SidecarTeamAccountPersonal);
  personal.show_join = true;
  personal.show_services = true;
  PlanSnapshot soon;
  soon.read = SampleRead("content");
  soon.button = urnet::SidecarComputeButton{};
  addWithPlan("team-personal", personal, soon);
  soon.button->reason = urnet::SidecarTeamReasonComingSoon;
  addWithPlan("team-personal-soon", std::move(personal), std::move(soon));
  add("team-standing", SampleOf(urnet::SidecarTeamAccountStanding));

  const auto addNetworks = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<TeamNetworksScreen>(std::move(sample)),
                            .at = {{kTeam, ""}, {kTeamNetworks, ""}}});
  };
  addNetworks("team-networks", SampleNetworks());
  Snapshot refused = SampleNetworks();
  refused.switching = urnet::SidecarTeamSwitch{};
  refused.switching->error_id = urnet::SidecarTeamErrorChanged;
  addNetworks("team-networks-refused", std::move(refused));
}

}  // namespace urnw::sidecar::account
