// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/AgentStrip.h"

#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include "Sidecar/Areas/Bot/AgentParts.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::Foundation::IInspectable;

AgentStrip::AgentStrip(Asks asks) : asks_(std::move(asks)) {
  scroller_.HorizontalScrollMode(controls::ScrollMode::Enabled);
  scroller_.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  scroller_.VerticalScrollMode(controls::ScrollMode::Disabled);
  scroller_.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
  row_.Orientation(controls::Orientation::Horizontal);
  row_.Spacing(kTight);
  scroller_.Content(row_);
  scroller_.ViewChanged(Living([this](const IInspectable&, const controls::ScrollViewerViewChangedEventArgs&) { Ask(); }));
  scroller_.SizeChanged(Living([this](const IInspectable&, const xaml::SizeChangedEventArgs&) { Ask(); }));
  row_.SizeChanged(Living([this](const IInspectable&, const xaml::SizeChangedEventArgs&) { Ask(); }));
}

void AgentStrip::Show(const std::optional<urnet::SidecarListWindow>& list,
                      const std::optional<urnet::SidecarFeedAgentList>& agents) {
  if (!list) return;
  agents_.Apply(*list, agents);
  hasOlder_ = list->has_older;
  hasNewer_ = list->has_newer;
  views_.Show(
      agents_.rows(), [](const auto& agent) { return agent->key; },
      [this](const auto& agent) { return Make(agent->key); },
      [this](size_t at, const std::shared_ptr<AgentView>& view) {
        row_.Children().InsertAt(static_cast<uint32_t>(at), view->button);
      },
      [this](size_t at) { row_.Children().RemoveAt(static_cast<uint32_t>(at)); });
  for (size_t i = 0; i < agents_.rows().size(); ++i) {
    AgentView& view = *views_.ViewAt(i);
    const auto& agent = agents_.rows()[i];
    if (std::exchange(view.row, agent.get()) != agent.get()) Draw(view, *agent);
  }
}

bool AgentStrip::Focus(const std::string& name) {
  const std::shared_ptr<AgentView>* view = views_.Find(name);
  return view && (*view)->button.Focus(xaml::FocusState::Programmatic);
}

std::shared_ptr<AgentStrip::AgentView> AgentStrip::Make(const std::string& name) {
  auto view = std::make_shared<AgentView>();
  view->button.Style(kit::StyleOf(L"BotAgentStyle"));
  view->button.CanBeScrollAnchor(true);
  view->button.Click(Living([this, name](const IInspectable&, const xaml::RoutedEventArgs&) { asks_.open(name); }));
  view->name = kit::MakeText(L"BotAgentNameStyle");
  view->facts = kit::MakeText(L"BotAgentFactsStyle");
  view->dot.VerticalAlignment(xaml::VerticalAlignment::Center);
  controls::StackPanel words;
  words.Children().Append(view->name);
  words.Children().Append(view->facts);
  controls::Grid content;
  content.ColumnSpacing(kTight);
  for (const auto unit : {xaml::GridUnitType::Auto, xaml::GridUnitType::Star}) {
    controls::ColumnDefinition column;
    column.Width(xaml::GridLengthHelper::FromValueAndType(1, unit));
    content.ColumnDefinitions().Append(column);
  }
  controls::Grid::SetColumn(words, 1);
  content.Children().Append(view->dot);
  content.Children().Append(words);
  view->button.Content(content);
  return view;
}

void AgentStrip::Draw(AgentView& view, const urnet::SidecarFeedAgent& agent) {
  const hstring name = NameText(agent.key);
  const hstring state = AgentStateWords(agent.state, agent.retired, agent.stopped);
  const hstring host = NameText(agent.host_name);
  view.dot.Child(kit::MakeDot(AgentDot(agent.state, agent.retired)));
  view.name.Text(name);
  view.facts.Text(FactsLine({state, host}));
  std::wstring spoken{name + L", " + state};
  if (!host.empty()) spoken += L", " + host;
  xaml::Automation::AutomationProperties::SetName(view.button, spoken);
  xaml::Automation::AutomationProperties::SetAutomationId(view.button, L"sidecar.agent-" + winrt::to_hstring(agent.key));
}

void AgentStrip::Ask() {
  const double at = scroller_.HorizontalOffset();
  const double room = scroller_.ViewportWidth();
  if (room <= 0 || agents_.rows().empty()) return;
  // A page read before the agents in sight moves none of them. With none before them the
  // strip holds to its start, so a card that takes its width later pushes none out of sight.
  scroller_.HorizontalAnchorRatio(hasNewer_ ? 0.5 : 0);
  if (const bool atStart = at < 1; std::exchange(atStart_, atStart) != atStart) asks_.atStart(atStart);
  // a screen's width ahead of either end
  if (hasOlder_ && scroller_.ScrollableWidth() - at < room) asks_.loadMore();
  if (hasNewer_ && at < room) asks_.loadPrevious();
}

}  // namespace urnw::sidecar::bot
