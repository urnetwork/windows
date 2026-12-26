// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Compute/ComputeBar.h"

#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/ModelWords.h"
#include "Sidecar/Kit/FlowPanel.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::compute {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace automation = xaml::Automation;
using pages::Loc;
using winrt::hstring;

namespace {

// as the transfer balance's bar has them (UsageBar.cpp)
constexpr double kRadius = 12;
constexpr double kPartGap = 1;
constexpr double kDotGap = 6;
constexpr double kKeyRowGap = 4;
// a pressed row that stands in a page's own margin
constexpr double kOutsetRadius = 8;
constexpr double kLineGap = 8;
constexpr wchar_t kChevron[] = L"\xE76C";

hstring AmountText(int64_t nanoUsd) { return kit::MoneyText(nanoUsd, kit::MoneyForm::Balance); }

// The button says all of it in one name.
void HideFromReader(const xaml::UIElement& element) {
  automation::AutomationProperties::SetAccessibilityView(element, automation::Peers::AccessibilityView::Raw);
}

controls::TextBlock Words(const wchar_t* style, const hstring& text = {}) {
  const controls::TextBlock block = kit::MakeText(style, text);
  block.VerticalAlignment(xaml::VerticalAlignment::Center);
  HideFromReader(block);
  return block;
}

controls::StackPanel KeyOf(const wchar_t* dotStyle, const hstring& words) {
  controls::StackPanel key;
  key.Orientation(controls::Orientation::Horizontal);
  key.Spacing(kDotGap);
  xaml::Shapes::Ellipse dot;
  dot.Style(kit::StyleOf(dotStyle));
  dot.VerticalAlignment(xaml::VerticalAlignment::Center);
  key.Children().Append(dot);
  key.Children().Append(Words(L"KitDetailTextStyle", words));
  return key;
}

controls::ColumnDefinition ColumnOf(double weight, xaml::GridUnitType unit) {
  controls::ColumnDefinition column;
  column.Width(xaml::GridLengthHelper::FromValueAndType(weight, unit));
  return column;
}

}  // namespace

std::shared_ptr<ComputeBar> ComputeBar::Make(ComputeBalance& balance, const Place& place, std::function<void()> open,
                                             std::function<void(bool shown)> onShown) {
  std::shared_ptr<ComputeBar> bar(new ComputeBar(balance, place, std::move(open), std::move(onShown)));
  bar->root_.Visibility(xaml::Visibility::Collapsed);
  bar->Draw();
  bar->listening_ = balance.Listen([weak = std::weak_ptr<ComputeBar>(bar)] {
    if (const auto self = weak.lock()) self->Draw();
  });
  return bar;
}

ComputeBar::ComputeBar(ComputeBalance& balance, const Place& place, std::function<void()> open,
                       std::function<void(bool shown)> onShown)
    : balance_(balance), place_(place), open_(std::move(open)), onShown_(std::move(onShown)) {}

void ComputeBar::Build() {
  // the window may have none of the sidecar's screens yet, nor their styles
  kit::Load();
  root_.Style(kit::StyleOf(L"KitRowButtonStyle"));
  // the edge of a row's button is part of its inset
  const double edge = root_.BorderThickness().Left;
  root_.Padding(xaml::ThicknessHelper::FromLengths(place_.insetX - edge, place_.insetY - edge, place_.insetX - edge,
                                                   place_.insetY - edge));
  if (place_.outset) {
    root_.Margin(xaml::ThicknessHelper::FromLengths(-place_.insetX, -place_.insetY, -place_.insetX, -place_.insetY));
    root_.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(kOutsetRadius));
  }
  automation::AutomationProperties::SetAutomationId(root_, L"compute.balance.bar");

  controls::StackPanel column;
  column.Spacing(place_.gap);
  bar_.Height(place_.barHeight);
  column.Children().Append(bar_);

  // in lines where the words are large or the place is narrow
  const auto keys = winrt::make<kit::FlowPanel>(place_.keyGap, kKeyRowGap);
  keys.Children().Append(KeyOf(L"KitDotComputeUsedStyle", Loc("used_data_key")));
  keys.Children().Append(KeyOf(L"KitDotComputeSetAsideStyle", Loc("compute_reserved")));
  keys.Children().Append(KeyOf(L"KitDotComputeTrackStyle", Loc("available_data_key")));
  column.Children().Append(keys);

  controls::Grid line;
  line.ColumnSpacing(kLineGap);
  line.ColumnDefinitions().Append(ColumnOf(1, xaml::GridUnitType::Star));
  line.ColumnDefinitions().Append(ColumnOf(1, xaml::GridUnitType::Auto));
  line.ColumnDefinitions().Append(ColumnOf(1, xaml::GridUnitType::Auto));
  line.Children().Append(Words(L"KitDetailTextStyle", Loc("account_compute_balance")));
  amount_ = Words(L"KitDetailTextStyle");
  controls::Grid::SetColumn(amount_, 1);
  line.Children().Append(amount_);
  controls::FontIcon chevron;
  chevron.Style(kit::StyleOf(L"KitChevronStyle"));
  chevron.Glyph(kChevron);
  chevron.MirroredWhenRightToLeft(true);
  chevron.VerticalAlignment(xaml::VerticalAlignment::Center);
  HideFromReader(chevron);
  controls::Grid::SetColumn(chevron, 2);
  line.Children().Append(chevron);
  column.Children().Append(line);
  root_.Content(column);

  clicked_ = root_.Click(winrt::auto_revoke, [this](const auto&, const auto&) { Press(); });
}

