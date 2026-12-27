// Team (TM1): what waits for the person first, then the Team with its people, its ways in
// and its settings, each a page of its own; and in a network of the person's own what a
// Team adds (A4), and the way to buy it. The network switcher (A3) is a page over it.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamLeaveSheet.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamPlan.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Storage/Storage.h"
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
using OwnKeys = urnet::SidecarTeamOwnKeys;
using Deletion = urnet::SidecarTeamDeletion;
using AskSnapshot = urnet::SidecarTeamAskSnapshot;
using kit::hstring;
using pages::Loc;

constexpr const char* kServicesUrl = "https://ur.io/services";

hstring RowTitle(const std::string& id) {
  if (id == urnet::SidecarTeamRowPeople) return Loc("team_people");
  if (id == urnet::SidecarTeamRowDevices) return Loc("devices");
  if (id == urnet::SidecarTeamRowProjects) return Loc("git_repositories");
  if (id == urnet::SidecarTeamRowAgents) return Loc("agent_access_title");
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
  if (id == urnet::SidecarTeamRowProjects) return kTeamRepositories;
  if (id == urnet::SidecarTeamRowAgents) return kSharedSessions;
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

  // For a preview.
  void ShowLeaving(const TeamLeaveSheet::Snapshot& sample) { leave_.Draw(sample); }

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
    AskOwnKeys(shown && snapshot->own_keys ? snapshot->own_keys->change : std::nullopt);
    AskDeletion(snapshot ? snapshot->deletion : std::nullopt);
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
        items.push_back({.key = "buy", .part = kit::Group{{PageRow(kTeamPlan, Loc("team_plan_info"))}}});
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
    if (now.show_leave) {
      if (const hstring why = TeamReason(now.leave_reason_id); !why.empty()) {
        items.push_back(NoteItem("leave-why", why));
      }
      std::vector<kit::Action> actions{{.label = Loc("team_leave_action"),
                                        .run = [this] { leave_.Open(); },
                                        .danger = true,
                                        .enabled = now.leave_reason_id.empty()}};
      items.push_back({.key = "leave", .part = kit::Actions{.actions = std::move(actions)}});
    }
    if (now.show_delete) {
      if (const hstring why = TeamReason(now.delete_reason_id); !why.empty()) {
        items.push_back(NoteItem("delete-why", why));
      }
      std::vector<kit::Action> actions{{.label = Loc("team_delete_action"),
                                        .run = [this] { Act([](const Controller& c) { c.openDeletion(); }); },
                                        .danger = true,
                                        .enabled = now.delete_reason_id.empty()}};
      items.push_back({.key = "delete", .part = kit::Actions{.actions = std::move(actions)}});
    }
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
    // said by itself, whether or not a removal is listed
    if (now.admins_standing_id == urnet::SidecarTeamAdminsShort) {
      AddSaid(items, "admins-short", Loc("team_admins_short"), kit::Tone::Caution);
    }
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
               .text = removals ? bot::Paragraphs({Loc("team_removal_owed"),
                                                   now.admins_standing_id == urnet::SidecarTeamAdminsOneLeft
                                                       ? Loc("team_admins_one_left")
                                                       : hstring{}})
                                : hstring{},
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
      } else if (row.id == urnet::SidecarTeamRowOwnKeys) {
        if (now.own_keys) rows.push_back(OwnKeysRow(*now.own_keys));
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

  // The end of a switch of the Team's: its word alone where the person can't change it, and
  // neither for one that couldn't be read.
  static kit::End SwitchEnd(const std::string& reasonId, bool allowed, const hstring& title,
                            std::function<void(bool)> turn) {
    if (reasonId == urnet::SidecarTeamNotBusy) return kit::End::Busy(title);
    if (reasonId.empty()) return kit::End::Switch(allowed, std::move(turn));
    if (reasonId == urnet::SidecarTeamNotUnread) return {};
    return kit::End::Value(allowed ? Loc("on") : Loc("off"));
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
    row.end = SwitchEnd(charges.reason_id, charges.allowed, row.title,
                        [this](bool on) { Act([on](const Controller& c) { c.openCharges(on); }); });
    return row;
  }

  // Whether members may run agents on provider keys of their own. It is in the Team's
  // rules, so a device that can't sign them only shows it.
  kit::Row OwnKeysRow(const OwnKeys& keys) {
    const std::string& reason = keys.reason_id;
    std::vector<hstring> lines{Loc("team_own_keys_about")};
    if (keys.some && reason != urnet::SidecarTeamNotUnread) lines.push_back(Loc("team_own_keys_some"));
    if (keys.change && !keys.change->error_id.empty()) {
      lines.push_back(RefusalText(keys.change->error_id, {}));
    } else if (reason == urnet::SidecarTeamNotRole) {
      lines.push_back(Loc("team_own_keys_who"));
    } else if (reason == urnet::SidecarTeamNotHere) {
      lines.push_back(Loc("team_own_keys_elsewhere"));
    } else if (!reason.empty() && reason != urnet::SidecarTeamNotBusy) {
      lines.push_back(TeamReason(reason));
    }
    kit::Row row{.key = urnet::SidecarTeamRowOwnKeys, .title = Loc("team_own_keys"), .whole = true};
    for (const hstring& line : lines) row.supporting = row.supporting.empty() ? line : row.supporting + L"\n" + line;
    row.end = SwitchEnd(reason, keys.allowed, row.title,
                        [this](bool on) { Act([on](const Controller& c) { c.openOwnKeys(on); }); });
    return row;
  }

  // Off is asked first: it ends what members agreed to. What came of it the row says.
  void AskCharges(const std::optional<urnet::SidecarTeamChargesChange>& change) {
    if (!change || change->state_id != urnet::SidecarTeamStepConfirm) {
      sheet_.Close();
      return;
    }
    const int64_t id = change->id;
    AskOff(sheet_, Loc("team_charges_off_title"), Loc("team_charges_off_effect"),
           [this, id] { Act([id](const Controller& c) { c.confirmCharges(id); }); },
           [this, id] { Act([id](const Controller& c) { c.closeCharges(id); }); });
  }

  // The same for own keys: an agent that runs on one stops.
  void AskOwnKeys(const std::optional<urnet::SidecarTeamOwnKeysChange>& change) {
    if (!change || change->state_id != urnet::SidecarTeamStepConfirm) {
      ownKeys_.Close();
      return;
    }
    const int64_t id = change->id;
    AskOff(ownKeys_, Loc("team_own_keys_off_title"), Loc("team_own_keys_off_effect"),
           [this, id] { Act([id](const Controller& c) { c.confirmOwnKeys(id); }); },
           [this, id] { Act([id](const Controller& c) { c.closeOwnKeys(id); }); });
  }

  void AskOff(SheetSlot& slot, const hstring& title, const hstring& effect, std::function<void()> turnOff,
              std::function<void()> close) {
    SheetParts parts = ActParts(title, {.label = Loc("turn_off"), .run = std::move(turnOff), .danger = true});
    parts.items.push_back(WordsItem("effect", effect));
    slot.Show(root(), context(), std::move(parts), std::move(close));
  }

  // The Team's name typed, and its key saved first where only this computer has it. The
  // controller checks the name, the role and the sign-in again as it sends. What follows is
  // the app's (AppController::DeletingTeam): this page may be gone by then.
  void AskDeletion(const std::optional<Deletion>& deletion) {
    if (!deletion) {
      delete_.Close();
      return;
    }
    const int64_t id = deletion->id;
    if (id != deletes_) {
      deletes_ = id;
      needsBackup_ = host().KeyNeedsBackup(deletion->network_id);
    }
    const std::string& step = deletion->state_id;
    const bool failed = step == urnet::SidecarTeamStepFailed;
    const bool sent = step == urnet::SidecarTeamStepSending || step == urnet::SidecarTeamStepDone;
    // where the answer was lost the Team may be gone all the same
    if (failed && deletion->error_id != urnet::SidecarTeamErrorUnknown) host().TeamNotDeleted();

    SheetParts parts{.title = Loc("team_delete_action")};
    const std::wstring name = InSentence(deletion->network_name);
    parts.items.push_back(WordsItem("effect", Say("team_delete_effect", name)));
    parts.items.push_back(WordsItem("storage", Loc("team_delete_storage")));
    if (!sent) {
      // the deletion waits for no copy: the page is there for the person who wants one
      std::vector<kit::Action> actions{{.label = Loc("takeout_before_delete"), .run = [this, id] {
                                          Act([id](const Controller& c) { c.cancelDeletion(id); });
                                          delete_.Close([this] { context().open({storage::kTakeout, ""}); });
                                        }}};
      parts.items.push_back({.key = "take-out", .part = kit::Actions{.actions = std::move(actions)}});
    }
    if (needsBackup_ && !sent) {
      parts.items.push_back(WordsItem("key", Loc("team_delete_key_warning")));
      std::vector<kit::Action> actions{{.label = Loc("bittensor_key_back_up_first"), .run = [this, id] {
                                          Act([id](const Controller& c) { c.cancelDeletion(id); });
                                          // its page has a dialog of its own
                                          delete_.Close([this] { host().BackUpKey(); });
                                        }}};
      parts.items.push_back({.key = "back-up", .part = kit::Actions{.actions = std::move(actions)}});
    }
    if (failed) {
      AddSaid(parts.items, "failed", Loc("team_delete_failed"), kit::Tone::Danger);
      // the server's own words
      if (!deletion->error_message.empty()) {
        parts.items.push_back(NoteItem("why", NameText(deletion->error_message)));
      }
    } else {
      parts.items.push_back({.key = "name",
                             .part = kit::Field{.label = Loc("network_name_label"),
                                                .fill = id,
                                                .enabled = step == urnet::SidecarTeamStepConfirm,
                                                .line = Say("delete_account_type_network_name", name),
                                                .edited = [this, id](std::string text) {
                                                  Act([id, text = std::move(text)](const Controller& c) {
                                                    c.setDeletionName(id, text);
                                                  });
                                                }}});
      parts.action = {.label = Loc("team_delete_action"),
                      .run = [this, id, network = deletion->network_id] {
                        Act([id, deleted = host().DeletingTeam(network)](const Controller& c) {
                          c.confirmDeletion(id, deleted);
                        });
                      },
                      .danger = true,
                      .enabled = deletion->can_confirm,
                      .busy = sent};
    }
    parts.canLeave = !sent;
    delete_.Show(root(), context(), std::move(parts),
                 [this, id] { Act([id](const Controller& c) { c.cancelDeletion(id); }); });
  }

  std::optional<Snapshot> now_;
  std::optional<PlanSnapshot> plan_;
  // the opening of the deletion that was looked at last, and whether its key isn't saved
  int64_t deletes_ = 0;
  bool needsBackup_ = false;
  // this device's standing with the Team's network, as the asking's controller says it
  std::string outside_;
  FootedColumn column_;
  // last, so they close while what they draw still stands
  SheetSlot sheet_;
  SheetSlot ownKeys_;
  SheetSlot delete_;
  TeamLeaveSheet leave_{root(), context()};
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
    if (change && change->state_id == urnet::SidecarTeamStepRepair) OpenRepair();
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
    if (shown) AskOfRoute(*snapshot);
    if (change) AddRefused(items, *change);
    if (shown) {
      const bool going = went_ || (change && change->error_id.empty());
      std::vector<kit::Row> rows;
      for (const Network& network : ValuesOf(snapshot->networks)) {
        rows.push_back(RowOf(network, snapshot->network_name, going,
                             going && change && change->network_id == network.network_id));
      }
      if (!rows.empty()) items.push_back({.key = "networks", .part = kit::Group{std::move(rows)}});
      AddClosed(items, *snapshot, going);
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

  // Why the press didn't go through, and an Owner's way to repair the Team's sign-in.
  void AddRefused(std::vector<kit::Item>& items, const urnet::SidecarTeamSwitch& change) {
    const std::string& error = change.error_id;
    AddSaid(items, "refused",
            error == urnet::SidecarTeamErrorOwnProvider ? Loc("team_sso_open")
                                                        : RefusalText(error, change.error_message),
            kit::Tone::Danger);
    if (error == urnet::SidecarTeamErrorSignInAgain) {
      const bool repairs = change.network_id == repairs_;
      kit::Action again{.label = Loc("sign_in"), .run = [this, id = change.network_id, repairs] {
                          SignInAgain(id, repairs);
                        }};
      items.push_back({.key = "sign-in-again", .part = kit::Actions{{std::move(again)}}});
    }
    if (change.can_repair) {
      kit::Row row = RepairRow(change.network_id, true);
      items.push_back({.key = "repair", .part = kit::Group{{std::move(row)}}});
    }
  }

  // The Teams that are closed to the person for now: none of them is a way to switch.
  void AddClosed(std::vector<kit::Item>& items, const Snapshot& snapshot, bool going) {
    std::vector<kit::Row> rows;
    for (const auto& network : ValuesOf(snapshot.networks_closed)) {
      rows.push_back({.key = network.network_id,
                      .title = NameText(network.name),
                      .whole = true,
                      .supporting = FactsLine({TeamRole(network.role_id), ClosedReason(network.reason_id)})});
      if (network.can_repair) rows.push_back(RepairRow(network.network_id, !going));
    }
    if (rows.empty()) return;
    items.push_back({.key = "closed-title", .part = kit::SectionTitle{Loc("team_networks_closed")}});
    items.push_back({.key = "closed", .part = kit::Group{std::move(rows)}});
  }

  // "" for one that a later sdk adds
  static hstring ClosedReason(const std::string& id) {
    if (id == urnet::SidecarTeamClosedAwaitsAdmin) return Loc("team_sso_waiting_text");
    if (id == urnet::SidecarTeamClosedAwaitsSeat) return Loc("team_seat_waiting_self");
    if (id == urnet::SidecarTeamClosedSignInDue) return Loc("team_sso_access_ended");
    return {};
  }

  kit::Row RepairRow(const std::string& id, bool enabled) {
    return {.key = "repair-" + id,
            .title = Loc("team_repair_open"),
            .end = kit::End::Go(),
            .enabled = enabled,
            .press = [this, id] { Repair(id); }};
  }

  void Repair(const std::string& id) {
    repairs_ = id;
    Act([id](const Controller& c) { c.repairSignIn(id); });
  }

  // The app's own sign-in to the account, then the same press.
  void SignInAgain(const std::string& id, bool repairs) {
    host().SignInToAccount([this, weak = weak_from_this(), id, repairs] {
      if (!weak.lock()) return;
      if (repairs) {
        Repair(id);
      } else {
        Act([id](const Controller& c) { c.switchNetwork(id); });
      }
    });
  }

  // Once for the press that led here. The page is over this one, and the person stays in
  // this network whatever comes of it.
  void OpenRepair() {
    if (repairs_.empty()) return;
    repairs_.clear();
    host().OpenTeamRepair([this, weak = weak_from_this()] {
      if (weak.lock()) Act([](const Controller& c) { c.stayHere(); });
    });
  }

  // One that a page led here for (kTeamNetworks) is asked about by itself, once.
  void AskOfRoute(const Snapshot& now) {
    if (std::exchange(asked_, true) || route().argument.empty()) return;
    for (const Network& network : ValuesOf(now.networks)) {
      if (network.network_id == route().argument && !network.current) AskSwitch(network, now.network_name);
    }
  }

  void AskSwitch(const Network& network, const std::string& leaves) {
    Ask({.title = NameText(network.name),
         .text = Say("team_switch_effect", InSentence(leaves)),
         .action = {.label = Loc("team_network_switch"), .run = [this, id = network.network_id] {
                      Act([id](const Controller& c) { c.switchNetwork(id); });
                    }}});
  }

  // the Team whose sign-in is asked to be repaired, "" for none
  std::string repairs_;
  // to another network: this one's pages are on their way out
  bool went_ = false;
  bool asked_ = false;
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
  snapshot.show_add = snapshot.show_delete = owner;
  snapshot.show_leave = true;
  urnet::SidecarTeamSectionList sections;
  const auto add = [&sections](const char* id, urnet::SidecarTeamRowList rows) {
    urnet::SidecarTeamSection section;
    section.id = id;
    section.rows = std::move(rows);
    sections.push_back(std::move(section));
  };
  add(urnet::SidecarTeamSectionPeople,
      {SampleRow(urnet::SidecarTeamRowPeople, 23), SampleRow(urnet::SidecarTeamRowDevices, 100, true),
       SampleRow(urnet::SidecarTeamRowProjects, 4), SampleRow(urnet::SidecarTeamRowAgents, 3)});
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
         SampleRow(urnet::SidecarTeamRowCharges), SampleRow(urnet::SidecarTeamRowOwnKeys)});
  } else {
    add(urnet::SidecarTeamSectionSettings,
        {SampleRow(urnet::SidecarTeamRowCharges), SampleRow(urnet::SidecarTeamRowOwnKeys)});
  }
  snapshot.sections = std::move(sections);
  snapshot.charges = Charges{};
  snapshot.charges->allowed = true;
  snapshot.charges->reason_id = owner ? "" : urnet::SidecarTeamNotRole;
  snapshot.own_keys = OwnKeys{};
  snapshot.own_keys->allowed = snapshot.own_keys->some = true;
  snapshot.own_keys->reason_id = snapshot.charges->reason_id;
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
  Snapshot keys = SampleTeam(urnet::SidecarTeamRoleOwner);
  keys.own_keys->change = urnet::SidecarTeamOwnKeysChange{};
  keys.own_keys->change->id = 1;
  keys.own_keys->change->state_id = urnet::SidecarTeamStepConfirm;
  add("team-own-keys", keys);
  keys.own_keys->change.reset();
  keys.own_keys->reason_id = urnet::SidecarTeamNotHere;
  add("team-own-keys-elsewhere", std::move(keys));
  Snapshot deletes = SampleTeam(urnet::SidecarTeamRoleOwner);
  deletes.deletion = Deletion{};
  deletes.deletion->id = 1;
  deletes.deletion->state_id = urnet::SidecarTeamStepConfirm;
  deletes.deletion->network_name = "northwind";
  add("team-delete", deletes);
  deletes.deletion->state_id = urnet::SidecarTeamStepSending;
  add("team-delete-sending", deletes);
  deletes.deletion->state_id = urnet::SidecarTeamStepFailed;
  deletes.deletion->error_id = urnet::SidecarTeamErrorUnknown;
  add("team-delete-failed", deletes);
  const auto addLeave = [&areas](const char* name, const TeamLeaveSheet::Snapshot& leaving) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail =
                                [sample = SampleTeam(urnet::SidecarTeamRoleAdmin), leaving](const ScreenContext& context) {
                                  auto screen = std::make_shared<TeamScreen>(context);
                                  screen->ShowSample(sample);
                                  screen->ShowLeaving(leaving);
                                  return screen;
                                },
                            .at = {{kTeam, ""}}});
  };
  TeamLeaveSheet::Snapshot leaving;
  leaving.state_id = urnet::SidecarTeamStepChecking;
  addLeave("team-leave-checking", leaving);
  leaving.state_id = urnet::SidecarTeamStepConfirm;
  leaving.network_name = "northwind";
  leaving.can_confirm = true;
  addLeave("team-leave", leaving);
  leaving.signs_for_admins = true;
  leaving.waiting_count = 2;
  addLeave("team-leave-admin", leaving);
  leaving.can_confirm = false;
  leaving.error_id = "last_owner";
  addLeave("team-leave-last-owner", leaving);
  leaving.error_id = "";
  leaving.state_id = urnet::SidecarTeamStepSending;
  addLeave("team-leave-sending", leaving);
  leaving.state_id = urnet::SidecarTeamStepFailed;
  leaving.error_id = "admins_unsigned";
  addLeave("team-leave-failed", leaving);
  leaving.state_id = urnet::SidecarTeamStepUnknown;
  leaving.error_id = "unknown";
  addLeave("team-leave-unknown", leaving);
  Snapshot off = SampleTeam(urnet::SidecarTeamRoleOwner);
  off.attention.reset();
  off.add_reason_id = off.leave_reason_id = urnet::SidecarTeamNotOffline;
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
