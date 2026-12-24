// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/HarnessesScreen.h"

#include <optional>
#include <utility>

#include "Sidecar/Areas/Bot/AgentParts.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/EnclaveSheet.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarHarnessesViewController;
using Snapshot = urnet::SidecarHarnessesSnapshot;
using Harness = urnet::SidecarHarnessRow;

// a list of this many has no search and no filters (DESIGN-UI.md "small")
constexpr int64_t kSmallCount = 12;

constexpr wchar_t kComputerGlyph[] = L"\xE977";
constexpr wchar_t kEnclaveGlyph[] = L"\xE950";

hstring HarnessName(const Harness& harness) {
  return harness.name.empty() ? Loc("remote_harnesses_unnamed") : NameText(harness.name);
}

kit::End HarnessStatus(const std::string& status) {
  if (status == urnet::SidecarHarnessWorking) return kit::End::Status(kit::Dot::Working, Loc("bot_harnesses_working"));
  if (status == urnet::SidecarHarnessReady) {
    return kit::End::Status(kit::Dot::Good, Loc("remote_harnesses_state_reachable"));
  }
  if (status == urnet::SidecarHarnessDenied) return kit::End::Status(kit::Dot::Offline, Loc("bot_run_denied"));
  if (status == urnet::SidecarHarnessNotAnswering) {
    return kit::End::Status(kit::Dot::Offline, Loc("remote_harnesses_state_not_answering"));
  }
  if (status == urnet::SidecarHarnessStopped) return kit::End::Status(kit::Dot::Idle, Loc("bot_harnesses_not_ready"));
  return kit::End::Status(kit::Dot::Idle, Loc("remote_harnesses_state_unknown"));
}

kit::End HereStatus(const std::string& status) {
  if (status == urnet::SidecarHarnessWorking) return kit::End::Status(kit::Dot::Working, Loc("bot_harnesses_working"));
  if (status == urnet::SidecarHarnessReady) return kit::End::Status(kit::Dot::Good, Loc("bot_harnesses_ready"));
  return kit::End::Status(kit::Dot::Offline, Loc("bot_harnesses_not_ready"));
}

