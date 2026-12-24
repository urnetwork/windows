// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/FileField.h"

#include <algorithm>
#include <limits>
#include <utility>

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>

#include "Sidecar/Areas/Bot/BotParts.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::Foundation::Rect;
using winrt::Windows::System::VirtualKey;

namespace {

controls::ScrollViewer FindScroller(const xaml::DependencyObject& from) {
  const int count = xaml::Media::VisualTreeHelper::GetChildrenCount(from);
  for (int i = 0; i < count; ++i) {
    const xaml::DependencyObject child = xaml::Media::VisualTreeHelper::GetChild(from, i);
    if (const auto scroller = child.try_as<controls::ScrollViewer>()) return scroller;
    if (const auto scroller = FindScroller(child)) return scroller;
  }
  return nullptr;
}

bool IsDown(VirtualKey key) {
  using winrt::Windows::UI::Core::CoreVirtualKeyStates;
  const auto state = winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(key);
  return (state & CoreVirtualKeyStates::Down) == CoreVirtualKeyStates::Down;
}

}  // namespace

std::shared_ptr<FileField> FileField::Make(Acts acts) {
  LoadLook();
  const std::shared_ptr<FileField> made(new FileField(std::move(acts)));
  made->Start();
  return made;
}

FileField::FileField(Acts acts) : acts_(std::move(acts)) {
  // a file's lines begin at the left on every page
  root_.FlowDirection(xaml::FlowDirection::LeftToRight);
  controls::ColumnDefinition numbers;
  numbers.Width(xaml::GridLengthHelper::Auto());
  root_.ColumnDefinitions().Append(numbers);
  root_.ColumnDefinitions().Append(controls::ColumnDefinition());
  // the text's reader says its own lines
  xaml::Automation::AutomationProperties::SetAccessibilityView(numbers_,
                                                               xaml::Automation::Peers::AccessibilityView::Raw);
  numbers_.IsHitTestVisible(false);
  root_.Children().Append(numbers_);
  text_.Style(kit::StyleOf(L"BotFileTextStyle"));
  controls::Grid::SetColumn(text_, 1);
  root_.Children().Append(text_);
}

void FileField::Start() {
  const std::weak_ptr<FileField> weak = weak_from_this();
  text_.TextChanged([weak](const auto&, const auto&) {
    if (const auto self = weak.lock()) self->OnText();
  });
  text_.TextCompositionStarted([weak](const auto&, const auto&) {
    if (const auto self = weak.lock()) self->composing_ = true;
  });
  text_.TextCompositionEnded([weak](const auto&, const auto&) {
    const auto self = weak.lock();
    if (!self) return;
    self->composing_ = false;
    self->OnText();
  });
  text_.PreviewKeyDown([weak](const auto&, const xaml::Input::KeyRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self || !IsDown(VirtualKey::Control) || IsDown(VirtualKey::Menu)) return;
    const bool forward = args.Key() == VirtualKey::Y || (args.Key() == VirtualKey::Z && IsDown(VirtualKey::Shift));
    if (!forward && args.Key() != VirtualKey::Z) return;
    args.Handled(true);
    if (self->text_.IsReadOnly() || !self->acts_.history) return;
    self->Flush();
    self->acts_.history(forward);
  });
  // the box finds its scroller with its first layout, and tells of no change of it itself
  laidOut_ = text_.LayoutUpdated(winrt::auto_revoke, [weak](const auto&, const auto&) {
    const auto self = weak.lock();
    if (!self) return;
    if (!self->scroller_) {
      self->scroller_ = FindScroller(self->text_);
      if (!self->scroller_) return;
      self->scroller_.ViewChanged([weak](const auto&, const auto&) {
        if (const auto self = weak.lock()) self->Number();
      });
    }
    self->Number();
  });
}

void FileField::SetName(const kit::hstring& name) {
  xaml::Automation::AutomationProperties::SetName(text_, name);
}

void FileField::Take(int64_t revision, const std::string& text, int64_t cursor) {
  if (std::exchange(revision_, revision) == revision) return;
  file_.Take(std::wstring_view(winrt::to_hstring(text)));
  starts_ = file_.LineStarts();
  ++textCount_;
  // its event comes a turn later, and finds no change
  text_.Text(file_.box());
  text_.ClearUndoRedoHistory();
  Select(static_cast<size_t>(std::max<int64_t>(0, cursor)), 0);
}

