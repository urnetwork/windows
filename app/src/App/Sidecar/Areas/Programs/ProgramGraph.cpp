// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/ProgramGraph.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "Sidecar/Areas/Bot/WorkWords.h"
#include "Sidecar/Areas/Programs/ProgramParts.h"
#include "Sidecar/Areas/Programs/ProgramRules.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::Foundation::IInspectable;

namespace {

// a stroke of an arrow, and of a dashed line in widths of the line
constexpr double kArrowSize = 6;
constexpr double kDash = 3;

std::string KeyOf(const urnet::SidecarProgramGraphBox& box) {
  return (0 < box.folded_count ? "fold:" : "agent:") + box.name;
}

xaml::Shapes::Polyline LineOf(const std::vector<GraphPoint>& points, bool dashed) {
  xaml::Shapes::Polyline line;
  line.Style(kit::StyleOf(L"ProgramsLineStyle"));
  if (dashed) {
    xaml::Media::DoubleCollection dashes;
    dashes.Append(kDash);
    dashes.Append(kDash);
    line.StrokeDashArray(dashes);
  }
  xaml::Media::PointCollection corners;
  for (const GraphPoint& point : points) corners.Append({static_cast<float>(point.x), static_cast<float>(point.y)});
  line.Points(corners);
  return line;
}

}  // namespace

hstring AgentFacts(const urnet::SidecarProgramNode& agent) {
  return FactsLine({NameText(agent.role), NameText(agent.model), agent.place ? PlaceText(*agent.place) : hstring{}});
}

std::vector<hstring> EdgeWords(const std::vector<urnet::SidecarProgramEdge>& edges, const std::string& from) {
  std::vector<hstring> words;
  for (const auto& edge : edges) {
    if (edge.from != from) continue;
    words.push_back(edge.launches ? Say("programs_node_launches", InSentence(edge.to))
                                  : Say("programs_node_messages", InSentence(edge.to)));
  }
  return words;
}

ProgramGraph::ProgramGraph(kit::Surface surface, Acts acts) : surface_(surface), acts_(std::move(acts)) {
  LoadProgramsLook();
  outline_.Child(kit::MakeReadPart({.skeletonRowCount = 2}, surface_));
  canvas_.Children().Append(lines_);
  canvas_.Children().Append(boxes_);
  root_.Children().Append(outline_);
  root_.Children().Append(canvas_);
  root_.SizeChanged(Living([this](const IInspectable&, const xaml::SizeChangedEventArgs& args) {
    // the height is its own doing
    if (args.PreviousSize().Width == args.NewSize().Width) return;
    const int64_t columns = GraphColumns(args.NewSize().Width, kit::TextScale());
    if (std::exchange(columns_, columns) != columns) acts_.columns(columns);
    Lay();
  }));
}

void ProgramGraph::Show(const std::optional<urnet::SidecarProgramGraph>& graph,
                        const std::vector<urnet::SidecarProgramNode>& agents,
                        const std::vector<urnet::SidecarProgramEdge>& edges) {
  graph_ = graph;
  SetShown(outline_, !graph_);
  SetShown(canvas_, graph_.has_value());
  if (!graph_) return;
  const auto& boxes = ValuesOf(graph_->boxes);
  views_.Show(
      boxes, KeyOf, [this](const auto& box) { return Make(box.name, 0 < box.folded_count); },
      [this](size_t at, const std::shared_ptr<Box>& box) {
        boxes_.Children().InsertAt(static_cast<uint32_t>(at), box->button);
      },
      [this](size_t at) { boxes_.Children().RemoveAt(static_cast<uint32_t>(at)); });
  for (size_t i = 0; i < boxes.size(); ++i) {
    Box& view = *views_.ViewAt(i);
    const urnet::SidecarProgramGraphBox& box = boxes[i];
    if (0 < box.folded_count) {
      const bool running = 0 < box.folded_running_count;
      Draw(view, SayCount("bot_harnesses_agents", box.folded_count, CountIn(box.folded_count)), {},
           running ? std::optional(kit::Dot::Working) : std::nullopt,
           CountOf("program_status_agents_running", box.folded_running_count), {});
      continue;
    }
    urnet::SidecarProgramNode agent;
    agent.name = box.name;
    for (const auto& known : agents) {
      if (known.name == box.name) agent = known;
    }
    const kit::End state = ActivityEnd(agent.activity);
    const bool known = state.kind == kit::End::Kind::Status;
    Draw(view, NameText(agent.name), AgentFacts(agent), known ? std::optional(state.dot) : std::nullopt,
         known ? state.text : hstring{}, EdgeWords(edges, agent.name));
  }
  Lay();
}

