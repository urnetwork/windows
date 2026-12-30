// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Compute/ComputeBar.h"

#include <string>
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
constexpr double kRadius = kit::kRadiusCard;
constexpr double kPartGap = 1;
constexpr double kDotGap = 6;
constexpr double kKeyRowGap = kit::kSpaceXs;
// a pressed row that stands in a page's own margin
constexpr double kOutsetRadius = kit::kRadiusInner;
constexpr double kLineGap = kit::kSpaceS;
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

controls::ColumnDefinition ColumnOf(double weight, xaml::GridUnitType unit) {
  controls::ColumnDefinition column;
  column.Width(xaml::GridLengthHelper::FromValueAndType(weight, unit));
  return column;
}

// A dot and its words, which stay on one line where they fit and take more where not.
controls::Grid KeyOf(const wchar_t* dotStyle, const controls::TextBlock& words) {
  controls::Grid key;
  key.ColumnSpacing(kDotGap);
  key.ColumnDefinitions().Append(ColumnOf(1, xaml::GridUnitType::Auto));
  key.ColumnDefinitions().Append(ColumnOf(1, xaml::GridUnitType::Star));
  xaml::Shapes::Ellipse dot;
  dot.Style(kit::StyleOf(dotStyle));
  dot.VerticalAlignment(xaml::VerticalAlignment::Center);
  key.Children().Append(dot);
  controls::Grid::SetColumn(words, 1);
  key.Children().Append(words);
  return key;
}

}  // namespace

hstring StoredOfIncluded(const ComputeBarLook& look) {
  return Say("compute_storage_used_of", SizeInSentence(look.storageUsedByteCount),
             SizeInSentence(look.storageIncludedByteCount));
}

ComputeParts::ComputeParts(const Place& place) {
  root_.Spacing(place.gap);
  bar_.Height(place.barHeight);
  if (place.speaks) {
    // the drawing is read from words that lie over it, unseen
    spoken_ = kit::MakeText(L"KitDetailTextStyle");
    spoken_.Opacity(0);
    spoken_.IsHitTestVisible(false);
    spoken_.MaxLines(1);
    spoken_.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    controls::Grid stack;
    stack.Height(place.barHeight);
    stack.Children().Append(bar_);
    stack.Children().Append(spoken_);
    root_.Children().Append(stack);
  } else {
    root_.Children().Append(bar_);
  }

  // in lines where the words are large or the place is narrow
  const auto keys = winrt::make<kit::FlowPanel>(place.keyGap, kKeyRowGap);
  const auto add = [&keys](const wchar_t* dotStyle, const hstring& words) {
    keys.Children().Append(KeyOf(dotStyle, Words(L"KitDetailTextStyle", words)));
  };
  storage_ = Words(L"KitDetailTextStyle");
  storageKey_ = KeyOf(L"KitDotComputeStorageUsedStyle", storage_);
  storageKey_.Visibility(xaml::Visibility::Collapsed);
  keys.Children().Append(storageKey_);
  add(L"KitDotComputeUsedStyle", Loc("used_data_key"));
  add(L"KitDotComputeSetAsideStyle", Loc("compute_reserved"));
  add(L"KitDotComputeTrackStyle", Loc("available_data_key"));
  root_.Children().Append(keys);
}

void ComputeParts::Draw(const ComputeBarLook& look) {
  struct Part {
    const wchar_t* style;
    int64_t points;
  };
  std::vector<Part> parts;
  for (const Part& part : {Part{L"KitComputeStorageUsedStyle", look.storageUsedPoints},
                           Part{L"KitComputeStorageLeftStyle", look.storageLeftPoints},
                           Part{L"KitComputeUsedStyle", look.usedPoints},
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
  storageKey_.Visibility(look.storageShown ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
  if (look.storageShown) {
    kit::SetText(storage_,
                 hstring{std::wstring(Loc("compute_storage_included")) + L" " + InSentence(StoredOfIncluded(look))});
  }
  if (spoken_) kit::SetText(spoken_, Spoken(look));
}

hstring ComputeParts::Spoken(const ComputeBarLook& look) {
  const hstring title = Loc("account_compute_balance");
  if (look.figure == ComputeBarLook::Figure::Loading) return FactsLine({title, Loc("loading")});
  if (look.figure == ComputeBarLook::Figure::None) return FactsLine({title, Loc("compute_balance_unread")});
  const std::wstring used = InSentence(AmountText(look.usedNanoUsd));
  const std::wstring setAside = InSentence(AmountText(look.setAsideNanoUsd));
  const std::wstring available = InSentence(AmountText(look.availableNanoUsd));
  if (!look.storageShown) return Say("compute_bar_label", used, setAside, available);
  return Say("compute_bar_label_storage", SizeInSentence(look.storageUsedByteCount),
             SizeInSentence(look.storageIncludedByteCount), used, setAside, available);
}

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

  parts_ = std::make_unique<ComputeParts>(
      ComputeParts::Place{.barHeight = place_.barHeight, .gap = place_.gap, .keyGap = place_.keyGap});
  const controls::StackPanel column = parts_->root();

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
  parts_->Draw(look);
  DrawWords(look);
}

void ComputeBar::DrawWords(const ComputeBarLook& look) {
  const hstring amount = look.figure == ComputeBarLook::Figure::Loading  ? Loc("loading")
                         : look.figure == ComputeBarLook::Figure::Amount ? AmountText(look.availableNanoUsd)
                                                                         : hstring{};
  amount_.Style(kit::StyleOf(look.isBelowZero() ? L"KitFieldWrongTextStyle" : L"KitDetailTextStyle"));
  kit::SetText(amount_, amount);
  automation::AutomationProperties::SetName(root_, ComputeParts::Spoken(look));

  const hstring since =
      look.sinceDay.empty() ? hstring{} : Say("compute_used_since", InSentence(bot::ModelDayText(look.sinceDay)));
  controls::ToolTipService::SetToolTip(root_, since.empty() ? nullptr : winrt::box_value(since));
  automation::AutomationProperties::SetHelpText(root_, since);
}

}  // namespace urnw::sidecar::compute
