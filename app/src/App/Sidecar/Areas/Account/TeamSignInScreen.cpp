// The Team's identity provider and its directory sync (TM8), and the people whose access
// ended with a provider that was removed. The sync's token is given once: copied from the
// sheet, and gone with it.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <tuple>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamProviderChange.h"
#include "Sidecar/Areas/Account/TeamSignInKeys.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamSignInViewController;
using Snapshot = urnet::SidecarTeamSignInSnapshot;
using Form = urnet::SidecarTeamProviderForm;
using Sync = urnet::SidecarTeamSyncChange;
using kit::hstring;
using pages::Loc;

hstring AuthWords(const std::string& id) {
  return id == urnet::SidecarTeamAuthPrivateKeyJwt ? Loc("team_auth_private_key") : Loc("team_auth_client_secret");
}

hstring SyncWords(bool makes) { return makes ? Loc("team_sync_new_token") : Loc("team_sync_turn_off"); }

class TeamSignInScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TeamSignInScreen(const ScreenContext& context) : ControllerScreen(context, Loc("team_identity_provider")) {
    SetBody(column_.root());
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamSignInViewController(api); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    std::vector<kit::Item> items;
    items.push_back(ReadItem(snapshot, TeamReadWords(snapshot ? snapshot->read : std::nullopt)));
    if (snapshot && HasContent(*snapshot)) {
      items.push_back({.key = "providers", .part = kit::Group{ProviderRows(*snapshot)}});
      items.push_back(NoteItem("waits", Loc("team_provider_note")));
      if (snapshot->tells_days) {
        items.push_back(
            NoteItem("days", SayCount("team_provider_days", snapshot->access_days, snapshot->access_days)));
      }
      if (snapshot->keys && snapshot->keys->shown) {
        AddSignInKeys(items, *snapshot->keys, snapshot->change ? &*snapshot->change : nullptr, KeyActs());
      }
      AddLate(items, *snapshot);
      // not shown where it isn't known, which is never told as off
      if (snapshot->sync_known) {
        items.push_back({.key = "sync-title", .part = kit::SectionTitle{Loc("team_sync")}});
        items.push_back({.key = "sync", .part = kit::Group{SyncRows(*snapshot)}});
      }
      const int64_t waiting = snapshot->groups_waiting_count;
      items.push_back({.key = "groups",
                       .part = kit::Group{{{.key = kTeamGroupRoles,
                                            .title = Loc("team_groups_row"),
                                            .end = kit::End::Go(waiting == 0 ? hstring{} : CountText(waiting)),
                                            .press = [this] { context().open({kTeamGroupRoles, ""}); }}}}});
    }
    column_.Show(std::move(items));
    if (snapshot && ValuesOf(snapshot->providers).empty() &&
        snapshot->change_reason_id != urnet::SidecarTeamNotRole) {
      column_.SetWords(TeamReason(snapshot->change_reason_id));
      page().SetFoot({{.label = Loc("team_provider_connect"),
                       .run = [this] { Act([](const Controller& c) { c.openConnect(); }); },
                       .enabled = snapshot->change_reason_id.empty()}});
    } else {
      column_.SetWords({});
      page().SetFoot({});
    }
    const auto* change = snapshot && snapshot->change ? &*snapshot->change : nullptr;
    const auto* form = snapshot && snapshot->form ? &*snapshot->form : nullptr;
    keyAsked_ = form && change && AsksForKey(*change) ? change->id : 0;
    if (keyAsked_ != 0) {
      // one sheet at a time: a key's question stands in the place of the provider's fields
      form_.Show(root(), context(), change_.PartsOf(*change), FormLeft(form->id));
    } else {
      ShowForm(form, snapshot && snapshot->keys ? &*snapshot->keys : nullptr, change);
    }
    ShowSync(snapshot && snapshot->sync ? &*snapshot->sync : nullptr);
    // the first key is made without a question: its own part of the page says how it went
    const bool ownSheet = change && keyAsked_ == 0 && change->act_id != urnet::SidecarTeamSignInMakeKey;
    change_.Show(root(), ownSheet ? change : nullptr);
  }

 private:
  SignInKeyActs KeyActs() {
    return {.make = [this] { Act([](const Controller& c) { c.makeKey(); }); },
            .openNew = [this] { Act([](const Controller& c) { c.openNewKey(); }); },
            .openUse = [this](const std::string& id) { Act([id](const Controller& c) { c.openUseKey(id); }); },
            .copy = [this](const std::string& text) { Copy(winrt::to_hstring(text)); },
            .close = [this](int64_t id) { Act([id](const Controller& c) { c.closeChange(id); }); }};
  }

  // The person leaves what the sheet shows then: a key's question, or the fields.
  std::function<void()> FormLeft(int64_t id) {
    return [this, id] {
      if (keyAsked_ != 0) {
        Act([change = keyAsked_](const Controller& c) { c.closeChange(change); });
      } else {
        Act([id](const Controller& c) { c.closeConnect(id); });
      }
    };
  }

  std::vector<kit::Row> ProviderRows(const Snapshot& snapshot) {
    std::vector<kit::Row> rows;
    const bool required = snapshot.required_known && snapshot.required;
    const bool changes = snapshot.change_reason_id.empty();
    const auto& providers = ValuesOf(snapshot.providers);
    for (const auto& provider : providers) {
      ProviderActs acts;
      if (changes && provider.can_renew) {
        acts.renew = [this, id = provider.id] { Act([id](const Controller& c) { c.openRenew(id); }); };
      }
      if (changes) acts.remove = [this, id = provider.id] { Act([id](const Controller& c) { c.openRemove(id); }); };
      AddProvider(rows, provider, 1 < providers.size(), required, std::move(acts));
    }
    if (rows.empty()) rows.push_back({.key = "none", .title = Loc("team_provider_none")});
    if (!providers.empty() && snapshot.required_known && changes) {
      // it shows what is so until the change is confirmed
      rows.push_back({.key = "require",
                      .title = Loc("team_provider_require"),
                      .end = kit::End::Switch(required, [this](bool on) {
                        Act([on](const Controller& c) { c.openRequire(on); });
                      })});
    }
    return rows;
  }

  // Who is outside since their provider was removed. An empty list says nothing: it can go
  // on where this one ends.
  void AddLate(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    const auto& late = ValuesOf(snapshot.late);
    if (late.empty()) return;
    items.push_back({.key = "late-title", .part = kit::SectionTitle{Loc("team_late_title")}});
    items.push_back(NoteItem("late-text", Loc("team_late_text")));
    const bool changes = snapshot.late_reason_id.empty();
    std::vector<kit::Row> rows;
    bool chosen = false;
    int64_t open = 0;
    for (const auto& person : late) {
      const bool can = changes && person.reason_id.empty();
      kit::Row row{.key = "late-" + person.member_id,
                   .title = PersonName(person.email),
                   .whole = true,
                   .supporting = LateFacts(person, can || !changes ? PersonId(person.email, person.member_id)
                                                                  : TeamReason(person.reason_id))};
      if (can) {
        ++open;
        chosen = chosen || person.chosen;
        row.end = kit::End::Switch(person.chosen, [this, id = person.member_id](bool on) {
          Act([id, on](const Controller& c) { c.chooseLate(id, on); });
        });
      }
      rows.push_back(std::move(row));
    }
    if (chosen) {
      rows.push_back({.key = "late-let-in",
                      .title = Loc("team_late_let_in"),
                      .end = kit::End::Go(),
                      .press = [this] { Act([](const Controller& c) { c.openReadmitChosen(); }); }});
    }
    if (0 < open) {
      rows.push_back({.key = "late-let-in-all",
                      .title = SayCount("team_late_let_in_all", open, open),
                      .whole = true,
                      .end = kit::End::Go(),
                      .press = [this] { Act([](const Controller& c) { c.openReadmitAll(); }); }});
    }
    items.push_back({.key = "late", .part = kit::Group{std::move(rows)}});
    if (!changes) items.push_back(NoteItem("late-why", TeamReason(snapshot.late_reason_id)));
    if (snapshot.has_more_late) items.push_back(NoteItem("late-more", Loc("team_late_more")));
  }

  std::vector<kit::Row> SyncRows(const Snapshot& snapshot) {
    std::vector<kit::Row> rows;
    if (snapshot.sync_on) {
      rows.push_back(CopyRow("on", Loc("on"), NameText(snapshot.sync_url),
                             [this, url = snapshot.sync_url] { Copy(winrt::to_hstring(url)); }));
    } else {
      rows.push_back({.key = "off", .title = Loc("off")});
    }
    if (!snapshot.change_reason_id.empty()) return rows;
    rows.push_back({.key = urnet::SidecarTeamSyncNewToken,
                    .title = SyncWords(true),
                    .end = kit::End::Go(),
                    .press = [this] { Act([](const Controller& c) { c.openNewToken(); }); }});
    if (snapshot.sync_on) {
      rows.push_back({.key = urnet::SidecarTeamSyncTurnOff,
                      .title = SyncWords(false),
                      .end = kit::End::Go(),
                      .press = [this] { Act([](const Controller& c) { c.openTurnOff(); }); }});
    }
    return rows;
  }

  // ---- the provider's fields ----

  void ShowForm(const Form* form, const urnet::SidecarTeamSignInKeys* keys,
                const urnet::SidecarTeamSignInChange* change) {
    if (!form) {
      form_.Close();
      return;
    }
    const int64_t id = form->id;
    const bool failed = form->state_id == urnet::SidecarTeamStepFailed;
    const bool over =
        form->state_id == urnet::SidecarTeamStepDone || (failed && form->error_id == urnet::SidecarTeamErrorUnknown);
    const bool sending = form->state_id == urnet::SidecarTeamStepSending;
    kit::Action act;
    if (!over) {
      act = {.label = Loc("connect"),
             .run = [this, id] { Act([id](const Controller& c) { c.connect(id); }); },
             .enabled = form->can_send,
             .busy = sending};
    }
    SheetParts parts = ActParts(Loc("team_provider_connect"), std::move(act));
    if (over) {
      parts.items.push_back({.key = "provider",
                             .part = kit::Group{{{.key = "provider",
                                                  .title = NameText(form->issuer),
                                                  .whole = true,
                                                  .supporting = RefusalText(form->error_id, form->error_message)}}}});
    } else {
      // the controller let go of a refused secret, so it is typed again
      if (failed && !form->has_secret && !failed_) ++secretFill_;
      failed_ = failed;
      AddFields(parts.items, *form, !sending);
      if (form->needs_key && keys) AddSignInKeys(parts.items, *keys, change, KeyActs());
      AddSaid(parts.foot, "why", TeamReason(form->send_reason_id), kit::Tone::Neutral);
      AddSaid(parts.foot, "refused", RefusalText(form->error_id, form->error_message), kit::Tone::Danger);
    }
    form_.Show(root(), context(), std::move(parts), FormLeft(id));
  }

  // Its secret is kept nowhere but in the entry.
  void AddFields(std::vector<kit::Item>& items, const Form& form, bool enabled) {
    const int64_t id = form.id;
    items.push_back(
        {.key = "issuer",
         .part = kit::Field{.label = Loc("team_provider_issuer"),
                            .text = winrt::to_hstring(form.issuer),
                            .fill = id,
                            .enabled = enabled,
                            .wrong = !form.issuer_error_id.empty(),
                            .edited =
                                [this, id](std::string text) {
                                  Act([id, text = std::move(text)](const Controller& c) { c.setIssuer(id, text); });
                                },
                            // an address is judged once the person has left the field
                            .left = [this, id] { Act([id](const Controller& c) { c.leaveIssuer(id); }); }}});
    items.push_back(
        {.key = "client",
         .part = kit::Field{.label = Loc("client_id"),
                            .text = winrt::to_hstring(form.client_id),
                            .fill = id,
                            .enabled = enabled,
                            .edited = [this, id](std::string text) {
                              Act([id, text = std::move(text)](const Controller& c) { c.setClientId(id, text); });
                            }}});
    kit::Choice auths{.name = Loc("team_provider_connect"),
                      .chosenKey = form.auth_id,
                      .chosen = [this, id](const std::string& auth) {
                        Act([id, auth](const Controller& c) { c.setAuth(id, auth); });
                      }};
    for (const std::string& auth : ValuesOf(form.auths)) auths.options.push_back({auth, AuthWords(auth)});
    if (!auths.options.empty()) items.push_back({.key = "auth", .part = std::move(auths)});
    if (form.needs_secret) {
      items.push_back(
          {.key = "secret",
           .part = kit::Field{.label = Loc("team_auth_client_secret"),
                              .fill = secretFill_,
                              .secret = true,
                              .enabled = enabled,
                              .edited = [this, id](std::string text) {
                                Act([id, text = std::move(text)](const Controller& c) { c.setClientSecret(id, text); });
                              }}});
    }
  }

  // ---- the directory's sync ----

  // A new token, or the sync turned off: asked once, then the token to copy or what
  // went wrong.
  void ShowSync(const Sync* sync) {
    if (!sync) {
      sync_.Close();
      return;
    }
    const int64_t id = sync->id;
    const bool makes = sync->act_id == urnet::SidecarTeamSyncNewToken;
    const bool done = sync->state_id == urnet::SidecarTeamStepDone;
    const bool told = done || sync->state_id == urnet::SidecarTeamStepFailed;
    const hstring title = SyncWords(makes);
    kit::Action act;
    if (!told) {
      act = {.label = makes ? Loc("create") : title,
             .run = [this, id] { Act([id](const Controller& c) { c.confirmSync(id); }); },
             .danger = !makes || sync->ends_token,
             .busy = sync->state_id == urnet::SidecarTeamStepSending};
    }
    SheetParts parts = ActParts(title, std::move(act));
    if (!told) {
      parts.items.push_back(WordsItem("effect", !makes             ? Loc("team_sync_turn_off_effect")
                                                : sync->ends_token ? Loc("team_sync_new_token_effect")
                                                                   : Loc("team_secret_once")));
    }
    if (told) AddSaid(parts.items, "refused", RefusalText(sync->error_id, sync->error_message), kit::Tone::Danger);
    if (done && !sync->secret.empty()) {
      parts.givesOnce = true;
      parts.items.push_back(WordsItem("once", Loc("team_secret_once")));
      parts.items.push_back(
          {.key = "made",
           .part = kit::Group{{CopyRow("token", title, {},
                                       [this, text = sync->secret] {
                                         if (Copy(winrt::to_hstring(text), true)) sync_.Taken();
                                       }),
                               CopyRow("address", NameText(sync->url), {},
                                       [this, text = sync->url] { Copy(winrt::to_hstring(text)); })}}});
    } else if (done && RefusalText(sync->error_id, sync->error_message).empty()) {
      AddSaid(parts.items, "off", Loc("off"), kit::Tone::Neutral);
    }
    sync_.Show(root(), context(), std::move(parts),
               [this, id] { Act([id](const Controller& c) { c.closeSync(id); }); });
  }

  FootedColumn column_;
  // moves when the secret has to be typed again
  int64_t secretFill_ = 1;
  bool failed_ = false;
  // the question about a key that stands in the form's sheet, 0 for none
  int64_t keyAsked_ = 0;
  // last, so they close while what they draw still stands
  SheetSlot form_;
  SheetSlot sync_;
  ProviderChangeSheet change_{
      context(),
      {.setSecret =
           [this](int64_t id, std::string secret) {
             Act([id, secret = std::move(secret)](const Controller& c) { c.setNewSecret(id, secret); });
           },
       .confirm = [this](int64_t id) { Act([id](const Controller& c) { c.confirmChange(id); }); },
       .close = [this](int64_t id) { Act([id](const Controller& c) { c.closeChange(id); }); }}};
};