class HarnessesScreen final : public ListScreen<Controller, Snapshot, Harness> {
 public:
  explicit HarnessesScreen(const ScreenContext& context)
      : ListScreen(context, Loc("bot_harnesses_title"), Loc("remote_harnesses_failed"),
                   {.row = [this](const Harness& harness) { return RowOf(harness); }},
                   {.atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewest(at); }); }}),
        create_(page()),
        enclave_(root(), context,
                 [this](auto open, auto draw) -> EnclaveSheet::Holder& {
                   return Hold<EnclaveSheet::Controller, EnclaveSheet::Snapshot>(std::move(open), std::move(draw));
                 }),
        key_([this](const std::string&) { return KeySheet(); }, [this](const std::string&) { DecideKey(false); }) {
    page().SetMenu({{.label = Loc("skills_featured"), .run = [this] { this->context().open({"T54", ""}); }}});
  }

  void OpenController() {
    Open(
        [query = query_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          Controller controller = sidecar.openHarnessesViewController(api);
          if (const std::string words = query->Get(); controller && !words.empty()) controller.search("", words);
          return controller;
        });
  }

  void ShowEnclave(const EnclaveSheet::Snapshot& sample) { enclave_.Draw(&sample); }
  void ShowAgents(const std::string& key) {
    openKey_ = key;
    DrawAgents();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (!snapshot) {
      shown_.reset();
      openKey_.clear();
      CloseInner();
      ShowList(nullptr, {ReadItem(nullptr, Words({}))});
      create_.Show({});
      ShowKey();
      return;
    }
    shown_ = *snapshot;
    // the list holds the rows
    shown_->rows.reset();
    std::vector<kit::Item> head;
    AddHere(head);
    head.push_back({.key = "devices", .part = kit::SectionTitle{Loc("remote_harnesses_devices")}});
    if (HasContent(*snapshot)) AddFound(head);
    head.push_back(ReadItem(snapshot, Words(snapshot->read ? snapshot->read->error_id : std::string())));
    ShowList(snapshot, std::move(head));
    create_.Show({.label = Loc("bot_harnesses_create"), .run = [this] { enclave_.Open(); }});
    DrawAgents();
    ShowKey();
  }

 private:
  static ReadWords Words(const std::string& errorId) {
    const bool refused = errorId == urnet::SidecarHarnessErrorRefused;
    return {.empty = std::wstring(Loc("remote_harnesses_none")),
            .failed = std::wstring(Loc("remote_harnesses_failed")),
            .unavailable = std::wstring(refused ? Loc("remote_harnesses_refused") : Loc("remote_harnesses_failed")),
            .notAllowed = std::wstring(Loc("remote_harnesses_refused"))};
  }

  // ---- this device ----

  void AddHere(std::vector<kit::Item>& items) {
    const auto& here = shown_->here;
    const bool isOpen = here && here->status != urnet::SidecarHarnessNotOpen;
    kit::Row device{.key = "here", .title = Loc("bot_run_this_device"), .glyph = kComputerGlyph};
    if (here) device.end = HereStatus(here->status);
    if (isOpen) device.supporting = AgentCount(here->agent_count);
    kit::Group group{{std::move(device)}};
    if (shown_->key) {
      const std::string& state = shown_->key->state;
      kit::Row key{.key = "key", .title = Loc("bot_harnesses_key_review"), .end = kit::End::Go(), .enabled = isOpen};
      if (state == urnet::SidecarHarnessKeyRegistered) key.supporting = Loc("bot_harnesses_key_registered");
      if (state == urnet::SidecarHarnessKeyFailed) key.supporting = Loc("bot_harnesses_key_failed");
      if (state == urnet::SidecarHarnessKeyReading || state == urnet::SidecarHarnessKeySending) {
        key.end = kit::End::Busy(Loc("loading"));
      }
      // listing the devices never registers it: that is a review of its own
      key.press = [this] { Act([](const Controller& c) { c.reviewKey(); }); };
      group.rows.push_back(std::move(key));
    }
    items.push_back({.key = "this-device", .part = std::move(group)});
  }

  static hstring AgentCount(int64_t count) { return SayCount("bot_harnesses_agents", count, CountIn(count)); }

  void ShowKey() {
    const bool asks = shown_ && shown_->key &&
                      (shown_->key->state == urnet::SidecarHarnessKeyReview ||
                       shown_->key->state == urnet::SidecarHarnessKeySending);
    key_.Show(root(), context(), asks ? "key" : "");
  }
  // What is registered, whole, before the person agrees to exactly it.
  SheetParts KeySheet() {
    const urnet::SidecarHarnessKey& key = *shown_->key;
    SheetParts sheet{.title = Loc("bot_harnesses_key_confirm")};
    sheet.items.push_back({.key = "facts",
                           .part = kit::Facts{{{Loc("network"), NameText(key.network_id)},
                                               {Loc("device"), NameText(key.device_id)}}}});
    // compared letter by letter, so each is told from the others
    sheet.items.push_back({.key = "print-title", .part = kit::SectionTitle{Loc("bot_harnesses_key_fingerprint")}});
    sheet.items.push_back({.key = "print", .part = kit::Words{NameText(key.fingerprint), kit::WordsUse::Code}});
    sheet.items.push_back({.key = "scope", .part = kit::Note{Loc("bot_harnesses_key_scope")}});
    sheet.action = {.label = Loc("bot_harnesses_key_confirm"),
                    .run = [this] { DecideKey(true); },
                    .busy = key.state == urnet::SidecarHarnessKeySending,
                    .agrees = true};
    sheet.asked = key.network_id + "\n" + key.device_id + "\n" + key.fingerprint;
    return sheet;
  }
  void DecideKey(bool agreed) {
    if (!shown_ || !shown_->key) return;
    Act([review = shown_->key->review, agreed](const Controller& c) { c.decideKey(review, agreed); });
  }

  // ---- the other devices ----

  void AddFound(std::vector<kit::Item>& items) {
    const Snapshot& now = *shown_;
    if (kSmallCount < now.device_count + now.enclave_count) {
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("bot_harnesses_search"),
                                           .query = winrt::to_hstring(now.query),
                                           .changed = [this](std::string query) { Search(shown_->filter, query); }}});
      kit::Filters states;
      const auto add = [&](const char* filter, const hstring& name, int64_t count) {
        states.filters.push_back({filter, FactsLine({name, hstring{CountIn(count)}}), now.filter == filter});
      };
      add(urnet::SidecarHarnessFilterWorking, Loc("bot_harnesses_working"), now.working_count);
      add(urnet::SidecarHarnessFilterReady, Loc("bot_harnesses_ready"), now.ready_count);
      add(urnet::SidecarHarnessFilterAway, Loc("remote_harnesses_state_not_answering"), now.away_count);
      states.toggled = [this](const std::string& filter, bool on) {
        Search(on ? filter : std::string(), query_->Get());
      };
      items.push_back({.key = "states", .part = std::move(states)});
    }
    if (now.no_match) items.push_back(MessageItem("no-match", Loc("bot_harnesses_no_match")));
    if (0 < now.working_count) {
      items.push_back({.key = "join", .part = kit::Note{Loc("remote_harnesses_join_hint")}});
    }
  }
  void Search(const std::string& filter, const std::string& query) {
    query_->Set(query);
    Act([filter, query](const Controller& c) { c.search(filter, query); });
  }

  // One line for a harness: its name, how many agents it has, how it stands.
  kit::Row RowOf(const Harness& harness) {
    const int64_t count = static_cast<int64_t>(ValuesOf(harness.agents).size());
    kit::Row row{.key = harness.key,
                 .title = HarnessName(harness),
                 .glyph = harness.kind == urnet::SidecarHarnessEnclave ? kEnclaveGlyph : kComputerGlyph,
                 .end = HarnessStatus(harness.status),
                 .selected = harness.key == openKey_};
    if (0 < count) {
      row.supporting = AgentCount(count);
      row.press = [this, key = harness.key] {
        openKey_ = key;
        DrawAgents();
      };
    }
    return row;
  }

  // What runs on the one that is open, on a page of its own.
  void DrawAgents() {
    const Harness* harness = openKey_.empty() ? nullptr : list().Find(openKey_);
    if (!harness || ValuesOf(harness->agents).empty()) {
      openKey_.clear();
      CloseInner();
      return;
    }
    OpenInner(openKey_, HarnessName(*harness), [this] {
      openKey_.clear();
      CloseInner();
    });
    kit::Group agents;
    for (const auto& agent : *harness->agents) {
      agents.rows.push_back({.key = "agent-" + agent.agent_id,
                             .title = NameText(agent.name.empty() ? agent.agent_id : agent.name),
                             .supporting = NameText(agent.model),
                             .end = AgentStatus(agent.status)});
    }
    ShowInner({{.key = "agents", .part = std::move(agents)}});
  }

  std::optional<Snapshot> shown_;  // without its rows
  const std::shared_ptr<KeptText> query_ = std::make_shared<KeptText>();
  std::string openKey_;
  PageAct create_;
  EnclaveSheet enclave_;
  // last, so it closes while what it draws still stands
  OneSheet key_;
};

