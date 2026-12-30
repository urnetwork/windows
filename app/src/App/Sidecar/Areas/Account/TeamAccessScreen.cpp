// The ways into the Team (TM2), its auth keys (TM4) and its OAuth clients for programs.
// What is made of them is a secret given once: copied, or read by a camera, and gone with
// the sheet.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <chrono>
#include <initializer_list>
#include <set>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamRuleWords.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamAddViewController;
using Snapshot = urnet::SidecarTeamAddSnapshot;
using Way = urnet::SidecarTeamWay;
using Form = urnet::SidecarTeamAddForm;
using KeyEnd = urnet::SidecarTeamKeyEnd;
using kit::hstring;
using pages::Loc;

constexpr int64_t kDaySeconds = 24 * 60 * 60;

hstring WayTitle(const std::string& id) {
  if (id == urnet::SidecarTeamWayInvite) return Loc("team_invite_email");
  if (id == urnet::SidecarTeamWayQrCode) return Loc("team_qr_code");
  if (id == urnet::SidecarTeamWayAuthKey) return Loc("team_auth_keys");
  if (id == urnet::SidecarTeamWayMdmProfile) return Loc("team_mdm_profile");
  if (id == urnet::SidecarTeamWayOauthClient) return Loc("team_oauth_clients");
  if (id == urnet::SidecarTeamWayIdentityProvider) return Loc("team_identity_provider");
  return Loc("waiting_for_approval");
}

hstring ScopeTitle(const std::string& id) {
  if (id == urnet::SidecarTeamScopeDevices) return Loc("devices");
  if (id == urnet::SidecarTeamScopeAuthKeys) return Loc("team_auth_keys");
  if (id == urnet::SidecarTeamScopePolicy) return Loc("team_scope_policy");
  if (id == urnet::SidecarTeamScopeLogs) return Loc("team_audit_log");
  return Loc("team_scope_all");
}

// Why a role or letting devices in can't be chosen for a key. "" for nothing in the way.
hstring KeyReason(const std::string& id) {
  if (id == urnet::SidecarTeamKeyNeedsRole) return Loc("team_key_lets_in_needs_role");
  if (id == urnet::SidecarTeamKeyNoStorage) return Loc("team_key_lets_in_no_storage");
  const hstring policy = PolicyWords(id);
  return policy.empty() ? TeamReason(id) : policy;
}

// What whoever has the key can do with it, and until when.
hstring LetsInNote(const Form& form) {
  const auto end = std::chrono::system_clock::now() + std::chrono::seconds(form.expire_seconds);
  const int64_t endMillis = std::chrono::duration_cast<std::chrono::milliseconds>(end.time_since_epoch()).count();
  return SayCount("team_key_lets_in_note", form.uses, form.uses, InSentence(DateTimeText(endMillis)));
}

// It failed and nobody knows whether it was made: sending it again could make two.
bool IsUnknown(const Form& form) {
  return form.state_id == urnet::SidecarTeamStepFailed && form.error_id == urnet::SidecarTeamErrorUnknown;
}