// ---- to look at with no account ------------------------------------------------

Snapshot Sample(bool connected) {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.sync_known = true;
  if (connected) {
    urnet::SidecarTeamProviderRow provider;
    provider.id = "1";
    provider.issuer = "https://login.northwind.example/oauth2/default";
    provider.client_id = "0oa9f3k2urnetwork";
    provider.can_renew = provider.used = true;
    snapshot.providers = urnet::SidecarTeamProviderRowList{provider};
    snapshot.required_known = snapshot.required = true;
    snapshot.sync_on = true;
    snapshot.sync_url = "https://example.com/scim/v2/northwind";
  }
  return snapshot;
}

Snapshot SampleForm() {
  Snapshot snapshot = Sample(false);
  Form form;
  form.id = 1;
  form.state_id = urnet::SidecarTeamStepEdit;
  form.issuer = "login.northwind";
  form.issuer_error_id = urnet::SidecarTeamFieldInvalid;
  form.auths = urnet::StringList{urnet::SidecarTeamAuthPrivateKeyJwt, urnet::SidecarTeamAuthClientSecret};
  form.auth_id = urnet::SidecarTeamAuthClientSecret;
  form.needs_secret = true;
  snapshot.form = std::move(form);
  return snapshot;
}

Snapshot SampleSync(const char* act, const char* step) {
  Snapshot snapshot = Sample(true);
  Sync sync;
  sync.id = 1;
  sync.act_id = act;
  sync.state_id = step;
  sync.ends_token = true;
  if (sync.state_id == urnet::SidecarTeamStepDone) {
    sync.secret = "a-sample-that-opens-nothing";
    sync.url = snapshot.sync_url;
  }
  snapshot.sync = std::move(sync);
  return snapshot;
}

