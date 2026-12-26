// The page "Settings to confirm" (owner decision 1452): each setting that waits since a device
// was removed, with what is in use, what that device had set and why it waits, and one button
// that writes all that is chosen. Of a setting whose two values can't be told apart by which
// is stricter neither is chosen for the person.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <memory>
#include <string>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Areas/Settings/SettingsToConfirm.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::settings {

using kit::hstring;

namespace {

using Controller = urnet::SidecarSettingsToConfirmViewController;
using Snapshot = urnet::SidecarSettingsToConfirmSnapshot;
using Setting = urnet::SidecarSettingToConfirmRow;

class SettingsToConfirmScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit SettingsToConfirmScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("settings_confirm_title")),
        page_(AskedPage::Make([this](std::vector<kit::Action> foot) { page().SetFoot(std::move(foot)); })) {
    SetBody(page_->root());
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openSettingsToConfirmViewController(api);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    std::vector<kit::Item> items;
    Asked asked;
    std::vector<kit::Action> foot;
    // nothing waits: the page says so to somebody who came from a notification that is old
    items.push_back(ReadItem(snapshot, {.empty = std::wstring(Loc("settings_approvals_empty")),
                                        .failed = std::wstring(Loc("load_failed"))}));
    const bool any = snapshot && snapshot->settings && !snapshot->settings->empty();
    if (any) {
      if (snapshot->models_wait) {
        AddSaid(items, "models", Loc("settings_confirm_models_wait"), kit::Tone::Caution);
      } else if (snapshot->remote_models_wait) {
        AddSaid(items, "models", Loc("settings_confirm_remote_wait"), kit::Tone::Caution);
      }
      items.push_back({.key = "line", .part = kit::Note{Loc("settings_confirm_line")}});
      for (const Setting& row : *snapshot->settings) {
        if (!row.setting) continue;
        AddRow(items, row, !snapshot->is_saving);
        // what the person chose doesn't make it another request
        asked.request += row.setting->key + "\n" + row.setting->reason + "\n" + row.setting->device_id + "\n";
        for (const auto& value : {row.setting->value, row.setting->theirs}) {
          if (value) asked.request += winrt::to_string(SettingValueWords(row.setting->key, *value)) + "\n";
        }
      }
      if (!snapshot->failed_reason.empty()) {
        AddSaid(asked.said, "failed",
                snapshot->failed_reason == urnet::SidecarSettingsToConfirmChanged
                    ? Loc("settings_confirm_changed")
                    : bot::NotTakenWords(snapshot->failed_reason),
                kit::Tone::Danger);
      }
      foot.push_back({.label = FactsLine({Loc("settings_confirm_do"), 0 < snapshot->chosen_count
                                                                          ? CountText(snapshot->chosen_count)
                                                                          : hstring{}}),
                      .run =
                          [this, revision = snapshot->revision] {
                            Act([revision](const Controller& c) { c.confirm(revision); });
                          },
                      .enabled = snapshot->can_confirm,
                      .busy = snapshot->is_saving,
                      .agrees = true});
    }
    if (snapshot) AddNotUsed(items, *snapshot);
    asked.endsBefore = any ? "not-used-title" : "";
    page_->Show(std::move(items), std::move(asked), std::move(foot));
  }

 private:
  void Choose(const std::string& key, const std::string& choice) {
    Act([key, choice](const Controller& c) { c.choose(key, choice); });
  }

  void AddRow(std::vector<kit::Item>& items, const Setting& row, bool enabled) {
    const urnet::SidecarSettingToConfirm& setting = *row.setting;
    const std::string& key = setting.key;
    const auto choice = [&](const char* id, const hstring& title, const std::optional<urnet::SidecarSettingValue>& value) {
      return kit::Row{.key = key + "-" + id,
                      .title = title,
                      .whole = true,
                      .supporting = value ? SettingValueWords(key, *value) : hstring{},
                      .end = kit::End::Choice(row.choice == id),
                      .enabled = enabled,
                      // a second press leaves the setting open
                      .press = [this, key, id = std::string(id), chosen = row.choice] {
                        Choose(key, chosen == id ? urnet::SidecarSettingChoiceNone : id);
                      }};
    };
    const hstring theirs = Say("settings_confirm_theirs", InSentence(RemovedDevice(setting.device_name)));
    items.push_back({.key = key + "-title", .part = kit::SectionTitle{SettingName(key)}});
    kit::Group rows{{choice(urnet::SidecarSettingChoiceKeep, Loc("settings_confirm_yours"), setting.value)}};
    if (row.can_choose_theirs) {
      rows.rows.push_back(choice(urnet::SidecarSettingChoiceTheirs, theirs, setting.theirs));
    } else if (setting.theirs) {
      // only shown
      rows.rows.push_back({.key = key + "-shown",
                           .title = theirs,
                           .whole = true,
                           .supporting = SettingValueWords(key, *setting.theirs)});
    }
    items.push_back({.key = key, .part = std::move(rows)});
    if (const hstring reason = SettingReasonWords(setting); !reason.empty()) {
      items.push_back({.key = key + "-reason", .part = kit::Note{reason}});
    }
  }

  // They limit nothing, so nothing waits for them.
  void AddNotUsed(std::vector<kit::Item>& items, const Snapshot& now) {
    kit::Group rows;
    for (const auto& setting : ValuesOf(now.not_used)) {
      rows.rows.push_back(
          {.key = "not-used-" + setting.key,
           .title = SettingName(setting.key),
           .supporting = FactsLine({setting.value ? SettingValueWords(setting.key, *setting.value) : hstring{},
                                    Say("settings_confirm_theirs", InSentence(RemovedDevice(setting.device_name)))})});
    }
    if (rows.rows.empty()) return;
    items.push_back({.key = "not-used-title", .part = kit::SectionTitle{Loc("settings_confirm_not_used")}});
    items.push_back({.key = "not-used", .part = std::move(rows)});
    items.push_back({.key = "not-used-line", .part = kit::Note{Loc("settings_confirm_not_used_line")}});
  }

  const std::shared_ptr<AskedPage> page_;
};

}  // namespace

void AddSettingsToConfirmPage(Areas& areas) {
  areas.AddScreen(kSettingsToConfirm, MakesScreen<SettingsToConfirmScreen>());
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<SettingsToConfirmScreen>(sample),
                            .at = {{kSettingsToConfirm, ""}},
                            .waiting = sample});
  };
  Snapshot now = SampleSettingsToConfirm();
  add("settings-to-confirm", now);
  now.failed_reason = urnet::SidecarSettingsToConfirmChanged;
  now.models_wait = false;
  now.remote_models_wait = true;
  add("settings-to-confirm-changed", now);
}

}  // namespace urnw::sidecar::settings