// The three pages of the one controller, with the form or the question over them.
class AccessScreen : public ControllerScreen<Controller, Snapshot> {
 public:
  AccessScreen(const ScreenContext& context, const hstring& title) : ControllerScreen(context, title) {
    SetBody(column_.root());
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamAddViewController(api); });
  }

  bool FocusRow(const Route& closed) override { return column_.FocusRow(closed); }

  // A code for a camera is the one secret that is drawn. It can't be had a second time, so
  // it stays, out of sight until the person asks for it.
  void HideSecret() override {
    if (!showsSecret()) return;
    hidesCode_ = true;
    ShowForm();
  }

 protected:
  // Its own read of the snapshot, and its rows where that has content.
  virtual const std::optional<urnet::SidecarReadState>& ReadOf(const Snapshot& snapshot) const = 0;
  virtual std::vector<kit::Row> RowsOf(const Snapshot& snapshot) = 0;
  // What stands under its rows.
  virtual void AddMore(std::vector<kit::Item>&, const Snapshot&) {}
  // The way that its primary makes one of, "" for none.
  virtual std::string NewWay() const { return {}; }

  void Draw(const Snapshot* snapshot) override {
    const std::optional<urnet::SidecarReadState> read =
        snapshot ? ReadOf(*snapshot) : std::optional<urnet::SidecarReadState>{};
    std::vector<kit::Item> items;
    items.push_back(PartReadItem("read", read, TeamReadWords(read, Loc("compute_breakdown_empty"))));
    if (snapshot && read && read->state == urnet::SidecarReadContent) {
      if (std::vector<kit::Row> rows = RowsOf(*snapshot); !rows.empty()) {
        items.push_back({.key = "rows", .part = kit::Group{std::move(rows)}});
      }
    }
    if (snapshot) AddMore(items, *snapshot);
    column_.Show(std::move(items));
    ShowNew(snapshot);
    if (snapshot && snapshot->form) {
      if (!held_ || held_->id != snapshot->form->id) hidesCode_ = false;
      held_ = snapshot->form;
    } else {
      held_.reset();
    }
    ShowForm();
    letsIn_.clear();
    if (snapshot) {
      for (const auto& key : ValuesOf(snapshot->auth_keys)) {
        if (key.pre_approved) letsIn_.insert(key.id);
      }
    }
    ShowEnd(snapshot && snapshot->end ? &*snapshot->end : nullptr);
  }

  void OpenForm(const std::string& way) {
    Act([way](const Controller& c) { c.openForm(way); });
  }
  // Revoke at the end of a key's or a client's row, for whoever may.
  kit::End EndOf(const std::string& reason, const std::string& way, const std::string& target) {
    if (!reason.empty()) return {};
    return kit::End::Act({.label = Loc("agent_prefs_revoke"),
                          .run =
                              [this, way, target] {
                                Act([way, target](const Controller& c) { c.openEnd(way, target); });
                              },
                          .danger = true});
  }

 private:
  // For a role that has the way, with why it can't be used now.
  void ShowNew(const Snapshot* snapshot) {
    const std::string way = NewWay();
    if (snapshot && !way.empty()) {
      for (const Way& each : ValuesOf(snapshot->ways)) {
        if (each.id != way) continue;
        column_.SetWords(TeamReason(each.reason_id));
        page().SetFoot({{.label = Loc("create"),
                         .run = [this, way] { OpenForm(way); },
                         .enabled = each.reason_id.empty()}});
        return;
      }
    }
    column_.SetWords({});
    page().SetFoot({});
  }

  // ---- the form ----

  void ShowForm() {
    const bool made = held_ && held_->state_id == urnet::SidecarTeamStepDone;
    ShowsSecret(made && held_->way_id == urnet::SidecarTeamWayQrCode && !hidesCode_);
    if (!held_) {
      form_.Close();
      return;
    }
    const Form& form = *held_;
    const int64_t id = form.id;
    const bool asks = !made && !IsUnknown(form);
    kit::Action act;
    if (asks) {
      act = {.label = Loc("create"),
             .run = [this, id] { Act([id](const Controller& c) { c.send(id); }); },
             .enabled = form.can_send,
             .busy = form.state_id == urnet::SidecarTeamStepSending};
    }
    SheetParts parts = ActParts(WayTitle(form.way_id), std::move(act));
    if (made) {
      AddMade(parts.items, form);
      parts.givesOnce = !form.secret.empty();
    } else if (!asks) {
      AddSaid(parts.items, "unknown", RefusalText(form.error_id, form.error_message), kit::Tone::Caution);
    } else {
      if (form.way_id == urnet::SidecarTeamWayInvite) {
        AddInvite(parts.items, form);
      } else if (form.way_id == urnet::SidecarTeamWayOauthClient) {
        AddScopes(parts.items, form);
      } else {
        AddKey(parts.items, form);
        if (form.pre_approved) {
          // devices come in by it with nobody asked: the yes waits until that was read
          parts.action.agrees = true;
          parts.asked = std::to_string(form.uses) + "\n" + std::to_string(form.expire_seconds) + "\n" +
                        (form.key_role ? form.key_role->key : std::string());
        }
      }
      AddSaid(parts.foot, "why", TeamReason(form.send_reason_id), kit::Tone::Neutral);
      AddSaid(parts.foot, "refused", RefusalText(form.error_id, form.error_message), kit::Tone::Danger);
    }
    form_.Show(root(), context(), std::move(parts),
               [this, id] { Act([id](const Controller& c) { c.closeForm(id); }); });
  }

  // What is set on the form that is open.
  void Set(int64_t id, std::function<void(const Controller&, int64_t id)> act) {
    Act([act = std::move(act), id](const Controller& c) { act(c, id); });
  }

  void AddInvite(std::vector<kit::Item>& items, const Form& form) {
    const int64_t id = form.id;
    const bool sending = form.state_id == urnet::SidecarTeamStepSending;
    const bool wrong = !form.email_error_id.empty();
    items.push_back({.key = "email",
                     .part = kit::Field{
                         .label = Loc("site_app_email"),
                         .text = winrt::to_hstring(form.email),
                         .fill = id,
                         .enabled = !sending,
                         .line = wrong ? Loc("email_change_invalid_email") : hstring{},
                         .tone = wrong ? kit::Tone::Danger : kit::Tone::Neutral,
                         .edited =
                             [this, id](std::string text) {
                               Set(id, [text = std::move(text)](const Controller& c, int64_t id) { c.setEmail(id, text); });
                             },
                         // an address is judged once the person has left the field
                         .left = [this, id] { Set(id, [](const Controller& c, int64_t id) { c.leaveEmail(id); }); }}});
    std::vector<kit::Row> roles;
    for (const std::string& role : ValuesOf(form.roles)) {
      roles.push_back({.key = role,
                       .title = TeamRole(role),
                       .end = kit::End::Choice(role == form.role_id),
                       .enabled = !sending,
                       .press = [this, id, role] {
                         Set(id, [role](const Controller& c, int64_t id) { c.setRole(id, role); });
                       }});
    }
    if (!roles.empty()) items.push_back({.key = "roles", .part = kit::Group{std::move(roles)}});
    AddEnd(items, form.expire_days_choices, 1, form.expire_days, [this, id](int64_t days) {
      Set(id, [days](const Controller& c, int64_t id) { c.setExpireDays(id, days); });
    });
    items.push_back(NoteItem("send", Loc("team_invite_send")));
    if (form.seats_full) items.push_back(NoteItem("full", Loc("team_seats_full")));
  }

  void AddKey(std::vector<kit::Item>& items, const Form& form) {
    const int64_t id = form.id;
    const bool sending = form.state_id == urnet::SidecarTeamStepSending;
    // a code is for the one device that reads it
    const bool isKey = form.way_id != urnet::SidecarTeamWayQrCode;
    if (isKey && form.key_name_reason_id.empty()) {
      items.push_back({.key = "name",
                       .part = kit::Field{.label = Loc("team_key_name"),
                                          .text = winrt::to_hstring(form.key_name),
                                          .fill = id,
                                          .enabled = !sending,
                                          .line = form.key_name_error_id.empty() ? hstring{} : Loc("team_key_name_bad"),
                                          .tone = form.key_name_error_id.empty() ? kit::Tone::Neutral : kit::Tone::Danger,
                                          .edited = [this, id](std::string text) {
                                            Set(id, [text = std::move(text)](const Controller& c, int64_t id) {
                                              c.setKeyName(id, text);
                                            });
                                          }}});
    }
    if (isKey) {
      items.push_back({.key = "uses",
                       .part = kit::Field{.label = Loc("settings_approval_uses"),
                                          .text = kit::OwnDigits(std::to_string(form.uses)),
                                          .fill = id,
                                          .enabled = !sending,
                                          .wrong = !form.uses_error_id.empty(),
                                          .edited = [this, id](std::string text) {
                                            Set(id, [uses = WholeNumber(text)](const Controller& c, int64_t id) {
                                              c.setUses(id, uses);
                                            });
                                          }}});
    }
    AddEnd(items, form.expire_seconds_choices, kDaySeconds, form.expire_seconds, [this, id](int64_t seconds) {
      Set(id, [seconds](const Controller& c, int64_t id) { c.setExpireSeconds(id, seconds); });
    });
    items.push_back({.key = "ephemeral",
                     .part = kit::Group{{{.key = "ephemeral",
                                          .title = Loc("team_key_ephemeral"),
                                          .supporting = Loc("team_key_ephemeral_note"),
                                          .end = kit::End::Switch(form.ephemeral,
                                                                  [this, id](bool on) {
                                                                    Set(id, [on](const Controller& c, int64_t id) {
                                                                      c.setEphemeral(id, on);
                                                                    });
                                                                  }),
                                          .enabled = !sending}}}});
    if (isKey) AddKeyRoles(items, form, sending);
    if (isKey) AddLetsIn(items, form, sending);
    items.push_back(form.pre_approved ? WordsItem("lets-in-note", LetsInNote(form))
                                      : NoteItem("waits", Loc("team_key_still_waits")));
  }

  // The role that a key's devices take, or none: they are the person's own then.
  void AddKeyRoles(std::vector<kit::Item>& items, const Form& form, bool sending) {
    items.push_back({.key = "key-role-title", .part = kit::SectionTitle{Loc("team_key_role")}});
    const std::string chosen = form.key_role ? form.key_role->key : std::string();
    kit::Group roles;
    const auto add = [&](const std::string& key, const hstring& title) {
      roles.rows.push_back({.key = "key-role-" + key,
                            .title = title,
                            .end = kit::End::Choice(key == chosen),
                            .enabled = !sending,
                            .press = [this, id = form.id, key] {
                              Set(id, [key](const Controller& c, int64_t id) { c.setKeyRole(id, key); });
                            }});
    };
    add({}, Loc("team_key_role_own"));
    for (const auto& role : ValuesOf(form.key_roles)) add(role.key, AccessChoiceName(role));
    items.push_back({.key = "key-roles", .part = std::move(roles)});
    if (const hstring why = KeyReason(form.key_role_reason_id); !why.empty()) {
      items.push_back(NoteItem("key-role-why", why));
    }
  }

  void AddLetsIn(std::vector<kit::Item>& items, const Form& form, bool sending) {
    const hstring why = KeyReason(form.pre_approved_reason_id);
    items.push_back({.key = "lets-in",
                     .part = kit::Group{{{.key = "lets-in",
                                          .title = Loc("team_key_lets_in"),
                                          .whole = true,
                                          .supporting = why,
                                          .end = kit::End::Switch(form.pre_approved,
                                                                  [this, id = form.id](bool on) {
                                                                    Set(id, [on](const Controller& c, int64_t id) {
                                                                      c.setPreApproved(id, on);
                                                                    });
                                                                  }),
                                          .enabled = !sending && why.empty()}}}});
  }

  void AddScopes(std::vector<kit::Item>& items, const Form& form) {
    const int64_t id = form.id;
    const auto& chosen = ValuesOf(form.chosen_scopes);
    std::vector<kit::Row> rows;
    for (const std::string& scope : ValuesOf(form.scopes)) {
      rows.push_back({.key = scope,
                      .title = ScopeTitle(scope),
                      .end = kit::End::Switch(std::find(chosen.begin(), chosen.end(), scope) != chosen.end(),
                                              [this, id, scope](bool on) {
                                                Set(id, [scope, on](const Controller& c, int64_t id) {
                                                  c.setScope(id, scope, on);
                                                });
                                              }),
                      .enabled = form.state_id != urnet::SidecarTeamStepSending});
    }
    if (!rows.empty()) items.push_back({.key = "scopes", .part = kit::Group{std::move(rows)}});
  }

  // When it ends, from the sdk's choices, each a number of days of `day` units.
  static void AddEnd(std::vector<kit::Item>& items, const std::optional<urnet::Int64List>& choices, int64_t day,
                     int64_t now, std::function<void(int64_t chosen)> set) {
    kit::Choice choice{.name = Loc("expires"), .chosenKey = std::to_string(now)};
    for (const int64_t each : ValuesOf(choices)) {
      choice.options.push_back({std::to_string(each), DaysText(each / day)});
    }
    choice.chosen = [set = std::move(set)](const std::string& key) { set(WholeNumber(key)); };
    items.push_back({.key = "expires-title", .part = kit::SectionTitle{Loc("expires")}});
    items.push_back({.key = "expires", .part = std::move(choice)});
  }

  // What was made, given once: a code to read, or a thing to copy. The text itself is
  // never drawn.
  void AddMade(std::vector<kit::Item>& items, const Form& form) {
    const hstring name = WayTitle(form.way_id);
    const bool code = form.way_id == urnet::SidecarTeamWayQrCode;
    if (code && !hidesCode_) items.push_back(CodeItem("code", form.secret));
    if (form.pre_approved) items.push_back(WordsItem("lets-in", Loc("team_key_lets_in_done")));
    items.push_back(WordsItem("once", Loc("team_secret_once")));
    std::vector<kit::Row> rows;
    if (code && hidesCode_) {
      rows.push_back({.key = "show", .title = name, .end = kit::End::Act({.label = Loc("show"), .run = [this] {
                                                                            hidesCode_ = false;
                                                                            ShowForm();
                                                                          }})});
    }
    if (!form.client_id.empty()) {
      rows.push_back(CopyRow("client", Loc("client_id"), NameText(form.client_id),
                             [this, text = form.client_id] { Copy(winrt::to_hstring(text)); }));
    }
    rows.push_back(CopyRow("secret",
                           form.way_id == urnet::SidecarTeamWayOauthClient ? Loc("team_auth_client_secret") : name, {},
                           [this, text = form.secret] {
                             if (Copy(winrt::to_hstring(text), true)) form_.Taken();
                           }));
    items.push_back({.key = "made", .part = kit::Group{std::move(rows)}});
    if (form.name_unsaved) items.push_back(NoteItem("name-unsaved", Loc("team_key_name_unsaved")));
  }

  // ---- the end of one ----

  // Asked once before a key or a client ends, and then what became of it.
  void ShowEnd(const KeyEnd* end) {
    if (!end) {
      end_.Close();
      return;
    }
    const int64_t id = end->id;
    const bool told = end->state_id == urnet::SidecarTeamStepDone || end->state_id == urnet::SidecarTeamStepFailed;
    kit::Action act;
    if (!told) {
      act = {.label = Loc("agent_prefs_revoke"),
             .run = [this, id] { Act([id](const Controller& c) { c.confirmEnd(id); }); },
             .danger = true,
             .busy = end->state_id == urnet::SidecarTeamStepSending};
    }
    SheetParts parts = ActParts(Loc("agent_prefs_revoke"), std::move(act));
    if (told) {
      const hstring refused = RefusalText(end->error_id, end->error_message);
      AddSaid(parts.items, "told", refused.empty() ? Loc("other_device_revoked") : refused,
              refused.empty() ? kit::Tone::Neutral : kit::Tone::Danger);
      if (end->key_still_admits) parts.items.push_back(WordsItem("admits", Loc("team_remove_key_admits")));
    } else {
      const bool isKey = end->way_id == urnet::SidecarTeamWayAuthKey;
      parts.items.push_back(WordsItem("effect", !isKey                             ? Loc("team_oauth_client_end_effect")
                                                : letsIn_.contains(end->target_id) ? Loc("team_key_end_lets_in")
                                                                                   : Loc("team_auth_key_end_effect")));
    }
    end_.Show(root(), context(), std::move(parts),
              [this, id] { Act([id](const Controller& c) { c.cancelEnd(id); }); });
  }

  FootedColumn column_;
  // the form that is open, with what was made of it
  std::optional<Form> held_;
  bool hidesCode_ = false;
  // the keys that let devices in, by their ids
  std::set<std::string> letsIn_;
  // last, so they close while what they draw still stands
  SheetSlot form_;
  SheetSlot end_;
};

