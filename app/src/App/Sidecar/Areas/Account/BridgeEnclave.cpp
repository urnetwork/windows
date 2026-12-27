// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/BridgeEnclave.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Bot/ModelWords.h"
#include "Sidecar/Areas/Bot/RemoteScreen.h"
#include "Sidecar/Areas/Bot/TierParts.h"
#include "Sidecar/Areas/Compute/PlanWords.h"
#include "Sidecar/Core/EnclaveInternetWords.h"
#include "Sidecar/Core/ListWindow.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;

namespace {

// "a, b, 2 more"
hstring NamesAndMore(std::vector<hstring> names, int64_t moreCount) {
  if (0 < moreCount) names.push_back(SayCount("bridge_holds_more", moreCount, std::wstring{kit::CountText(moreCount)}));
  return hstring{bot::NamesIn(names)};
}

struct State {
  kit::Dot dot = kit::Dot::Idle;
  hstring words;
};

// None where it couldn't be asked: a dot would say what nobody knows.
std::optional<State> EnclaveState(const std::string& stateId) {
  if (stateId == urnet::SidecarBridgeEnclaveStarting) return State{kit::Dot::Working, Loc("cloud_state_starting")};
  if (stateId == urnet::SidecarBridgeEnclaveRunning) return State{kit::Dot::Good, Loc("bridge_enclave_running")};
  if (stateId == urnet::SidecarBridgeEnclaveStopping) return State{kit::Dot::Working, Loc("cloud_state_stopping")};
  if (stateId == urnet::SidecarBridgeEnclaveStopped) return State{kit::Dot::Idle, Loc("bridge_enclave_stopped")};
  if (stateId == urnet::SidecarBridgeEnclaveFailed) return State{kit::Dot::Failed, Loc("bridge_enclave_failed")};
  return std::nullopt;
}

std::optional<State> HarnessState(const std::string& statusId) {
  if (statusId == urnet::SidecarHarnessWorking) return State{kit::Dot::Working, Loc("bot_harnesses_working")};
  if (statusId == urnet::SidecarBridgeHarnessWaiting) return State{kit::Dot::Waiting, Loc("bot_agent_status_waiting")};
  if (statusId == urnet::SidecarHarnessReady) return State{kit::Dot::Good, Loc("bot_harnesses_ready")};
  if (statusId == urnet::SidecarHarnessDenied) return State{kit::Dot::Offline, Loc("bot_run_denied")};
  if (statusId == urnet::SidecarHarnessNotAnswering) {
    return State{kit::Dot::Offline, Loc("remote_harnesses_state_not_answering")};
  }
  if (statusId == urnet::SidecarHarnessStopped) return State{kit::Dot::Idle, Loc("bot_harnesses_not_ready")};
  return std::nullopt;
}

// The device's own harness tells how many sessions it has, also none; a connected one from
// two on, as its row tells of a single one by itself.
hstring SessionsOf(const urnet::SidecarBridgeHarness& harness) {
  if (harness.name.empty()) return bot::SessionsText(harness.status_id, harness.agent_count);
  return 1 < harness.agent_count ? bot::SessionsText(harness.status_id, harness.agent_count) : hstring{};
}

// How it stands, and what a press opens.
void EndHarnessRow(kit::Row& row, const urnet::SidecarBridgeHarness& harness,
                   const std::function<void(const urnet::SidecarBridgeHarness&)>& open) {
  const std::optional<State> state = HarnessState(harness.status_id);
  if (harness.open_id.empty()) {
    if (state) row.end = kit::End::Status(state->dot, state->words);
    return;
  }
  row.end = state ? kit::End::Go(state->dot, state->words) : kit::End::Go();
  row.press = [open, harness] { open(harness); };
}

// Whose machine it is, where the seller's name doesn't say it.
void AddHolder(std::vector<kit::Item>& items, const char* key, const std::string& holderId) {
  if (holderId == compute::kCathedral) items.push_back(NoteItem(key, Loc("compute_holder_cathedral")));
}

// A way to the internet, "" where nobody knows it.
hstring InternetWay(const std::string& modeId, const std::string& name) {
  const char* key = InternetWayKey(modeId);
  if (!key) return {};
  return modeId == urnet::SidecarBridgeInternetExit ? Say(key, InSentence(name)) : Loc(key);
}

hstring WordsOf(const char* key) { return key ? Loc(key) : hstring{}; }

kit::Row InternetRow(const urnet::SidecarBridgeInternet& internet, std::function<void()> open) {
  const char* note = InternetNoteKey(internet.state_id, internet.reason_id, internet.chosen_id);
  const bool names = internet.state_id == urnet::SidecarBridgeInternetUnasked ||
                     internet.reason_id == urnet::SidecarBridgeInternetChanging;
  const hstring chosen = InternetWay(internet.chosen_id, internet.chosen_name);
  // what it has now, as it says itself
  const hstring way = InternetWay(internet.mode_id, internet.mode_name);
  kit::Row row{.key = "enclave-internet",
               .title = Loc("approval_field_internet"),
               .supporting = FactsLine({note && names ? Say(note, InSentence(chosen)) : WordsOf(note),
                                        WordsOf(InternetStepKey(internet.step_id))})};
  if (internet.step_id == urnet::SidecarBridgeInternetChecking) {
    row.end = kit::End::Busy(row.title);
  } else if (internet.can_change) {
    row.end = kit::End::Go(way);
    row.press = std::move(open);
  } else {
    row.end = kit::End::Value(way);
  }
  return row;
}

// Whether its agents may use the person's own keys at AI providers.
kit::Row KeysRow(const urnet::SidecarBridgeProviderKeys& keys, std::function<void(bool on)> turn) {
  const hstring title = Loc("provider_keys_title");
  return {.key = "enclave-keys",
          .title = title,
          .supporting = Loc("bridge_enclave_keys_note"),
          .end = keys.step_id == urnet::SidecarBridgeStepWorking ? kit::End::Busy(title)
                                                                 : kit::End::Switch(keys.is_on, std::move(turn)),
          .enabled = keys.can_change || keys.step_id == urnet::SidecarBridgeStepWorking};
}

}  // namespace