// ---- previews ------------------------------------------------------------------

Harness SampleHarness(const char* kind, std::string name, const char* status) {
  Harness harness;
  harness.key = std::string(kind) + ":" + name;
  harness.version = 1;
  harness.kind = kind;
  harness.name = std::move(name);
  harness.status = status;
  return harness;
}

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  snapshot.here = urnet::SidecarHarnessHere{urnet::SidecarHarnessWorking, 3};
  snapshot.key.emplace();
  Harness laptop = SampleHarness(urnet::SidecarHarnessDevice, "Dana's laptop", urnet::SidecarHarnessWorking);
  laptop.agents = {{"a1", "build1", "Qwen3.8 27B", urnet::SidecarHarnessAgentWorking},
                   {"a2", "release-notes", "Qwen3.8 27B", urnet::SidecarHarnessAgentWaiting},
                   {"a3", "", "Llama 4 Scout", urnet::SidecarHarnessAgentIdle}};
  Harness enclave = SampleHarness(urnet::SidecarHarnessEnclave, "nightly-checks", urnet::SidecarHarnessReady);
  enclave.agents = {{"a4", "checker", "Qwen3 Coder 480B", urnet::SidecarHarnessAgentIdle}};
  std::vector<Harness> rows{laptop, SampleHarness(urnet::SidecarHarnessDevice, "Workstation", urnet::SidecarHarnessNotAnswering),
                            enclave, SampleHarness(urnet::SidecarHarnessEnclave, "render-farm", urnet::SidecarHarnessStopped)};
  snapshot.device_count = 2;
  snapshot.enclave_count = 2;
  snapshot.working_count = snapshot.ready_count = snapshot.away_count = 1;
  SampleRows(snapshot.list, snapshot.rows, urnet::SidecarHarnessRowList(std::move(rows)));
  return snapshot;
}

Snapshot SampleState(const char* state, const char* errorId = "") {
  Snapshot snapshot;
  snapshot.version = 1;
  snapshot.here = urnet::SidecarHarnessHere{urnet::SidecarHarnessReady, 1};
  snapshot.key.emplace();
  snapshot.read = SampleRead(state, "none", state == std::string_view(urnet::SidecarReadFailed));
  snapshot.read->error_id = errorId;
  return snapshot;
}

