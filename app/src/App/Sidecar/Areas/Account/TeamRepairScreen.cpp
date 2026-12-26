// An Owner whom the Team's own provider keeps out repairs its sign-in: the provider's page
// of the Team (TM8) alone, with no way into the rest of the Team. The app shows it over
// everything (MainWindow::OpenTeamRepair), to somebody who may be signed in to nothing. It
// ends by itself after minutes.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamProviderChange.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::TeamRepairViewController;
using Snapshot = urnet::TeamRepairSnapshot;
using kit::hstring;
using pages::Loc;

hstring EndedText(const std::string& id) {
  if (id == urnet::TeamRepairErrorRefused) return Loc("team_repair_refused");
  if (id == urnet::TeamRepairErrorUsed) return Loc("team_repair_used");
  return Loc("team_repair_expired");
}

class TeamRepairScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  TeamRepairScreen(const ScreenContext& context, std::function<Controller()> open)
      : ControllerScreen(context, Loc("team_identity_provider")) {
    SetBody(column_.root());
    if (open) OpenAlone(std::move(open));
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    std::vector<kit::Item> items;
    if (snapshot && !snapshot->network_name.empty()) {
      page().SetTitle(Say("team_repair_title", InSentence(snapshot->network_name)));
    }
    // it is given once: with none there is nothing to open again
    const bool ended = !snapshot || snapshot->state_id == urnet::TeamRepairEnded;
    if (ended) {
      items.push_back(MessageItem("ended", EndedText(snapshot ? snapshot->error_id : std::string())));
    } else {
      items.push_back(WordsItem("why", Say("team_repair_why", InSentence(snapshot->network_name))));
      if (snapshot->state_id != urnet::TeamRepairReady) {
        items.push_back({.key = "read", .part = ReadOf(*snapshot)});
      }
      // what was read before stays while it is read again
      if (auto rows = ProviderRows(*snapshot); !rows.empty()) {
        items.push_back({.key = "providers", .part = kit::Group{std::move(rows)}});
      }
      if (snapshot->reason_id == urnet::TeamRepairErrorOtherOwner) {
        items.push_back(NoteItem("other-owner", Loc("team_repair_other_owner")));
      }
    }
    column_.Show(std::move(items));
    const bool next = snapshot && !snapshot->next_id.empty();
    column_.SetWords(!next                                            ? hstring{}
                     : snapshot->next_id == urnet::TeamRepairNextTeam ? Loc("team_repair_next_team")
                                                                      : Loc("team_repair_next_own"));
    if (ended || next) {
      page().SetFoot({{.label = Loc("sign_in"), .run = context().back}});
    } else {
      page().SetFoot({});
    }
    change_.Show(root(), !ended && snapshot->change ? &*snapshot->change : nullptr);
  }

 private:
  kit::Read ReadOf(const Snapshot& snapshot) {
    kit::Read read{.retry = [this] { Refresh(); }};
    if (snapshot.state_id == urnet::TeamRepairReading) {
      read.view.body = ReadBody::Loading;
    } else {
      read.view.body = ReadBody::Message;
      read.view.message = Localized("sidecar_state_unavailable");
      read.view.canRetry = true;
    }
    return read;
  }

  std::vector<kit::Row> ProviderRows(const Snapshot& snapshot) {
    std::vector<kit::Row> rows;
    const auto& providers = ValuesOf(snapshot.providers);
    for (const auto& provider : providers) {
      ProviderActs acts;
      if (snapshot.can_renew && provider.can_renew) {
        acts.renew = [this, id = provider.id] { Act([id](const Controller& c) { c.openRenew(id); }); };
      }
      if (snapshot.can_remove) {
        acts.remove = [this, id = provider.id] { Act([id](const Controller& c) { c.openRemove(id); }); };
      }
      AddProvider(rows, provider, 1 < providers.size(), snapshot.required, std::move(acts));
    }
    if (snapshot.can_not_require) {
      // it shows what is so until the change is confirmed, and is turned off alone
      rows.push_back({.key = "require",
                      .title = Loc("team_provider_require"),
                      .end = kit::End::Switch(snapshot.required, [this](bool on) {
                        if (!on) Act([](const Controller& c) { c.openNotRequire(); });
                      })});
    }
    return rows;
  }

  FootedColumn column_;
  // last, so it closes while what it draws still stands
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

Snapshot Sample(const char* state) {
  Snapshot snapshot;
  snapshot.state_id = state;
  snapshot.network_name = "northwind";
  if (snapshot.state_id == urnet::TeamRepairReady) {
    urnet::SidecarTeamProviderRow provider;
    provider.id = "1";
    provider.issuer = "https://login.northwind.example/oauth2/default";
    provider.client_id = "0oa9f3k2urnetwork";
    provider.can_renew = provider.used = true;
    snapshot.providers = urnet::SidecarTeamProviderRowList{provider};
    snapshot.required = snapshot.can_renew = snapshot.can_remove = snapshot.can_not_require = true;
  }
  return snapshot;
}

Snapshot SampleNext() {
  Snapshot snapshot = Sample(urnet::TeamRepairReady);
  snapshot.required = snapshot.can_not_require = false;
  snapshot.next_id = urnet::TeamRepairNextOwn;
  return snapshot;
}

Snapshot SampleEnded() {
  Snapshot snapshot = Sample(urnet::TeamRepairEnded);
  snapshot.error_id = urnet::TeamRepairErrorExpired;
  return snapshot;
}

}  // namespace

std::shared_ptr<Screen> MakeTeamRepair(const ScreenContext& context,
                                       std::function<urnet::TeamRepairViewController()> open) {
  return std::make_shared<TeamRepairScreen>(context, std::move(open));
}

void AddTeamRepairSamples(Areas& areas) {
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail =
                                [sample = std::move(sample)](const ScreenContext& context) {
                                  auto screen = std::make_shared<TeamRepairScreen>(context, nullptr);
                                  screen->ShowSample(sample);
                                  return screen;
                                },
                            .at = {{"team_repair", ""}}});
  };
  add("team-repair", Sample(urnet::TeamRepairReady));
  add("team-repair-next", SampleNext());
  add("team-repair-ended", SampleEnded());
}

}  // namespace urnw::sidecar::account
