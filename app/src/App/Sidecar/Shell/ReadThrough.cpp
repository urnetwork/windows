// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/ReadThrough.h"

#include <algorithm>
#include <optional>
#include <utility>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "Sidecar/Shell/Words.h"
#include "Strings.h"

namespace urnw::sidecar {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using controls::ScrollViewer;
using controls::TextBlock;
using xaml::Media::VisualTreeHelper;

namespace {

constexpr wchar_t kDownGlyph[] = L"\xE70D";
// With less of the text in view than this, "More below" would take a line of it: the arrow
// alone does then, which is as high as the smallest text.
constexpr double kWordsFrom = 100;
// The least that takes, and what a finger that means it can hit from the text's edge up.
constexpr double kLeast = kit::kPointerTarget;
constexpr double kFinger = 48;

// The texts in it that are drawn.
void AddTexts(const xaml::DependencyObject& in, std::vector<TextBlock>& texts) {
  if (const auto element = in.try_as<xaml::UIElement>(); element && element.Visibility() != xaml::Visibility::Visible) {
    return;
  }
  if (const auto text = in.try_as<TextBlock>()) {
    if (0 < text.ActualHeight()) texts.push_back(text);
    return;
  }
  const int32_t count = VisualTreeHelper::GetChildrenCount(in);
  for (int32_t i = 0; i < count; ++i) AddTexts(VisualTreeHelper::GetChild(in, i), texts);
}

// The top of the text's line that `at` goes through, or `at` where it goes through none;
// both from the text's top.
double LineAt(const TextBlock& text, double at) {
  using xaml::Documents::LogicalDirection;
  const auto rectOf = [start = text.ContentStart()](int32_t place) -> std::optional<winrt::Windows::Foundation::Rect> {
    const auto pointer = start.GetPositionAtOffset(place, LogicalDirection::Forward);
    if (!pointer) return std::nullopt;
    return pointer.GetCharacterRect(LogicalDirection::Forward);
  };
  // the last place whose line begins over `at`: a later one never stands higher
  int32_t low = 0;
  int32_t high = text.ContentEnd().Offset() - text.ContentStart().Offset();
  while (low < high) {
    const int32_t middle = low + (high - low + 1) / 2;
    const auto rect = rectOf(middle);
    if (rect && rect->Y < at - 1) {
      low = middle;
    } else {
      high = middle - 1;
    }
  }
  const auto rect = rectOf(low);
  return rect && rect->Y < at - 1 && at + 1 < rect->Y + rect->Height ? rect->Y : at;
}

// Whether what was pressed does something by itself, as an answer to choose does.
bool InButton(xaml::DependencyObject from, const xaml::DependencyObject& until) {
  for (; from && from != until; from = VisualTreeHelper::GetParent(from)) {
    if (from.try_as<controls::Primitives::ButtonBase>()) return true;
  }
  return false;
}

}  // namespace

ReadThrough::ReadThrough(const ScrollViewer& text, std::function<void()> seen, On on)
    : text_(text), seen_(std::move(seen)) {
  const auto living = [alive = std::weak_ptr<bool>(alive_)](auto run) {
    return [alive, run = std::move(run)](const auto&...) {
      if (alive.lock()) run();
    };
  };
  controls::StackPanel content;
  content.Orientation(controls::Orientation::Horizontal);
  content.Spacing(kit::kSpaceS);
  const kit::hstring label{Localized("approval_more_below")};
  // in the button's own letters and colour
  words_.Text(label);
  content.Children().Append(words_);
  const controls::FontIcon arrow = kit::MakeGlyph(kDownGlyph);
  arrow.FontSize(kit::kDetailSize);
  content.Children().Append(arrow);
  more_.Style(kit::StyleOf(on == On::Card    ? L"KitCardMoreBelowStyle"
                           : on == On::Sheet ? L"KitSheetMoreBelowStyle"
                                             : L"KitMoreBelowStyle"));
  more_.Content(content);
  xaml::Automation::AutomationProperties::SetName(more_, label);
  controls::ToolTipService::SetToolTip(more_, winrt::box_value(label));
  more_.Visibility(xaml::Visibility::Collapsed);
  const auto toEnd = living([this] { text_.ChangeView(nullptr, text_.ScrollableHeight(), nullptr); });
  more_.Click(toEnd);
  root_.Children().Append(text_);
  root_.Children().Append(more_);

  // with text out of sight it takes the keyboard's focus, and its arrow keys scroll it
  text_.UseSystemFocusVisuals(true);
  text_.IsTabStop(false);
  text_.ViewChanged(living([this] {
    if (!Look()) Lay();
  }));
  for (const auto& property : {ScrollViewer::ExtentHeightProperty(), ScrollViewer::ViewportHeightProperty()}) {
    text_.RegisterPropertyChangedCallback(property, living([this] { Lay(); }));
  }
  more_.SizeChanged(living([this] { Lay(); }));
  text_.Tapped([this, alive = std::weak_ptr<bool>(alive_), toEnd](const auto&,
                                                                  const xaml::Input::TappedRoutedEventArgs& args) {
    // a mouse hits the edge itself, and marks words over it
    if (!alive.lock() || args.PointerDeviceType() == winrt::Microsoft::UI::Input::PointerDeviceType::Mouse) return;
    if (more_.Visibility() != xaml::Visibility::Visible) return;
    if (args.GetPosition(text_).Y < text_.ViewportHeight() - kFinger) return;
    if (InButton(args.OriginalSource().try_as<xaml::DependencyObject>(), text_)) return;
    toEnd();
  });
}

void ReadThrough::Ask(const std::string& request) {
  if (!end_.Ask(request)) return;
  // at the place the last one was left, the end could stand in view unread
  text_.ChangeView(nullptr, 0.0, nullptr, true);
  asked_ = true;
  Lay();
  text_.InvalidateMeasure();
}

void ReadThrough::Rest() {
  end_.Rest();
  asked_ = false;
  drawn_.revoke();
  text_.IsTabStop(false);
  more_.Visibility(xaml::Visibility::Collapsed);
}

void ReadThrough::Hold(std::vector<kit::Action>& actions) const {
  for (kit::Action& action : actions) {
    if (action.agrees && !end_.seen()) action.enabled = false;
  }
}

void ReadThrough::Hold(std::vector<kit::Row>& rows) const {
  for (kit::Row& row : rows) {
    if (row.agrees && !end_.seen()) row.enabled = false;
  }
}

void ReadThrough::Lay() {
  if (!end_.asks() || drawn_) return;
  const std::weak_ptr<bool> alive = alive_;
  drawn_ = text_.LayoutUpdated(winrt::auto_revoke, [this, alive](const auto&, const auto&) {
    // not where it doesn't stand in the window yet
    if (!alive.lock() || text_.ViewportHeight() <= 0) return;
    if (std::exchange(asked_, false)) end_.Drawn();
    std::vector<TextBlock> texts;
    if (const auto content = text_.Content().try_as<xaml::DependencyObject>()) AddTexts(content, texts);
    texts_.clear();
    for (const TextBlock& text : texts) {
      const double top = text.TransformToVisual(text_).TransformPoint({0, 0}).Y + text_.VerticalOffset();
      texts_.push_back({text, {top, top + text.ActualHeight()}});
    }
    // last: what this holds can go with it
    if (Look()) drawn_.revoke();
  });
}

double ReadThrough::End() const {
  const auto topOf = [this](const kit::FrameworkElement& part) {
    return part.TransformToVisual(text_).TransformPoint({0, 0}).Y + text_.VerticalOffset();
  };
  if (const kit::FrameworkElement last = last_ ? last_() : nullptr; last && 0 < last.ActualHeight()) {
    return topOf(last) + last.ActualHeight();
  }
  const kit::FrameworkElement rest = rest_ ? rest_() : nullptr;
  return rest && 0 < rest.ActualHeight() ? topOf(rest) : text_.ExtentHeight();
}

// Where the text in sight ends: over "More below", and no line there is cut.
double ReadThrough::Edge() const {
  const double offset = text_.VerticalOffset();
  const double bottom = offset + text_.ViewportHeight();
  if (more_.Visibility() != xaml::Visibility::Visible) return bottom;
  // what "More below" itself takes, whatever it covers
  const xaml::Thickness around = more_.Padding();
  const double line =
      std::max(kLeast, more_.Content().as<kit::FrameworkElement>().ActualHeight() + around.Top + around.Bottom);
  const double cut = bottom - line;
  std::vector<TextSpan> spans;
  spans.reserve(texts_.size());
  for (const Text& text : texts_) spans.push_back(text.at);
  return WholeLines(cut, (cut - offset) / 2, spans, [this](size_t i, double at) {
    return texts_[i].at.top + LineAt(texts_[i].block, at - texts_[i].at.top);
  });
}

bool ReadThrough::Look() {
  if (!end_.asks()) return true;
  const double offset = text_.VerticalOffset();
  const double inView = text_.ViewportHeight();
  const bool goesOn = end_.GoesOn(offset, inView, text_.ExtentHeight());
  const auto shownIf = [](bool shows) { return shows ? xaml::Visibility::Visible : xaml::Visibility::Collapsed; };
  const xaml::Visibility words = shownIf(kWordsFrom * std::max(1.0, kit::TextScale()) <= inView);
  const bool isNew = goesOn && (more_.Visibility() != xaml::Visibility::Visible || words_.Visibility() != words);
  words_.Visibility(words);
  text_.IsTabStop(0 < text_.ScrollableHeight());
  // the button goes with the rest of the text, and the focus would go astray with it
  if (!goesOn && more_.FocusState() != xaml::FocusState::Unfocused) text_.Focus(xaml::FocusState::Programmatic);
  more_.Visibility(shownIf(goesOn));
  // how much it covers is known once it is laid out, and nothing counts as seen before
  if (isNew) return false;
  const double edge = Edge();
  if (goesOn) more_.MinHeight(offset + inView - edge);
  if (!end_.Look(offset, edge - offset, End()) || !seen_) return true;
  // not from within the layout, where nothing may be drawn
  text_.DispatcherQueue().TryEnqueue([this, alive = std::weak_ptr<bool>(alive_)] {
    if (alive.lock()) seen_();
  });
  return true;
}

}  // namespace urnw::sidecar