EnclaveSheet::Snapshot SampleChoice() {
  EnclaveSheet::Snapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  snapshot.sheet = urnet::SidecarComputeSheetTask;
  snapshot.launch.emplace();
  snapshot.launch->read = SampleRead(urnet::SidecarReadContent);
  snapshot.launch->name = "nightly-checks";
  snapshot.launch->shape = "16 cores, 64 GB";
  snapshot.launch->provider = snapshot.launch->provider_name = "Seller 4";
  snapshot.launch->reserve = true;
  snapshot.launch->reserve_nano_usd = 86'400'000'000;
  snapshot.launch->seller_count = 9;
  snapshot.shapes = {"8 cores, 32 GB", "16 cores, 64 GB"};
  const auto seller = [](const char* provider, const char* name, const char* region, int64_t hour, int64_t more, bool chosen) {
    urnet::SidecarComputeSellerRow row;
    row.key = row.provider = provider;
    row.provider_name = name;
    row.region_claim = region;
    row.hour_nano_usd = hour;
    row.more_nano_usd = more;
    row.chosen = chosen;
    return row;
  };
  snapshot.sellers = {seller("Seller 4", "Seller 4", "Finland", 120'000'000, 0, true),
                      seller("Seller 11", "Seller 11", "Germany", 134'500'000, 10'440'000'000, false),
                      seller("cathedral", "Cathedral", "", 150'000'000, 21'600'000'000, false)};
  snapshot.button = urnet::SidecarComputeButton{};
  snapshot.button->act = urnet::SidecarComputeActReview;
  snapshot.button->state = urnet::SidecarComputeButtonReady;
  return snapshot;
}

EnclaveSheet::Snapshot SampleTerms() {
  EnclaveSheet::Snapshot snapshot = SampleChoice();
  snapshot.launch->state = urnet::SidecarComputeLaunchReview;
  urnet::SidecarComputeLaunchTerms terms;
  terms.name = "nightly-checks";
  terms.shape = "16 cores, 64 GB";
  terms.provider = terms.provider_name = "Seller 4";
  terms.region_claim = "Finland";
  terms.hour_nano_usd = 120'000'000;
  terms.reserve = true;
  terms.reserve_nano_usd = 86'400'000'000;
  snapshot.launch->terms = terms;
  urnet::SidecarComputeDisclosure disclosure;
  disclosure.id = "enclave:seller";
  disclosure.version = 3;
  disclosure.asks = "Allow this machine's holder to run your agents?";
  disclosure.summary = "Your agents' files and prompts are decrypted in this machine's memory while they run.";
  disclosure.exposed_lines = {"Files and prompts of the agents that run there, to whoever holds the machine, by an attack no "
                              "check can detect"};
  disclosure.private_lines = {"Mail, storage and sessions of your other devices"};
  snapshot.launch->disclosure = disclosure;
  snapshot.button->act = urnet::SidecarComputeActAcknowledge;
  return snapshot;
}

template <class Then>
Areas::Factory MakesHarnesses(Snapshot sample, Then then) {
  return [sample = std::move(sample), then](const ScreenContext& context) {
    auto screen = std::make_shared<HarnessesScreen>(context);
    screen->ShowSample(sample);
    then(*screen);
    return screen;
  };
}

}  // namespace

void AddHarnesses(Areas& areas) {
  areas.AddScreen("T2", [](const ScreenContext& context) {
    auto screen = std::make_shared<HarnessesScreen>(context);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, Areas::Factory detail) {
    AddBotPreview(areas, name, {}, std::move(detail));
  };
  const auto nothing = [](HarnessesScreen&) {};
  add("bot.harnesses", MakesHarnesses(Sample(), nothing));
  add("bot.harnesses-agents",
      MakesHarnesses(Sample(), [](HarnessesScreen& screen) { screen.ShowAgents("device:Dana's laptop"); }));
  Snapshot key = Sample();
  key.key = urnet::SidecarHarnessKey{urnet::SidecarHarnessKeyReview, 1, "5f0c2a9e-6f0b-4b7e-9d53-0a8f3c1b7d21",
                                     "b1d7e3aa-1c34-4f5f-8a77-2e9d6c0f4a10",
                                     "SHA256:uNiVztksCsDhcc0u9e8BgrJXVGDZR3yKkqZ1aVw2X5E"};
  add("bot.harnesses-key", MakesHarnesses(key, nothing));
  add("bot.harnesses-empty", MakesHarnesses(SampleState(urnet::SidecarReadEmpty), nothing));
  // what a desktop shows: the daemon has no list of the member's other devices
  add("bot.harnesses-refused",
      MakesHarnesses(SampleState("unavailable", urnet::SidecarHarnessErrorRefused), nothing));
  add("bot.create", MakesHarnesses(Sample(), [](HarnessesScreen& screen) { screen.ShowEnclave(SampleChoice()); }));
  add("bot.create-terms", MakesHarnesses(Sample(), [](HarnessesScreen& screen) { screen.ShowEnclave(SampleTerms()); }));
}

}  // namespace urnw::sidecar::bot
