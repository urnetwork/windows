// The Team's identity provider and its directory sync (TM8). The sync's token is given
// once: copied from the sheet, and gone with it.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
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
      // not shown where it isn't known, which is never told as off
      if (snapshot->sync_known) {
        items.push_back({.key = "sync-title", .part = kit::SectionTitle{Loc("team_sync")}});
        items.push_back({.key = "sync", .part = kit::Group{SyncRows(*snapshot)}});
      }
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
    ShowForm(snapshot && snapshot->form ? &*snapshot->form : nullptr);
    ShowSync(snapshot && snapshot->sync ? &*snapshot->sync : nullptr);
  }

 private:
  static std::vector<kit::Row> ProviderRows(const Snapshot& snapshot) {
    std::vector<kit::Row> rows;
    const bool required = snapshot.required_known && snapshot.required;
    for (const auto& provider : ValuesOf(snapshot.providers)) {
      rows.push_back({.key = provider.id,
                      .title = NameText(provider.issuer),
                      .whole = true,
                      .supporting = FactsLine(
                          {NameText(provider.client_id), required ? Loc("team_provider_required") : hstring{}})});
    }
    if (rows.empty()) rows.push_back({.key = "none", .title = Loc("team_provider_none")});
    return rows;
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

  void ShowForm(const Form* form) {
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
      AddSaid(parts.foot, "why", TeamReason(form->send_reason_id), kit::Tone::Neutral);
      AddSaid(parts.foot, "refused", RefusalText(form->error_id, form->error_message), kit::Tone::Danger);
    }
    form_.Show(root(), context(), std::move(parts),
               [this, id] { Act([id](const Controller& c) { c.closeConnect(id); }); });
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
      parts.items.push_back(WordsItem("once", Loc("team_secret_once")));
      parts.items.push_back(
          {.key = "made",
           .part = kit::Group{{CopyRow("token", title, {},
                                       [this, text = sync->secret] { Copy(winrt::to_hstring(text), true); }),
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
  // last, so they close while what they draw still stands
  SheetSlot form_;
  SheetSlot sync_;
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
  add("team-sync-new", SampleSync(urnet::SidecarTeamSyncNewToken, urnet::SidecarTeamStepConfirm));
  add("team-sync-token", SampleSync(urnet::SidecarTeamSyncNewToken, urnet::SidecarTeamStepDone));
}

}  // namespace urnw::sidecar::account
