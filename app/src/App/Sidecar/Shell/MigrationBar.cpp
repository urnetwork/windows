// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/MigrationBar.h"

#include <algorithm>
#include <chrono>

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include "Localization.h"
#include "PageContext.h"
#include "StatsFormat.h"
#include "Strings.h"

namespace urnw::sidecar {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace automation = xaml::Automation;

namespace {

// "" for a kind this app has no words for, which then shows nothing.
std::wstring LineOf(const urnet::SidecarShellBar& bar) {
  const std::wstring size = Widen(FormatByteCountCompact(bar.byte_count));
  const std::wstring holder = Widen(bar.holder_name);
  const std::wstring destination = Widen(bar.destination_name);
  if (bar.kind_id == "waiting") {
    return PluralFormat("migration_bar_waiting", bar.repo_count, bar.repo_count, size, holder, destination);
  }
  if (bar.kind_id == "moving") {
    const std::wstring moved = Widen(FormatByteCountCompact(bar.moved_byte_count));
    return Format("migration_bar_moving", destination, moved, size);
  }
  if (bar.kind_id == "skipped" && bar.skipped_repo_names && !bar.skipped_repo_names->empty()) {
    const std::wstring repo = Widen(bar.skipped_repo_names->front());
    return Format("migration_bar_skipped", repo, holder);
  }
  if (bar.kind_id == "countdown") {
    // part of a day is a day, as the sdk counts it for the balance's own notice
    constexpr int64_t kDayMillis = 24 * 60 * 60 * 1000;
    const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
    const int64_t days = std::max<int64_t>(1, (bar.ends_at_millis - now + kDayMillis - 1) / kDayMillis);
    return PluralFormat("compute_storage_delete_days", days, days);
  }
  return {};
}

const char* ActionKeyOf(std::string_view actionId) {
  if (actionId == "move") return "migration_bar_move";
  if (actionId == "open") return "migration_bar_open";
  if (actionId == "review") return "migration_bar_review";
  return nullptr;
}

}  // namespace

MigrationBar::MigrationBar(std::function<void(const std::string& screenId)> act) : act_(std::move(act)) {
  root_.Style(kit::StyleOf(L"KitTopBarStyle"));
  root_.Visibility(xaml::Visibility::Collapsed);
  controls::ColumnDefinition start;
  start.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
  controls::ColumnDefinition end;
  end.Width(xaml::GridLengthHelper::Auto());
  root_.ColumnDefinitions().Append(start);
  root_.ColumnDefinitions().Append(end);
  words_ = kit::MakeText(L"KitDetailTextStyle");
  words_.VerticalAlignment(xaml::VerticalAlignment::Center);
  // another kind of news is said once; its numbers move without a word
  automation::AutomationProperties::SetLiveSetting(words_, automation::Peers::AutomationLiveSetting::Polite);
  action_ = controls::Border();
  controls::Grid::SetColumn(action_, 1);
  root_.Children().Append(words_);
  root_.Children().Append(action_);
}

void MigrationBar::Show(const urnet::SidecarShellBar& bar) {
  const std::wstring line = LineOf(bar);
  words_.Text(line);
  root_.Visibility(line.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
  const char* label = ActionKeyOf(bar.action_id);
  if (actionId_ != bar.action_id) {
    actionId_ = bar.action_id;
    action_.Child(nullptr);
    if (label) {
      action_.Child(kit::MakeButton({.label = pages::Loc(label),
                                     .run = [act = act_, screenId = bar.screen_id] { act(screenId); }},
                                    kit::Weight::Text));
    }
  }
  if (kindId_ == bar.kind_id) return;
  kindId_ = bar.kind_id;
  if (line.empty()) return;
  if (const auto peer = automation::Peers::FrameworkElementAutomationPeer::FromElement(words_)) {
    peer.RaiseAutomationEvent(automation::Peers::AutomationEvents::LiveRegionChanged);
  }
}

}  // namespace urnw::sidecar
