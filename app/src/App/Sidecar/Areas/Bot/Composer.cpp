// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/Composer.h"

#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using xaml::Automation::AutomationProperties;

namespace {

constexpr double kControlHeight = kit::kControlHeight;

controls::ColumnDefinition ColumnOf(xaml::GridUnitType unit) {
  controls::ColumnDefinition column;
  column.Width(xaml::GridLengthHelper::FromValueAndType(1, unit));
  return column;
}

void PutAt(const controls::Grid& grid, const kit::FrameworkElement& element, int column) {
  controls::Grid::SetColumn(element, column);
  grid.Children().Append(element);
}

}  // namespace

Composer::Composer(const hstring& automationId, Acts acts)
    : acts_(std::move(acts)), field_({}, automationId, {.edited = acts_.edited, .entered = acts_.send}) {
  line_.MinHeight(kControlHeight);
  line_.ColumnDefinitions().Append(ColumnOf(xaml::GridUnitType::Star));
  line_.ColumnDefinitions().Append(ColumnOf(xaml::GridUnitType::Auto));
  line_.ColumnDefinitions().Append(ColumnOf(xaml::GridUnitType::Auto));
  send_ = kit::MakeButton({.label = Loc("send"), .run = [this] { acts_.send(); }}, kit::Weight::Primary);
  sending_.Width(kit::kRingSize);
  sending_.Height(kit::kRingSize);
  sendPlace_.VerticalAlignment(xaml::VerticalAlignment::Bottom);
  sendPlace_.Children().Append(send_);
  sendPlace_.Children().Append(sending_);
  more_.VerticalAlignment(xaml::VerticalAlignment::Bottom);
  // each brings its own gap, so Send ends the line where there is no menu
  sendPlace_.Margin(xaml::ThicknessHelper::FromLengths(kTight, 0, 0, 0));
  more_.Margin(xaml::ThicknessHelper::FromLengths(kTight, 0, 0, 0));
  SetShown(more_, false);
  PutAt(line_, field_.root(), 0);
  PutAt(line_, sendPlace_, 1);
  PutAt(line_, more_, 2);
}

void Composer::Show(State state) {
  field_.SetName(state.name, state.hint);
  field_.SetReadOnly(state.sending || state.off);
  field_.SetMuted(state.off);
  SetShown(sendPlace_, !state.off);
  if (state.off) state.more.clear();
  const hstring sendName = state.sendName.empty() ? Loc("send") : state.sendName;
  if (AutomationProperties::GetName(send_) != sendName) {
    AutomationProperties::SetName(send_, sendName);
    controls::ToolTipService::SetToolTip(send_, winrt::box_value(sendName));
    AutomationProperties::SetName(sending_, sendName);
  }
  send_.IsEnabled(state.canSend && !state.sending);
  // the word stays, unseen, so the button keeps its size
  send_.Opacity(state.sending ? 0 : 1);
  sending_.IsActive(state.sending);
  SetShown(sending_, state.sending);

  std::wstring shown;
  for (const kit::Action& action : state.more) shown += action.label + (action.enabled ? L"\n" : L" off\n");
  if (std::exchange(moreShown_, shown) == shown) return;
  SetShown(more_, !state.more.empty());
  if (state.more.empty()) {
    more_.Child(nullptr);
    return;
  }
  const controls::Button menu = kit::MakeMenuButton(std::move(state.more));
  AutomationProperties::SetName(menu, state.moreName);
  controls::ToolTipService::SetToolTip(menu, winrt::box_value(state.moreName));
  more_.Child(menu);
}

}  // namespace urnw::sidecar::bot