hstring HoldsWords(const urnet::SidecarBridgeDeviceRow& device) {
  std::vector<hstring> names;
  for (const urnet::SidecarBridgeHold& hold : ValuesOf(device.holds)) {
    names.push_back(hold.kind_id == urnet::SidecarBridgeHoldEnclave ? Loc("bridge_enclave")
                    : hold.text.empty()                             ? Loc("bridge_harness")
                                                                    : NameText(hold.text));
  }
  return NamesAndMore(std::move(names), device.holds_more_count);
}

hstring GoAppsWords(const urnet::SidecarBridgeDeviceRow& device) {
  std::vector<hstring> names;
  for (const std::string& app : ValuesOf(device.go_apps)) names.push_back(NameText(app));
  if (names.empty()) return {};
  return Say("bridge_go_apps", InSentence(NamesAndMore(std::move(names), device.go_apps_more_count)));
}

std::optional<kit::End> EnclaveEnd(const std::string& stateId) {
  if (stateId.empty()) return std::nullopt;
  const std::optional<State> state = EnclaveState(stateId);
  return state ? kit::End::Go(state->dot, state->words) : kit::End::Go();
}

kit::hstring EnclaveDeletionText(const urnet::SidecarBridgeEnclave& enclave) {
  return enclave.delete_loses_work ? Loc("bridge_enclave_delete_body_work") : Loc("bridge_enclave_delete_body");
}