// A row for each way that the person's role has.
class TeamAddScreen final : public AccessScreen {
 public:
  explicit TeamAddScreen(const ScreenContext& context) : AccessScreen(context, Loc("team_add")) {}

 protected:
  const std::optional<urnet::SidecarReadState>& ReadOf(const Snapshot& snapshot) const override {
    return snapshot.read;
  }
  std::vector<kit::Row> RowsOf(const Snapshot& snapshot) override {
    std::vector<kit::Row> rows;
    for (const Way& way : ValuesOf(snapshot.ways)) {
      const std::string page = way.id == urnet::SidecarTeamWayIdentityProvider ? kTeamSignIn
                               : way.id == urnet::SidecarTeamWayWaiting        ? kTeamWaiting
                                                                               : "";
      kit::Row row{.key = page.empty() ? way.id : page,
                   .title = WayTitle(way.id),
                   .supporting = TeamReason(way.reason_id),
                   .enabled = way.reason_id.empty()};
      if (row.enabled) {
        const bool waits =
            way.id == urnet::SidecarTeamWayWaiting && snapshot.has_waiting_count && 0 < snapshot.waiting_count;
        row.end = kit::End::Go(waits ? CountText(snapshot.waiting_count) : hstring{});
        row.press = [this, page, id = way.id] {
          if (page.empty()) {
            OpenForm(id);
          } else {
            context().open({page});
          }
        };
      }
      rows.push_back(std::move(row));
    }
    return rows;
  }
  // whoever may invite sees whom the Team waits for
  void AddMore(std::vector<kit::Item>& items, const Snapshot& snapshot) override {
    for (const Way& way : ValuesOf(snapshot.ways)) {
      if (way.id != urnet::SidecarTeamWayInvite) continue;
      items.push_back({.key = "invites",
                       .part = kit::Group{{{.key = kTeamInvites,
                                            .title = Loc("team_invites_open"),
                                            .end = kit::End::Go(),
                                            .press = [this] { context().open({kTeamInvites, ""}); }}}}});
    }
  }
};