// Without a directory sync, and two people outside since a provider was removed.
Snapshot SampleLate() {
  Snapshot snapshot = Sample(true);
  snapshot.sync_on = false;
  snapshot.access_days = 7;
  snapshot.tells_days = true;
  urnet::SidecarTeamLatePersonList late;
  constexpr int64_t kEnded = 1'797'861'600'000;
  for (const auto& [id, email, chosen] : {std::tuple{"1", "ada@northwind.example", true},
                                          std::tuple{"2", "tomas.lindqvist@northwind.example", false}}) {
    urnet::SidecarTeamLatePerson person;
    person.member_id = id;
    person.email = email;
    person.role_id = urnet::SidecarTeamRoleMember;
    person.end_millis = kEnded;
    person.chosen = chosen;
    late.push_back(std::move(person));
  }
  snapshot.late = std::move(late);
  return snapshot;
}

Snapshot SampleChange(const char* act) {
  Snapshot snapshot = SampleLate();
  urnet::SidecarTeamSignInChange change;
  change.id = 1;
  change.act_id = act;
  change.state_id = urnet::SidecarTeamStepConfirm;
  change.issuer = ValuesOf(snapshot.providers).front().issuer;
  change.needs_secret = change.act_id == urnet::SidecarTeamSignInRenew;
  change.ends_required = change.act_id == urnet::SidecarTeamSignInRemove;
  change.can_send = !change.needs_secret;
  if (change.act_id == urnet::SidecarTeamSignInReadmit) change.people = snapshot.late;
  snapshot.change = std::move(change);
  return snapshot;
}