void AddEnclaveFacts(std::vector<kit::Item>& items, const urnet::SidecarBridgeEnclave& enclave,
                     std::function<void()> stop, std::function<void()> deletes, std::function<void()> support,
                     std::function<void()> internet, std::function<void(bool on)> keys) {
  const hstring title = Loc("bridge_enclave");
  items.push_back({.key = "enclave-title", .part = kit::SectionTitle{title}});
  const std::optional<State> stands = EnclaveState(enclave.state_id);
  const bool stopping = enclave.stop_step_id == urnet::SidecarBridgeStepWorking;
  kit::Row state{.key = "enclave-state",
                 .title = stands ? stands->words : title,
                 .whole = true,
                 .supporting = FactsLine(
                     {enclave.tier_off ? Loc("model_tiers_enclave_off") : hstring{},
                      enclave.stop_step_id == urnet::SidecarBridgeStepFailed ? Loc("compute_launch_failed") : hstring{}})};
  if (stopping) {
    state.end = kit::End::Busy(state.title);
  } else if (enclave.can_stop) {
    state.end = kit::End::Act({.label = Loc("bridge_enclave_stop"), .run = std::move(stop), .danger = true});
  }
  items.push_back({.key = "enclave", .part = kit::Group{{std::move(state)}}});
  if (enclave.stop_cause == urnet::SidecarBridgeStopHold) {
    items.push_back(MessageItem("enclave-hold", Loc("compute_hold"),
                                kit::Action{.label = Loc("storage_move_support"), .run = std::move(support)}));
  }
  kit::Facts facts;
  if (!enclave.machine.empty()) facts.facts.push_back({Loc("compute_launch_machine"), NameText(enclave.machine)});
  if (!enclave.seller_name.empty()) {
    facts.facts.push_back({.label = Loc("bridge_enclave_seller"),
                           .value = NameText(enclave.seller_name),
                           .pill = bot::TierPill(enclave.tier_id)});
  }
  if (0 < enclave.hour_nano_usd) {
    facts.facts.push_back({Loc("compute_launch_price"), compute::PerHour(enclave.hour_nano_usd)});
  }
  if (!facts.facts.empty()) items.push_back({.key = "enclave-facts", .part = std::move(facts)});
  AddHolder(items, "enclave-holder", enclave.holder_id);
  if (enclave.internet) {
    items.push_back(
        {.key = "enclave-online", .part = kit::Group{{InternetRow(*enclave.internet, std::move(internet))}}});
  }
  if (enclave.provider_keys) {
    items.push_back({.key = "enclave-keys", .part = kit::Group{{KeysRow(*enclave.provider_keys, std::move(keys))}}});
    if (enclave.provider_keys->step_id == urnet::SidecarBridgeStepFailed) {
      items.push_back({.key = "enclave-keys-failed",
                       .part = kit::Words{compute::ErrorWords(enclave.provider_keys->error_id, Loc("compute_launch_failed"))}});
    }
  }
  const bool deleting = enclave.delete_step_id == urnet::SidecarBridgeStepWorking;
  const bool failed = enclave.delete_step_id == urnet::SidecarBridgeStepFailed;
  if (!enclave.can_delete && !deleting && !failed) return;
  items.push_back({.key = "enclave-delete",
                   .part = kit::Actions{{{.label = Loc("bridge_enclave_delete"),
                                          .run = std::move(deletes),
                                          .danger = true,
                                          .busy = deleting}}}});
  if (deleting) items.push_back(NoteItem("enclave-delete-waits", Loc("bridge_enclave_delete_waits")));
  if (failed) items.push_back(NoteItem("enclave-delete-failed", Loc("compute_launch_failed")));
}

std::vector<kit::Item> KeysQuestionItems(const urnet::SidecarBridgeProviderKeys& keys) {
  std::vector<kit::Item> items{WordsItem("keys", Loc("bridge_enclave_keys_body"))};
  if (const char* warning = EnclaveKeysWarningOf(keys.warning_id).key) items.push_back(WordsItem("keys-warning", Loc(warning)));
  return items;
}

std::vector<kit::Item> InternetWayItems(const urnet::SidecarBridgeInternet& internet,
                                        const std::function<void(const std::string& key)>& choose) {
  kit::Group group;
  for (const auto& choice : ValuesOf(internet.choices)) {
    kit::Row row{.key = "way:" + choice.key,
                 .title = InternetWay(choice.mode_id, choice.name),
                 .whole = true,
                 .supporting = WordsOf(InternetWhyNotKey(choice.is_available, choice.why_not_id)),
                 .end = kit::End::Choice(choice.is_chosen),
                 .enabled = choice.is_available};
    if (choice.is_available) row.press = [choose, key = choice.key] { choose(key); };
    group.rows.push_back(std::move(row));
  }
  return {{.key = "ways", .part = std::move(group)}, NoteItem("ways-note", Loc("bridge_internet_note"))};
}

std::vector<kit::Item> InternetQuestionItems(const urnet::SidecarBridgeInternet& internet) {
  std::vector<kit::Item> items{WordsItem("way", InternetWay(internet.asked_id, internet.asked_name))};
  if (const char* follows = InternetWarningKey(internet.warning_id)) items.push_back(WordsItem("follows", Loc(follows)));
  return items;
}

