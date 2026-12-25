// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/TopLine.h"

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>

namespace urnw::sidecar {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace automation = xaml::Automation;

TopLine::TopLine() {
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
  automation::AutomationProperties::SetLiveSetting(words_, automation::Peers::AutomationLiveSetting::Polite);
  controls::Grid::SetColumn(action_, 1);
  root_.Children().Append(words_);
  root_.Children().Append(action_);
}

void TopLine::Say(const kit::hstring& line, std::string_view kindId) {
  words_.Text(line);
  root_.Visibility(line.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
  if (kindId_ == kindId) return;
  kindId_ = kindId;
  if (line.empty()) return;
  if (const auto peer = automation::Peers::FrameworkElementAutomationPeer::FromElement(words_)) {
    peer.RaiseAutomationEvent(automation::Peers::AutomationEvents::LiveRegionChanged);
  }
}

void TopLine::SetAction(const std::optional<kit::Action>& action) {
  action_.Child(nullptr);
  if (action) action_.Child(kit::MakeButton(*action, kit::Weight::Text));
}

}  // namespace urnw::sidecar