void FileField::SetEditable(bool editable) {
  if (text_.IsReadOnly() == editable) text_.IsReadOnly(!editable);
}

void FileField::Select(size_t at, size_t length) {
  // not into a word that an input method still composes
  if (composing_) return;
  const size_t start = file_.ToBox(at);
  const size_t end = file_.ToBox(at + length);
  text_.Select(static_cast<int32_t>(start), static_cast<int32_t>(end - start));
  if (!scroller_ || start == file_.box().size() || text_.Text().size() != file_.box().size()) return;
  // a box without the focus doesn't bring its selection into view
  const Rect place = text_.GetRectFromCharacterIndex(static_cast<int32_t>(start), false);
  const double height = text_.ActualHeight();
  if (0 <= place.Y && place.Y + place.Height <= height) return;
  scroller_.ChangeView(nullptr, scroller_.VerticalOffset() + place.Y - height / 2, nullptr);
}

void FileField::OnText() {
  if (composing_) return;
  Flush();
}

void FileField::Flush() {
  const auto edit = file_.Type(std::wstring_view(text_.Text()));
  if (!edit) return;
  starts_ = file_.LineStarts();
  ++textCount_;
  text_.ClearUndoRedoHistory();
  const auto cursor = static_cast<size_t>(text_.SelectionStart() + text_.SelectionLength());
  if (acts_.typed) acts_.typed(revision_, *edit, file_.ToFile(cursor));
}

void FileField::Focus() { text_.Focus(xaml::FocusState::Programmatic); }

void FileField::Clear() {
  revision_ = -1;
  file_.Take({});
  starts_ = file_.LineStarts();
  ++textCount_;
  text_.Text({});
  text_.ClearUndoRedoHistory();
}

Rect FileField::PlaceOf(size_t line) const {
  const size_t size = file_.box().size();
  const size_t at = starts_[line];
  if (at < size) return text_.GetRectFromCharacterIndex(static_cast<int32_t>(at), false);
  if (size == 0) return {0, static_cast<float>(text_.Padding().Top), 0, static_cast<float>(text_.FontSize())};
  // the empty last line, under the end of the one before it
  Rect before = text_.GetRectFromCharacterIndex(static_cast<int32_t>(size - 1), false);
  before.Y += before.Height;
  return before;
}

void FileField::Number() {
  if (!scroller_) return;
  const Drawn now{.text = textCount_,
                  .offset = scroller_.VerticalOffset(),
                  .width = text_.ActualWidth(),
                  .height = text_.ActualHeight(),
                  .scale = kit::TextScale()};
  // the box shows another text until its own event
  if (now == drawn_ || text_.Text().size() != file_.box().size()) return;
  drawn_ = now;

  // the last line that begins at the top or over it
  size_t first = 0;
  size_t behind = starts_.size();
  while (first + 1 < behind) {
    const size_t middle = (first + behind) / 2;
    if (PlaceOf(middle).Y <= 0) {
      first = middle;
    } else {
      behind = middle;
    }
  }
  const auto numbers = numbers_.Children();
  uint32_t count = 0;
  const auto show = [&](size_t line, double top) {
    if (count == numbers.Size()) numbers.Append(kit::MakeText(L"BotLineNumberStyle"));
    const auto number = numbers.GetAt(count++).as<controls::TextBlock>();
    number.Text(winrt::to_hstring(line + 1));
    controls::Canvas::SetTop(number, top);
    return number;
  };
  // as wide as the last line's, so the text doesn't move while it scrolls
  const auto last = show(starts_.size() - 1, 0);
  last.Opacity(0);
  last.Width(std::numeric_limits<double>::quiet_NaN());
  last.Measure({std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity()});
  const double wide = last.DesiredSize().Width;
  for (size_t line = first; line < starts_.size(); ++line) {
    const Rect place = PlaceOf(line);
    if (now.height <= place.Y) break;
    if (place.Y + place.Height <= 0) continue;
    show(line, place.Y).Width(wide);
  }
  while (count < numbers.Size()) numbers.RemoveAtEnd();
  numbers_.Width(wide);
}

}  // namespace urnw::sidecar::bot