class TeamAuthKeysScreen final : public AccessScreen {
 public:
  explicit TeamAuthKeysScreen(const ScreenContext& context) : AccessScreen(context, Loc("team_auth_keys")) {}

 protected:
  const std::optional<urnet::SidecarReadState>& ReadOf(const Snapshot& snapshot) const override {
    return snapshot.auth_keys_read;
  }
  std::string NewWay() const override { return urnet::SidecarTeamWayAuthKey; }
  std::vector<kit::Row> RowsOf(const Snapshot& snapshot) override {
    std::vector<kit::Row> rows;
    for (const auto& key : ValuesOf(snapshot.auth_keys)) {
      const hstring letsIn =
          key.admits_until_millis != 0
              ? SayCount("team_key_lets_in_left", key.let_in_left, key.let_in_left,
                         InSentence(DateTimeText(key.admits_until_millis)))
              : key.pre_approved ? Loc("team_key_lets_in_short") : hstring{};
      rows.push_back(
          {.key = key.id,
           .title = key.name.empty() ? Loc("team_key_unnamed") : NameText(key.name),
           .supporting = bot::RowLines(
               {FactsLine(
                    {key.mine ? Loc("team_people_you") : hstring{}, key.role ? AccessChoiceName(*key.role) : hstring{},
                     Say("team_key_used", key.uses, key.max_uses),
                     0 < key.expire_millis ? Loc("expires") + L" " + InSentence(DayText(key.expire_millis)) : hstring{},
                     key.ephemeral ? Loc("team_key_ephemeral") : hstring{}}),
                letsIn, key.only_admits ? Loc("team_key_only_admits") : hstring{}}),
           .supportingTone = key.only_admits ? kit::Tone::Caution : kit::Tone::Neutral,
           .end = EndOf(key.revoke_reason_id, urnet::SidecarTeamWayAuthKey, key.id)});
    }
    return rows;
  }
};

