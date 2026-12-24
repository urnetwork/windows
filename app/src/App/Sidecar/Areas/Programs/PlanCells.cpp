// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/PlanCells.h"

#include <string>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "Sidecar/Areas/Programs/ProgramParts.h"
#include "Sidecar/Areas/Programs/ProgramRules.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::Foundation::IInspectable;

namespace {

const wchar_t* CellStyleKey(const std::string& state) {
  if (state == urnet::SidecarWorkStepFailed) return L"ProgramsCellDangerStyle";
  if (state == urnet::SidecarWorkStepBlocked) return L"ProgramsCellCautionStyle";
  if (state == urnet::SidecarWorkStepDoing) return L"ProgramsCellInfoStyle";
  if (state == urnet::SidecarWorkStepDone) return L"ProgramsCellGoodStyle";
  if (state == urnet::SidecarWorkStepSkipped) return L"ProgramsCellSkippedStyle";
  return L"ProgramsCellNeutralStyle";
}

}  // namespace

PlanCells::PlanCells(std::function<void(int64_t)> fits, std::function<void(int64_t)> press)
    : fits_(std::move(fits)), press_(std::move(press)) {
  LoadProgramsLook();
  root_.Style(kit::StyleOf(L"ProgramsCellsStyle"));
  root_.SizeChanged(Living([this](const IInspectable&, const xaml::SizeChangedEventArgs& args) {
    const int64_t count = CellsIn(args.NewSize().Width);
    if (std::exchange(count_, count) != count) fits_(count);
  }));
}

void PlanCells::Show(const std::vector<urnet::SidecarPlanCell>& cells, int64_t chosen) {
  chosen_ = chosen;
  while (cells.size() < cells_.size()) {
    root_.Children().RemoveAtEnd();
    root_.ColumnDefinitions().RemoveAtEnd();
    cells_.pop_back();
  }
  while (cells_.size() < cells.size()) {
    const size_t index = cells_.size();
    controls::Primitives::ToggleButton cell;
    cell.Style(kit::StyleOf(L"ProgramsCellStyle"));
    controls::Border mark;
    mark.Child(controls::Border());
    cell.Content(mark);
    cell.Click(Living([this, index](const IInspectable&, const xaml::RoutedEventArgs&) { Press(index); }));
    xaml::Automation::AutomationProperties::SetAutomationId(cell, L"sidecar.cell-" + winrt::to_hstring(index + 1));
    controls::Grid::SetColumn(cell, static_cast<int32_t>(index));
    root_.ColumnDefinitions().Append(controls::ColumnDefinition());
    root_.Children().Append(cell);
    cells_.push_back(cell);
  }
  std::vector<int64_t> counts;
  for (const auto& cell : cells) counts.push_back(cell.count);
  const auto ranges = CellRanges(counts);
  for (size_t i = 0; i < cells.size(); ++i) {
    const bool open = static_cast<int64_t>(i) == chosen;
    const controls::Primitives::ToggleButton& cell = cells_[i];
    const controls::Border mark = cell.Content().as<controls::Border>();
    mark.Style(kit::StyleOf(open ? L"ProgramsCellChosenMarkStyle" : L"ProgramsCellMarkStyle"));
    mark.Child().as<controls::Border>().Style(kit::StyleOf(CellStyleKey(cells[i].state)));
    cell.IsChecked(open);
    std::wstring range = CountIn(ranges[i].first);
    if (ranges[i].first < ranges[i].second) range += L"\x2013" + CountIn(ranges[i].second);
    xaml::Automation::AutomationProperties::SetName(cell, FactsLine({hstring{range}, PlanStateWords(cells[i].state)}));
  }
}

void PlanCells::Press(size_t index) {
  const auto cell = static_cast<int64_t>(index);
  const bool open = cell == chosen_;
  // it shows as chosen once the snapshot says so
  cells_[index].IsChecked(open);
  press_(open ? -1 : cell);
}

}  // namespace urnw::sidecar::bot