void ComputeBar::Press() {
  // the page it opens has a Retry of its own; this one's read goes with it
  if (drawn_ && drawn_->canRetry) balance_.Refresh();
  // its own copy: the page may close what this stands in
  const std::function<void()> open = open_;
  if (open) open();
}

bool ComputeBar::Focus() const {
  return root_.Visibility() == xaml::Visibility::Visible && root_.Focus(xaml::FocusState::Programmatic);
}

void ComputeBar::Draw() {
  const ComputeBarLook look = ComputeBarLookOf(balance_.now());
  if (drawn_ == look) return;
  const bool turns = !drawn_ || drawn_->shown != look.shown;
  drawn_ = look;
  if (look.shown && !amount_) Build();
  if (turns) {
    root_.Visibility(look.shown ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
    if (onShown_) onShown_(look.shown);
  }
  if (!look.shown) return;
  DrawParts(look);
  DrawWords(look);
}

void ComputeBar::DrawParts(const ComputeBarLook& look) {
  struct Part {
    const wchar_t* style;
    int64_t points;
  };
  std::vector<Part> parts;
  for (const Part& part : {Part{L"KitComputeUsedStyle", look.usedPoints},
                           Part{L"KitComputeSetAsideStyle", look.setAsidePoints},
                           Part{L"KitComputeTrackStyle", look.availablePoints}}) {
    if (0 < part.points) parts.push_back(part);
  }
  // nothing to show: the track alone
  if (parts.empty()) parts.push_back({L"KitComputeTrackStyle", 1});
  bar_.Children().Clear();
  bar_.ColumnDefinitions().Clear();
  for (size_t i = 0; i < parts.size(); ++i) {
    const double start = i == 0 ? kRadius : 0;
    const double end = i + 1 == parts.size() ? kRadius : 0;
    bar_.ColumnDefinitions().Append(ColumnOf(static_cast<double>(parts[i].points), xaml::GridUnitType::Star));
    controls::Border piece;
    piece.Style(kit::StyleOf(parts[i].style));
    piece.CornerRadius(xaml::CornerRadiusHelper::FromRadii(start, end, end, start));
    piece.Margin(xaml::ThicknessHelper::FromLengths(i == 0 ? 0 : kPartGap, 0, 0, 0));
    controls::Grid::SetColumn(piece, static_cast<int32_t>(i));
    bar_.Children().Append(piece);
  }
}

void ComputeBar::DrawWords(const ComputeBarLook& look) {
  const hstring title = Loc("account_compute_balance");
  hstring name;
  hstring amount;
  switch (look.figure) {
    case ComputeBarLook::Figure::Loading:
      amount = Loc("loading");
      name = FactsLine({title, amount});
      break;
    case ComputeBarLook::Figure::Amount:
      amount = AmountText(look.availableNanoUsd);
      name = Say("compute_bar_label", InSentence(AmountText(look.usedNanoUsd)),
                 InSentence(AmountText(look.setAsideNanoUsd)), InSentence(amount));
      break;
    case ComputeBarLook::Figure::None:
      name = FactsLine({title, Loc("compute_balance_unread")});
      break;
  }
  amount_.Style(kit::StyleOf(look.isBelowZero() ? L"KitFieldWrongTextStyle" : L"KitDetailTextStyle"));
  kit::SetText(amount_, amount);
  automation::AutomationProperties::SetName(root_, name);

  const hstring since =
      look.sinceDay.empty() ? hstring{} : Say("compute_used_since", InSentence(bot::ModelDayText(look.sinceDay)));
  controls::ToolTipService::SetToolTip(root_, since.empty() ? nullptr : winrt::box_value(since));
  automation::AutomationProperties::SetHelpText(root_, since);
}

}  // namespace urnw::sidecar::compute