class TeamOauthClientsScreen final : public AccessScreen {
 public:
  explicit TeamOauthClientsScreen(const ScreenContext& context) : AccessScreen(context, Loc("team_oauth_clients")) {}

 protected:
  const std::optional<urnet::SidecarReadState>& ReadOf(const Snapshot& snapshot) const override {
    return snapshot.oauth_clients_read;
  }
  std::string NewWay() const override { return urnet::SidecarTeamWayOauthClient; }
  std::vector<kit::Row> RowsOf(const Snapshot& snapshot) override {
    std::vector<kit::Row> rows;
    for (const auto& client : ValuesOf(snapshot.oauth_clients)) {
      std::vector<hstring> scopes;
      for (const std::string& scope : ValuesOf(client.scopes)) scopes.push_back(ScopeTitle(scope));
      rows.push_back({.key = client.id,
                      .title = NameText(client.client_id),
                      .supporting = FactsLine(scopes),
                      .end = EndOf(client.revoke_reason_id, urnet::SidecarTeamWayOauthClient, client.id)});
    }
    return rows;
  }
};

// ---- to look at with no account ------------------------------------------------

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.auth_keys_read = snapshot.oauth_clients_read = snapshot.read;
  snapshot.has_waiting_count = true;
  snapshot.waiting_count = 2;
  urnet::SidecarTeamWayList ways;
  for (const char* id : {urnet::SidecarTeamWayInvite, urnet::SidecarTeamWayQrCode, urnet::SidecarTeamWayAuthKey,
                         urnet::SidecarTeamWayMdmProfile, urnet::SidecarTeamWayOauthClient,
                         urnet::SidecarTeamWayIdentityProvider, urnet::SidecarTeamWayWaiting}) {
    Way way;
    way.id = id;
    ways.push_back(way);
  }
  snapshot.ways = std::move(ways);
  urnet::SidecarTeamAuthKeyRow key;
  key.id = "tskey-7f3a91c2";
  key.mine = true;
  key.name = "Build machines";
  key.role = urnet::SidecarTeamAccessChoice{};
  key.role->key = "tag:build";
  key.role->name = "Build";
  key.pre_approved = true;
  key.admits_until_millis = 1'768'000'000'000;
  key.let_in_left = 7;
  key.uses = 3;
  key.max_uses = 10;
  key.expire_millis = 1'768'000'000'000;
  urnet::SidecarTeamAuthKeyRow other = key;
  other.id = "tskey-0b44e8d1";
  other.mine = false;
  other.name.clear();
  other.role.reset();
  other.pre_approved = false;
  other.admits_until_millis = 0;
  other.ephemeral = other.only_admits = true;
  other.uses = 0;
  other.max_uses = 1;
  other.revoke_reason_id = urnet::SidecarTeamNotRole;
  snapshot.auth_keys = urnet::SidecarTeamAuthKeyRowList{key, other};
  urnet::SidecarTeamOauthClientRow client;
  client.id = "1";
  client.client_id = "urn-client-2f6c1b7e";
  client.scopes = urnet::StringList{urnet::SidecarTeamScopeDevices, urnet::SidecarTeamScopeLogs};
  snapshot.oauth_clients = urnet::SidecarTeamOauthClientRowList{client};
  return snapshot;
}

