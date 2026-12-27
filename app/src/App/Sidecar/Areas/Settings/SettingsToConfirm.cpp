// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/SettingsToConfirm.h"

#include <tuple>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Core/SettingToConfirmWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::settings {

using kit::hstring;
using pages::Loc;

namespace {

// One of the setting's own words, as its page has it.
hstring WordOf(const std::string& key, const std::string& word) {
  if (key == urnet::SidecarSettingApprovals && word == "ask") return Loc("settings_auto_approval_ask");
  if (key == urnet::SidecarSettingModelsSearchEngine) {
    if (word == urnet::SidecarModelSearchEngineAuto) return Loc("models_search_engine_auto");
    // the companies' own names
    if (word == urnet::SidecarModelSearchEngineBrave) return L"Brave";
    if (word == urnet::SidecarModelSearchEngineParallel) return L"Parallel";
  }
  if (word == "auto") return Loc("auto");
  if (word == "on") return Loc("on");
  if (word == "off") return Loc("off");
  return NameText(word);
}

}  // namespace

hstring SettingName(const std::string& key) {
  const char* name = SettingNameKey(key);
  return name ? Loc(name) : NameText(key);
}

hstring SettingValueWords(const std::string& key, const urnet::SidecarSettingValue& value) {
  if (value.kind == urnet::SidecarSettingValueOn) return Loc("on");
  if (value.kind == urnet::SidecarSettingValueOff) return Loc("off");
  if (value.kind == urnet::SidecarSettingValueWord) return WordOf(key, value.text);
  if (value.kind == urnet::SidecarSettingValueText) return NameText(value.text);
  if (value.kind == urnet::SidecarSettingValueList) {
    std::vector<hstring> lines;
    for (const std::string& item : ValuesOf(value.items)) lines.push_back(NameText(item));
    return lines.empty() ? Loc("settings_confirm_list_none") : bot::RowLines(lines);
  }
  if (value.kind == urnet::SidecarSettingValueFields) {
    std::vector<hstring> lines;
    for (const auto& field : ValuesOf(value.fields)) {
      lines.push_back(FactsLine({NameText(field.name), WordOf(key, field.value)}));
    }
    return lines.empty() ? Loc("settings_confirm_list_none") : bot::RowLines(lines);
  }
  if (key == urnet::SidecarSettingModelsSearchEngine) return Loc("models_search_engine_auto");
  return Loc("default_option");
}

hstring RemovedDevice(const std::string& name) {
  return name.empty() ? Loc("settings_confirm_no_device") : NameText(name);
}

hstring SettingReasonWords(const urnet::SidecarSettingToConfirm& setting) {
  const char* reason = SettingReasonKey(setting.reason);
  if (!reason) return {};
  if (setting.reason == urnet::SidecarSettingUnread) return Loc(reason);
  return Say(reason, InSentence(RemovedDevice(setting.device_name)));
}

void AddSettingsToConfirm(std::vector<kit::Item>& items, const std::string& key,
                          const std::vector<urnet::SidecarSettingToConfirm>& settings) {
  for (const auto& setting : settings) {
    const std::string at = key + "-" + setting.key;
    items.push_back({.key = at + "-title", .part = kit::SectionTitle{SettingName(setting.key)}});
    const hstring device = Say("settings_confirm_theirs", InSentence(RemovedDevice(setting.device_name)));
    kit::Facts facts;
    if (setting.value) {
      facts.facts.push_back({Loc("settings_confirm_yours"), SettingValueWords(setting.key, *setting.value)});
    }
    if (setting.theirs) facts.facts.push_back({device, SettingValueWords(setting.key, *setting.theirs)});
    if (!facts.facts.empty()) items.push_back({.key = at, .part = std::move(facts)});
    if (const hstring reason = SettingReasonWords(setting); !reason.empty()) {
      items.push_back({.key = at + "-reason", .part = kit::Note{reason}});
    }
  }
}

SettingsWaiting::SettingsWaiting(SidecarHost& host)
    : host_(host),
      holder_(host.MakeLoops(), [this](const std::shared_ptr<const Snapshot>& snapshot) { Take(snapshot.get()); }) {}