bool ProgramGraph::Focus(const std::string& name) {
  const std::shared_ptr<Box>* box = views_.Find("agent:" + name);
  return box && (*box)->button.Focus(xaml::FocusState::Programmatic);
}

std::shared_ptr<ProgramGraph::Box> ProgramGraph::Make(const std::string& name, bool folded) {
  auto box = std::make_shared<Box>();
  box->button.Style(kit::StyleOf(surface_ == kit::Surface::Sheet ? L"ProgramsSheetBoxStyle" : L"ProgramsBoxStyle"));
  box->button.Click(Living([this, name, folded](const IInspectable&, const xaml::RoutedEventArgs&) {
    // its own: what it does may close the page this is on
    const auto act = folded ? acts_.unfold : acts_.open;
    act(name);
  }));
  xaml::Automation::AutomationProperties::SetAutomationId(
      box->button, (folded ? L"sidecar.fold-" : L"sidecar.agent-") + winrt::to_hstring(name));
  box->name = kit::MakeText(L"ProgramsBoxNameStyle");
  box->facts = kit::MakeText(L"ProgramsBoxFactsStyle");
  box->word = kit::MakeText(L"KitDetailTextStyle");
  box->word.TextWrapping(xaml::TextWrapping::Wrap);
  box->dot.VerticalAlignment(xaml::VerticalAlignment::Center);
  box->state.ColumnSpacing(kTight);
  for (const auto unit : {xaml::GridUnitType::Auto, xaml::GridUnitType::Star}) {
    controls::ColumnDefinition column;
    column.Width(xaml::GridLengthHelper::FromValueAndType(1, unit));
    box->state.ColumnDefinitions().Append(column);
  }
  controls::Grid::SetColumn(box->word, 1);
  box->state.Children().Append(box->dot);
  box->state.Children().Append(box->word);
  controls::StackPanel lines;
  lines.Children().Append(box->name);
  lines.Children().Append(box->facts);
  lines.Children().Append(box->state);
  box->button.Content(lines);
  return box;
}

void ProgramGraph::Draw(Box& box, const hstring& name, const hstring& facts, std::optional<kit::Dot> dot,
                        const hstring& word, const std::vector<hstring>& lines) {
  box.name.Text(name);
  SetWords(box.facts, facts);
  SetShown(box.state, dot.has_value());
  if (dot) box.dot.Child(kit::MakeDot(*dot));
  if (box.word.Text() != word) box.word.Text(word);
  std::vector<hstring> spoken{name, facts, word};
  spoken.insert(spoken.end(), lines.begin(), lines.end());
  xaml::Automation::AutomationProperties::SetName(box.button, FactsLine(spoken));
}

void ProgramGraph::Lay() {
  const double width = root_.ActualWidth();
  if (!graph_ || width <= 0 || graph_->width <= 0 || graph_->box_height <= 0) return;
  const double cell = width / graph_->width;
  const double boxWidth = std::floor(cell * graph_->box_width);
  // as high as the one that says the most, at the person's own text size
  double tallest = 0;
  for (const auto& entry : views_.entries()) {
    const controls::Button& button = entry.view->button;
    button.Width(boxWidth);
    button.Height(std::numeric_limits<double>::quiet_NaN());
    button.Measure({static_cast<float>(boxWidth), std::numeric_limits<float>::infinity()});
    tallest = std::max<double>(tallest, button.DesiredSize().Height);
  }
  const double row = tallest / graph_->box_height;
  const auto& boxes = ValuesOf(graph_->boxes);
  for (size_t i = 0; i < boxes.size(); ++i) {
    const controls::Button& button = views_.ViewAt(i)->button;
    button.Height(tallest);
    controls::Canvas::SetLeft(button, boxes[i].x * cell);
    controls::Canvas::SetTop(button, boxes[i].y * row);
  }
  canvas_.Height(row * graph_->height);
  DrawLines(cell, row);
}

// They stand under the boxes, which they never cross. Where the app reads from the right
// the whole drawing is laid out from there.
void ProgramGraph::DrawLines(double cell, double row) {
  lines_.Children().Clear();
  for (const auto& line : ValuesOf(graph_->lines)) {
    std::vector<GraphPoint> corners;
    for (const auto& point : ValuesOf(line.points)) corners.push_back({point.x * cell, point.y * row});
    if (corners.size() < 2) continue;
    lines_.Children().Append(LineOf(corners, !line.launches));
    const GraphPoint end = corners.back();
    const auto sides = ArrowAt(corners[corners.size() - 2], end, kArrowSize);
    lines_.Children().Append(LineOf({sides[0], end, sides[1]}, false));
  }
}

}  // namespace urnw::sidecar::bot