Snapshot SampleForm(const char* way, const char* step = urnet::SidecarTeamStepConfirm) {
  Snapshot snapshot = Sample();
  Form form;
  form.id = 1;
  form.way_id = way;
  form.state_id = step;
  if (form.way_id == urnet::SidecarTeamWayInvite) {
    form.roles = urnet::StringList{urnet::SidecarTeamRoleMember, urnet::SidecarTeamRoleAdmin,
                                   urnet::SidecarTeamRoleItAdmin, urnet::SidecarTeamRoleAuditor};
  }
  form.role_id = urnet::SidecarTeamRoleMember;
  form.expire_days = 7;
  form.expire_days_choices = urnet::Int64List{1, 7, 30};
  form.uses = 1;
  form.expire_seconds = 30 * kDaySeconds;
  form.expire_seconds_choices = urnet::Int64List{kDaySeconds, 30 * kDaySeconds, 90 * kDaySeconds};
  if (form.way_id == urnet::SidecarTeamWayOauthClient) {
    form.scopes =
        urnet::StringList{urnet::SidecarTeamScopeDevices, urnet::SidecarTeamScopeAuthKeys,
                          urnet::SidecarTeamScopePolicy, urnet::SidecarTeamScopeLogs, urnet::SidecarTeamScopeAll};
    form.chosen_scopes = urnet::StringList{urnet::SidecarTeamScopeLogs};
  }
  form.can_send = true;
  if (form.state_id == urnet::SidecarTeamStepDone) {
    form.secret = "https://example.com/c#this-is-a-sample-and-opens-nothing";
    if (form.way_id == urnet::SidecarTeamWayOauthClient) form.client_id = "urn-client-2f6c1b7e";
  }
  snapshot.form = std::move(form);
  return snapshot;
}

}  // namespace