void AddHarnesses(std::vector<kit::Item>& items, const std::vector<urnet::SidecarBridgeHarness>& harnesses,
                  std::function<void(const urnet::SidecarBridgeHarness&)> open) {
  if (harnesses.empty()) return;
  items.push_back({.key = "harnesses-title", .part = kit::SectionTitle{Loc("bot_harnesses_title")}});
  kit::Group group;
  for (const urnet::SidecarBridgeHarness& harness : harnesses) {
    kit::Row row{.key = "harness:" + harness.key,
                 .title = harness.name.empty() ? Loc("bridge_harness") : NameText(harness.name),
                 .pill = bot::TierPill(harness.tier_id),
                 .supporting = FactsLine({NameText(harness.text), SessionsOf(harness)})};
    EndHarnessRow(row, harness, open);
    group.rows.push_back(std::move(row));
  }
  items.push_back({.key = "harnesses", .part = std::move(group)});
}

std::vector<kit::Item> HarnessSessionItems(const urnet::SidecarBridgeHarness& harness,
                                           const std::function<void(const urnet::SidecarBridgeHarness&)>& open) {
  kit::Group group;
  for (const urnet::SidecarBridgeHarness& session : ValuesOf(harness.sessions)) {
    kit::Row row{.key = "session:" + session.key,
                 .title = NameText(session.text.empty() ? harness.name : session.text),
                 .pill = bot::TierPill(session.tier_id)};
    EndHarnessRow(row, session, open);
    group.rows.push_back(std::move(row));
  }
  return {{.key = "sessions", .part = std::move(group)}};
}

void OpenHarness(const ScreenContext& context, const std::shared_ptr<const OpenAgent>& openAgent,
                 const urnet::SidecarBridgeHarness& harness, const urnet::SidecarBridgeDeviceRow* device) {
  const std::string& to = harness.open_id;
  if (to == urnet::SidecarBridgeOpenRun && device && device->whose_id == "this_device") {
    // the session is this device's own: Bot goes on with it
    if (openAgent && *openAgent) (*openAgent)(context, harness.agent_id);
  } else if (to == urnet::SidecarBridgeOpenRun) {
    context.follow(Section::Bot, {bot::RouteOf({harness.harness_key, harness.agent_id, harness.run_id,
                                                device ? device->name : std::string(),
                                                harness.text.empty() ? harness.name : harness.text})});
  } else if (to == urnet::SidecarBridgeOpenAgents) {
    context.follow(Section::Bot, {{"T2", harness.harness_key}});
  } else if (to == urnet::SidecarBridgeOpenAttached) {
    context.follow(Section::Bot, {{"T19", harness.attached_run_id}});
  } else if (to == urnet::SidecarBridgeOpenAttachedRuns) {
    context.follow(Section::Bot, {{"T19", ""}});
  }
}

std::vector<kit::Item> NewEnclaveItems(const urnet::SidecarBridgeNewEnclave& made, const NewEnclaveActs& acts) {
  const bool waiting = made.state_id == urnet::SidecarBridgeMakeWaiting;
  std::vector<kit::Item> items;
  std::vector<kit::Action> buttons{{.label = Loc("bridge_new_enclave"),
                                    .run = [make = acts.make, version = made.version] { make(version); },
                                    .enabled = !waiting,
                                    .busy = made.state_id == urnet::SidecarBridgeMakeConfirming}};
  if (waiting) buttons.push_back({.label = Loc("cancel"), .run = acts.cancel});
  items.push_back({.key = "make", .part = kit::Actions{std::move(buttons)}});
  if (waiting) items.push_back(NoteItem("make-waits", Loc("bridge_enclave_waits")));
  if (made.state_id == urnet::SidecarBridgeMakeFailed) {
    items.push_back(NoteItem("make-failed", Loc("compute_launch_failed")));
  }
  if (!made.one_tap) return items;
  // what the tap spends, whole
  items.push_back(bot::PillLineItem("make-terms", FactsLine({NameText(made.machine), NameText(made.seller_name)}),
                                    bot::TierPill(made.tier_id), compute::PerHour(made.hour_nano_usd)));
  if (0 < made.month_nano_usd) {
    items.push_back(NoteItem("make-month",
                             Say("bridge_enclave_month",
                                 std::wstring{kit::MoneyText(made.month_nano_usd, kit::MoneyForm::Exact)})));
  }
  AddHolder(items, "make-holder", made.holder_id);
  return items;
}