void SettingsWaiting::OnHost() {
  if (sample_) return;
  const std::shared_ptr<const Attached> attached = host_.attached();
  const std::optional<uint64_t> generation = attached ? std::optional(host_.generation()) : std::nullopt;
  if (generation == openedFor_) return;
  openedFor_ = generation;
  // another member's is nobody's here
  Take(nullptr);
  if (!attached) {
    holder_.Close();
    return;
  }
  holder_.Open([attached] { return attached->sidecar.openSettingsToConfirmViewController(*attached->api); });
}

void SettingsWaiting::ShowSample(Snapshot sample) {
  sample_ = true;
  Take(&sample);
}

void SettingsWaiting::Take(const Snapshot* snapshot) {
  const auto told = [this] { return std::tuple(count(), any(), modelsWait()); };
  const auto before = told();
  shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
  if (before == told()) return;
  std::erase_if(listeners_, [](const auto& listener) { return listener.expired(); });
  // one may open a screen that listens, or close one
  const auto listeners = listeners_;
  for (const auto& listener : listeners) {
    if (const Listening living = listener.lock()) (*living)();
  }
}

int64_t SettingsWaiting::count() const {
  return shown_ && shown_->settings ? static_cast<int64_t>(shown_->settings->size()) : 0;
}

bool SettingsWaiting::any() const {
  return 0 < count() || (shown_ && shown_->not_used && !shown_->not_used->empty());
}

bool SettingsWaiting::modelsWait() const { return shown_ && shown_->models_wait; }

SettingsWaiting::Listening SettingsWaiting::Listen(std::function<void()> changed) {
  auto listening = std::make_shared<const std::function<void()>>(std::move(changed));
  listeners_.push_back(listening);
  return listening;
}

void AddSettingsWaiting(std::vector<kit::Item>& items, const SettingsWaiting* waiting, std::function<void()> open,
                        hstring supporting) {
  if (!waiting || waiting->count() == 0) return;
  items.push_back({.key = "settings-to-confirm",
                   .part = kit::Group{{{.key = kSettingsToConfirm,
                                        .title = Loc("settings_confirm_title"),
                                        .whole = true,
                                        .supporting = std::move(supporting),
                                        .end = kit::End::Go(CountText(waiting->count())),
                                        .press = std::move(open)}}}});
}

// ---- to look at with no account ------------------------------------------------------

namespace {

urnet::SidecarSettingToConfirmRow SampleSetting(const char* id, const char* kind, const char* text, const char* reason) {
  urnet::SidecarSettingToConfirmRow row;
  row.setting = urnet::SidecarSettingToConfirm{};
  row.setting->key = id;
  row.setting->value = urnet::SidecarSettingValue{};
  row.setting->value->kind = kind;
  row.setting->value->text = text;
  row.setting->reason = reason;
  row.setting->device_name = "old-laptop";
  row.choice = urnet::SidecarSettingChoiceKeep;
  return row;
}

}  // namespace

SettingsWaiting::Snapshot SampleSettingsToConfirm() {
  SettingsWaiting::Snapshot now;
  now.read = SampleRead(urnet::SidecarReadContent);
  urnet::SidecarSettingToConfirmRow unclear = SampleSetting(urnet::SidecarSettingModelsResidency, urnet::SidecarSettingValueList, "",
                                  urnet::SidecarSettingUnclear);
  unclear.setting->value->items = urnet::StringList{"DE", "FR"};
  unclear.setting->theirs = unclear.setting->value;
  unclear.setting->theirs->items = urnet::StringList{"US"};
  unclear.can_choose_theirs = true;
  unclear.choice = urnet::SidecarSettingChoiceNone;
  urnet::SidecarSettingToConfirmRow models = SampleSetting(urnet::SidecarSettingModelsAllow, urnet::SidecarSettingValueList, "",
                                 urnet::SidecarSettingReset);
  now.settings = urnet::SidecarSettingToConfirmRowList{
      SampleSetting(urnet::SidecarSettingApprovals, urnet::SidecarSettingValueWord, "ask", urnet::SidecarSettingWritten),
      models, unclear};
  urnet::SidecarSettingNotUsed unused;
  unused.key = urnet::SidecarSettingCacheLonger;
  unused.value = urnet::SidecarSettingValue{};
  unused.value->kind = urnet::SidecarSettingValueWord;
  unused.value->text = "auto";
  now.not_used = urnet::SidecarSettingNotUsedList{unused};
  now.models_wait = now.can_confirm = true;
  now.chosen_count = 2;
  now.revision = "1";
  return now;
}

}  // namespace urnw::sidecar::settings