void AddTeamAccess(Areas& areas) {
  areas.AddScreen(kTeamAdd, MakesScreen<TeamAddScreen>());
  areas.AddScreen(kTeamAuthKeys, MakesScreen<TeamAuthKeysScreen>());
  areas.AddScreen(kTeamOauthClients, MakesScreen<TeamOauthClientsScreen>());

  const auto addTo = [&areas](const char* name, const char* page, Areas::Factory detail) {
    areas.AddPreview(
        name, {.section = Section::Account, .detail = std::move(detail), .at = {{kTeam, ""}, {page, ""}}});
  };
  const auto add = [&addTo](const char* name, Snapshot sample) {
    addTo(name, kTeamAdd, MakesSample<TeamAddScreen>(std::move(sample)));
  };
  add("team-add", Sample());
  add("team-invite", SampleForm(urnet::SidecarTeamWayInvite));
  Snapshot wrong = SampleForm(urnet::SidecarTeamWayInvite);
  wrong.form->email = "dana@";
  wrong.form->email_error_id = urnet::SidecarTeamFieldInvalid;
  wrong.form->can_send = false;
  wrong.form->seats_full = true;
  add("team-invite-wrong", std::move(wrong));
  add("team-invite-made", SampleForm(urnet::SidecarTeamWayInvite, urnet::SidecarTeamStepDone));
  add("team-key", SampleForm(urnet::SidecarTeamWayAuthKey));
  Snapshot letsIn = SampleForm(urnet::SidecarTeamWayAuthKey);
  letsIn.form->key_name = "Build machines";
  urnet::SidecarTeamAccessChoice build;
  build.key = "tag:build";
  build.name = "Build";
  letsIn.form->key_roles = urnet::SidecarTeamAccessChoiceList{build};
  letsIn.form->key_role = build;
  letsIn.form->pre_approved = true;
  letsIn.form->uses = 20;
  add("team-key-lets-in", std::move(letsIn));
  Snapshot needsRole = SampleForm(urnet::SidecarTeamWayMdmProfile);
  needsRole.form->pre_approved_reason_id = urnet::SidecarTeamKeyNeedsRole;
  add("team-key-needs-role", std::move(needsRole));
  add("team-code", SampleForm(urnet::SidecarTeamWayQrCode, urnet::SidecarTeamStepDone));
  add("team-client", SampleForm(urnet::SidecarTeamWayOauthClient));
  add("team-client-made", SampleForm(urnet::SidecarTeamWayOauthClient, urnet::SidecarTeamStepDone));
  addTo("team-keys", kTeamAuthKeys, MakesSample<TeamAuthKeysScreen>(Sample()));
  Snapshot end = Sample();
  end.end = KeyEnd{};
  end.end->id = 1;
  end.end->way_id = urnet::SidecarTeamWayAuthKey;
  end.end->state_id = urnet::SidecarTeamStepConfirm;
  addTo("team-key-end", kTeamAuthKeys, MakesSample<TeamAuthKeysScreen>(std::move(end)));
  addTo("team-clients", kTeamOauthClients, MakesSample<TeamOauthClientsScreen>(Sample()));
}

}  // namespace urnw::sidecar::account