void SampleEnclaves(urnet::SidecarBridgeSnapshot& snapshot) {
  urnet::SidecarBridgeNewEnclave made;
  made.version = 1;
  made.one_tap = true;
  made.machine = "4 vCPU, 8 GB";
  made.seller_name = "Example Cloud";
  made.tier_id = urnet::SidecarModelTierEnterprise;
  made.hour_nano_usd = 120'000'000;
  made.month_nano_usd = 86'400'000'000;
  snapshot.new_enclave = made;

  if (snapshot.device_rows && !snapshot.device_rows->empty()) {
    urnet::SidecarBridgeDeviceRow& own = snapshot.device_rows->front();
    own.holds = urnet::SidecarBridgeHoldList{{urnet::SidecarBridgeHoldHarness, ""},
                                             {urnet::SidecarBridgeHoldHarness, "Codex"},
                                             {urnet::SidecarBridgeHoldName, "api.example.net"}};
    own.holds_more_count = 2;
    own.go_apps = urnet::StringList{"dispatch", "sensor-map"};
    urnet::SidecarBridgeDeviceRow& cloud = snapshot.device_rows->back();
    cloud.key = "enclave:e1";
    cloud.name = "agents-1";
    cloud.status_id = urnet::SidecarBridgeStatusOk;
    cloud.enclave_state_id = urnet::SidecarBridgeEnclaveRunning;
    cloud.tier_id = urnet::SidecarModelTierEnterprise;
  }
  if (!snapshot.device) return;
  urnet::SidecarBridgeEnclave enclave;
  enclave.id = "e1";
  enclave.version = 1;
  enclave.state_id = urnet::SidecarBridgeEnclaveRunning;
  enclave.machine = "4 vCPU, 8 GB";
  enclave.seller_name = "Example Cloud";
  enclave.tier_id = urnet::SidecarModelTierEnterprise;
  enclave.hour_nano_usd = 120'000'000;
  enclave.can_stop = enclave.can_delete = enclave.delete_loses_work = true;
  urnet::SidecarBridgeInternet internet;
  internet.state_id = urnet::SidecarBridgeInternetReady;
  internet.mode_id = internet.chosen_id = urnet::SidecarBridgeInternetAuto;
  internet.can_change = true;
  internet.choices = urnet::SidecarBridgeInternetChoiceList{
      {"none", urnet::SidecarBridgeInternetNone, "", false, true, ""},
      {"auto", urnet::SidecarBridgeInternetAuto, "", true, true, ""},
      {"exit:1", urnet::SidecarBridgeInternetExit, "studio-desktop", false, false, urnet::SidecarBridgeInternetPolicy},
      {"direct", urnet::SidecarBridgeInternetDirect, "", false, false, urnet::SidecarBridgeInternetAfterInput}};
  enclave.internet = internet;
  enclave.provider_keys = urnet::SidecarBridgeProviderKeys{};
  enclave.provider_keys->can_change = true;
  snapshot.enclave = enclave;
  urnet::SidecarBridgeHarness own;
  own.key = "own";
  own.agent_count = 3;
  own.status_id = urnet::SidecarHarnessWorking;
  own.open_id = urnet::SidecarBridgeOpenAgents;
  own.harness_key = "1";
  urnet::SidecarBridgeHarness codex;
  codex.key = "codex";
  codex.name = "Codex";
  codex.text = "clock skew in the token test";
  codex.status_id = urnet::SidecarBridgeHarnessWaiting;
  codex.tier_id = urnet::SidecarModelTierNotPrivate;
  codex.open_id = urnet::SidecarBridgeOpenSessions;
  codex.agent_count = 2;
  urnet::SidecarBridgeHarness session = codex;
  session.key = "codex:1";
  session.agent_count = 1;
  session.open_id = urnet::SidecarBridgeOpenAttached;
  session.attached_run_id = "r1";
  urnet::SidecarBridgeHarness other = session;
  other.key = "codex:2";
  other.text = "release notes";
  other.status_id = urnet::SidecarHarnessWorking;
  other.attached_run_id = "r2";
  codex.sessions = urnet::SidecarBridgeHarnessList{session, other};
  snapshot.harnesses = urnet::SidecarBridgeHarnessList{own, codex};
}

}  // namespace urnw::sidecar::account
