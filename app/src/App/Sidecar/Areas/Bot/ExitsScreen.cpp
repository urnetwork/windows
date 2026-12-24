// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/ExitsScreen.h"

#include <utility>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/ModelWords.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarModelSettingsViewController;
using Snapshot = urnet::SidecarModelSettingsSnapshot;
using Way = urnet::SidecarModelExitRow;

class ExitsScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit ExitsScreen(const ScreenContext& context) : ControllerScreen(context, Loc("models_exits_title")) {
    LoadLook();
    const std::vector<std::string> ids = IdsOf(route().argument);
    if (0 < ids.size()) provider_ = ids[0];
    if (1 < ids.size()) away_ = ids[1];
    ofKey_ = 2 < ids.size();
  }

  void OpenController() {
    Open(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return sidecar.openModelSettingsViewController(api);
        },
        [provider = provider_, away = away_](const Controller& controller) { controller.openExits(provider, away); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    std::vector<kit::Item> items;
    const auto* page = snapshot && snapshot->exits_page ? &*snapshot->exits_page : nullptr;
    if (page && page->now) provider_ = page->now->provider;
    // the controller closes its page at a choice, and this one stays, with what is in force
    if (std::exchange(open_, page != nullptr) && snapshot && !page) {
      Act([provider = provider_](const Controller& c) { c.openExits(provider, ""); });
    }
    if (snapshot && !snapshot->error_id.empty()) {
      items.push_back(NoticeItem("failed", ModelErrorWords(snapshot->error_act, snapshot->error_id), kit::Tone::Danger,
                                 [this] { Act([](const Controller& c) { c.clearError(); }); }));
    }
    if (snapshot && !ofKey_) AddCompanies(items, *snapshot);
    if (page && page->now && page->now->tee) items.push_back({.key = "tee", .part = kit::Note{Loc("models_exits_tee")}});
    items.push_back(PartReadItem("read", page ? page->read : std::optional<urnet::SidecarReadState>{},
                                 {.empty = std::wstring(Loc("models_exits_refused_policy")),
                                  .failed = std::wstring(Loc("models_unread"))}));
    if (page) AddWays(items, *page);
    Show(std::move(items));
  }

 private:
  // The companies whose calls can leave each their own way, with all of them first.
  void AddCompanies(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    const auto& exits = ValuesOf(snapshot.exits);
    if (exits.size() < 2) return;
    kit::Filters companies;
    for (const auto& exit : exits) {
      companies.filters.push_back({"company-" + exit.provider,
                                   exit.provider_name.empty() ? Loc("models_exits_all") : NameText(exit.provider_name),
                                   exit.provider == provider_});
    }
    // one is always shown: the one in use again changes nothing
    companies.toggled = [this](const std::string& key, bool) {
      Act([provider = key.substr(std::string_view("company-").size())](const Controller& c) {
        c.openExits(provider, "");
      });
    };
    items.push_back({.key = "companies", .part = std::move(companies)});
  }

  void AddWays(std::vector<kit::Item>& items, const urnet::SidecarModelExitsPage& page) {
    const bool own = page.now && page.now->own;
    kit::Group ways;
    for (const Way& way : ValuesOf(page.rows)) {
      kit::Row row{.key = way.key,
                   .title = WayWords(way.kind, way.target),
                   .whole = true,
                   // what the person decides by: a sentence for each, and none is cut
                   .supporting = FactsLine({WaySeesWords(way.kind),
                                            way.chosen && !own ? Loc("models_exits_not_chosen") : hstring{},
                                            WayRefusalWords(way)}),
                   .end = kit::End::Choice(way.chosen),
                   .enabled = way.can_choose || way.chosen};
      if (way.can_choose) {
        row.press = [this, key = way.key] { Act([key](const Controller& c) { c.chooseExit(key); }); };
      }
      ways.rows.push_back(std::move(row));
    }
    if (!ways.rows.empty()) items.push_back({.key = "ways", .part = std::move(ways)});
  }

  std::string provider_;
  std::string away_;
  bool ofKey_ = false;
  bool open_ = false;
};

// ---- previews ------------------------------------------------------------------

Way SampleWay(const char* id, const char* kind, const char* target, const char* refusedBy = "") {
  Way way;
  way.key = id;
  way.kind = kind;
  way.target = target;
  way.refused_by = refusedBy;
  way.can_choose = way.refused_by.empty();
  return way;
}

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  urnet::SidecarModelExit every;
  every.key = every.kind = urnet::SidecarModelExitDevice;
  urnet::SidecarModelExit one = every;
  one.provider = "example";
  one.provider_name = "Example Cloud";
  urnet::SidecarModelExit sealed = one;
  sealed.provider = "sealed";
  sealed.provider_name = "Sealed Models";
  sealed.tee = true;
  snapshot.exits = {every, one, sealed};
  snapshot.exits_page.emplace();
  snapshot.exits_page->read = SampleRead(urnet::SidecarReadContent);
  snapshot.exits_page->now = every;
  Way device = SampleWay("device", urnet::SidecarModelExitDevice, "");
  device.chosen = true;
  snapshot.exits_page->rows = {
      device,
      SampleWay("auto", urnet::SidecarModelExitAuto, "", "egress_mode"),
      SampleWay("auto:fi", urnet::SidecarModelExitAuto, "fi"),
      SampleWay("exit:office", urnet::SidecarModelExitNamed, "Office in Helsinki", "policy"),
      SampleWay("enclave:nightly-checks", urnet::SidecarModelExitEnclave, "nightly-checks"),
  };
  return snapshot;
}

}  // namespace

void AddExits(Areas& areas) {
  areas.AddScreen("T24", [](const ScreenContext& context) {
    auto screen = std::make_shared<ExitsScreen>(context);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, Snapshot sample) {
    AddBotPreview(areas, name, {}, MakesSample<ExitsScreen>(std::move(sample)));
  };
  add("bot.exits", Sample());
  Snapshot away = Sample();
  away.exits_page->now->own = true;
  away.exits_page->rows->front().chosen = false;
  Way& enclave = away.exits_page->rows->back();
  enclave.chosen = enclave.away = true;
  enclave.can_choose = false;
  add("bot.exits-away", std::move(away));
  Snapshot failed = Sample();
  failed.exits_page->rows.reset();
  failed.exits_page->read = SampleRead(urnet::SidecarReadFailed, "none", true);
  add("bot.exits-failed", std::move(failed));
}

}  // namespace urnw::sidecar::bot