Snapshot SampleKeys(bool two) {
  Snapshot snapshot = Sample(true);
  snapshot.groups_waiting_count = 2;
  urnet::SidecarTeamSignInKeys keys;
  keys.shown = true;
  keys.url = "https://example.com/oidc/northwind/jwks.json";
  urnet::SidecarTeamSignInKey used;
  used.id = "1";
  used.state_id = urnet::SidecarTeamKeyUsed;
  used.made_millis = 1'766'000'000'000;
  used.pem = "a public key";
  keys.keys = urnet::SidecarTeamSignInKeyList{used};
  if (two) {
    used.id = "2";
    used.state_id = urnet::SidecarTeamKeyNext;
    used.can_use = true;
    keys.keys->push_back(used);
  }
  keys.can_new = !two;
  snapshot.keys = std::move(keys);
  return snapshot;
}

Snapshot SampleKeyForm() {
  Snapshot snapshot = SampleForm();
  snapshot.form->auth_id = urnet::SidecarTeamAuthPrivateKeyJwt;
  snapshot.form->needs_secret = false;
  snapshot.form->needs_key = true;
  snapshot.keys = urnet::SidecarTeamSignInKeys{};
  snapshot.keys->can_make = true;
  return snapshot;
}

}  // namespace

void AddTeamSignIn(Areas& areas) {
  areas.AddScreen(kTeamSignIn, MakesScreen<TeamSignInScreen>());
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<TeamSignInScreen>(std::move(sample)),
                            .at = {{kTeam, ""}, {kTeamSignIn, ""}}});
  };
  add("team-sign-in", Sample(true));
  add("team-sign-in-none", Sample(false));
  add("team-sign-in-form", SampleForm());
  add("team-sign-in-late", SampleLate());
  add("team-sign-in-renew", SampleChange(urnet::SidecarTeamSignInRenew));
  add("team-sign-in-remove", SampleChange(urnet::SidecarTeamSignInRemove));
  add("team-sign-in-readmit", SampleChange(urnet::SidecarTeamSignInReadmit));
  add("team-sign-in-key", SampleKeys(false));
  Snapshot use = SampleKeys(true);
  add("team-sign-in-keys", use);
  use.change = urnet::SidecarTeamSignInChange{};
  use.change->id = 1;
  use.change->act_id = urnet::SidecarTeamSignInUseKey;
  use.change->state_id = urnet::SidecarTeamStepConfirm;
  use.change->key_fresh = use.change->can_send = true;
  add("team-sign-in-use-key", std::move(use));
  add("team-sign-in-key-form", SampleKeyForm());
  add("team-sync-new", SampleSync(urnet::SidecarTeamSyncNewToken, urnet::SidecarTeamStepConfirm));
  add("team-sync-token", SampleSync(urnet::SidecarTeamSyncNewToken, urnet::SidecarTeamStepDone));
}

}  // namespace urnw::sidecar::account
