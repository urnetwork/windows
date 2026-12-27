// What is selected over several rows of a page. The file changes all of it in one act, by the
// two places where it begins and ends; the rows between may be out of sight and not held.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.System.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/FilePage.h"
#include "Sidecar/Core/FileDocumentPlaces.h"
#include "UrColors.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::Foundation::Point;
using winrt::Windows::System::VirtualKey;
using xaml::Automation::AutomationProperties;

namespace {

// what the pointer goes before it selects and doesn't press
constexpr float kDragFrom = 4;
// so near to the page's edge it scrolls on
constexpr float kDragEdge = 28;
constexpr double kDragScroll = 24;
constexpr std::chrono::milliseconds kDragStep{40};
// a finger's least, and the dot in it that is seen
constexpr double kGrip = 44;
constexpr double kGripDot = 16;

xaml::Input::PointerEventHandler PointerDoes(std::function<void(const xaml::Input::PointerRoutedEventArgs&)> does) {
  return [does = std::move(does)](const IInspectable&, const xaml::Input::PointerRoutedEventArgs& args) { does(args); };
}

}  // namespace

void FilePage::BuildSelection() {
  const std::weak_ptr<FilePage> weak = weak_from_this();
  catcher_ = controls::TextBox();
  catcher_.Opacity(0);
  catcher_.IsHitTestVisible(false);
  catcher_.IsTabStop(false);
  catcher_.IsSpellCheckEnabled(false);
  // to select alone brings no keyboard on the screen
  catcher_.PreventKeyboardDisplayOnProgrammaticFocus(true);
  catcher_.Width(1);
  catcher_.Height(1);
  catcher_.MinWidth(0);
  catcher_.MinHeight(0);
  catcher_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  catcher_.VerticalAlignment(xaml::VerticalAlignment::Top);
  catcher_.TextCompositionStarted([weak](const auto&, const auto&) {
    if (const auto self = weak.lock()) self->composing_ = true;
  });
  catcher_.TextCompositionEnded([weak](const auto&, const auto&) {
    const auto self = weak.lock();
    if (!self) return;
    self->composing_ = false;
    self->TypedOver();
  });
  catcher_.TextChanged([weak](const auto&, const auto&) {
    if (const auto self = weak.lock()) self->TypedOver();
  });
  catcher_.PreviewKeyDown([weak](const IInspectable&, const xaml::Input::KeyRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (self && !self->composing_ && self->PressedSelectionKey(args.Key())) args.Handled(true);
  });
  catcher_.Paste([weak](const IInspectable&, const controls::TextControlPasteEventArgs& args) {
    args.Handled(true);
    if (const auto self = weak.lock()) self->PasteOver();
  });
  const auto fills = [weak](const IInspectable& menu) {
    if (const auto self = weak.lock()) FillFileMenu(menu.as<controls::MenuFlyout>(), self->SelectionMenu());
  };
  controls::MenuFlyout menu;
  menu.Opening([fills](const IInspectable& sender, const IInspectable&) { fills(sender); });
  menu.Items().Append(controls::MenuFlyoutItem());
  catcher_.ContextFlyout(menu);
  root_.Children().Append(scroller_);
  root_.Children().Append(catcher_);

  // the row's own parts have a press first, and it is theirs still
  const auto listens = [this](const xaml::RoutedEvent& event, std::function<void(const xaml::Input::PointerRoutedEventArgs&)> does) {
    list_.AddHandler(event, winrt::box_value(PointerDoes(std::move(does))), true);
  };
  listens(xaml::UIElement::PointerPressedEvent(), [weak](const xaml::Input::PointerRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self) return;
    self->byFinger_ = args.Pointer().PointerDeviceType() == winrt::Microsoft::UI::Input::PointerDeviceType::Touch;
    // a finger scrolls
    if (args.Pointer().PointerDeviceType() == winrt::Microsoft::UI::Input::PointerDeviceType::Touch) return;
    self->dragged_ = self->dragging_ = false;
    self->dragFrom_.reset();
    const auto point = args.GetCurrentPoint(self->list_);
    if (!point.Properties().IsLeftButtonPressed() || IsKeyDown(VirtualKey::Shift)) return;
    self->dragStart_ = point.Position();
    self->dragFrom_ = self->SpotUnder(self->dragStart_);
  });
  listens(xaml::UIElement::PointerMovedEvent(), [weak](const xaml::Input::PointerRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self || !self->dragFrom_) return;
    const auto point = args.GetCurrentPoint(self->list_);
    if (!point.Properties().IsLeftButtonPressed()) {
      self->dragFrom_.reset();
      self->dragging_ = false;
      return;
    }
    if (!self->dragging_) {
      const Point at = point.Position();
      if (std::hypot(at.X - self->dragStart_.X, at.Y - self->dragStart_.Y) < kDragFrom) return;
      const auto spot = self->SpotUnder(at);
      if (!spot) return;
      const auto* row = self->RowAt(self->dragFrom_->index);
      const bool writes = self->writing_ && row && self->writing_->rowId == row->id;
      // within one field, or in one block of code, the selection is its own
      if (spot->index == self->dragFrom_->index && (writes || !row || !IsFileRowOfWords(row->kind_id))) return;
      if (writes && IsFileRowOfWords(row->kind_id)) {
        const auto [id, line, column, start, end] = self->selected_;
        self->dragFrom_->at = static_cast<int64_t>(spot->index < self->dragFrom_->index ? end : start);
      }
      self->dragging_ = self->dragged_ = true;
      self->list_.CapturePointer(args.Pointer());
      self->dragScrolls_.Start();
    }
    args.Handled(true);
    self->Drag(args.GetCurrentPoint(self->scroller_).Position());
  });
  const auto ends = [weak](const xaml::Input::PointerRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self) return;
    self->dragScrolls_.Stop();
    self->dragFrom_.reset();
    if (!std::exchange(self->dragging_, false)) return;
    self->list_.ReleasePointerCapture(args.Pointer());
    if (self->span_) self->catcher_.Focus(xaml::FocusState::Programmatic);
  };
  listens(xaml::UIElement::PointerReleasedEvent(), ends);
  listens(xaml::UIElement::PointerCanceledEvent(), ends);
  BuildGrips();
  dragScrolls_ = root_.DispatcherQueue().CreateTimer();
  dragScrolls_.Interval(kDragStep);
  dragScrolls_.Tick([weak](const auto&, const auto&) {
    const auto self = weak.lock();
    if (!self || !self->dragging_) return;
    const double height = self->scroller_.ActualHeight();
    const double by = self->dragAt_.Y < kDragEdge ? -kDragScroll : height - kDragEdge < self->dragAt_.Y ? kDragScroll : 0;
    if (by == 0) return;
    self->scroller_.ChangeView(nullptr, self->scroller_.VerticalOffset() + by, nullptr, true);
    self->Drag(self->dragAt_);
  });

  // the second button, a finger that rests, and the keyboard's menu key
  list_.ContextRequested([weak, fills](const xaml::UIElement&, const xaml::Input::ContextRequestedEventArgs& args) {
    const auto self = weak.lock();
    Point at;
    if (!self || !args.TryGetPosition(self->list_, at)) return;
    const auto spot = self->SpotUnder(at);
    const auto* row = spot ? self->RowAt(spot->index) : nullptr;
    if (!row) return;
    const Span span = self->span_.value_or(Span{});
    const auto [first, last] = std::minmax(span.from, span.to, [](const Spot& a, const Spot& b) {
      return std::pair(a.index, a.at) < std::pair(b.index, b.at);
    });
    const auto place = std::pair(spot->index, spot->at);
    const bool within = self->span_ && std::pair(first.index, first.at) <= place &&
                        (place <= std::pair(last.index, last.at) || (last.at < 0 && last.index == spot->index));
    if (!within) {
      // the word there; a thing that isn't words whole
      std::pair<size_t, size_t> word{0, 1};
      if (IsFileRowOfWords(row->kind_id)) {
        word = FileWordAt(winrt::to_hstring(row->text), static_cast<size_t>(std::max<int64_t>(0, spot->at)));
      }
      self->Select(self->SpotAt(spot->index, static_cast<int64_t>(word.first)),
                   self->SpotAt(spot->index, static_cast<int64_t>(word.second)));
    }
    args.Handled(true);
    controls::MenuFlyout menu;
    fills(menu);
    if (menu.Items().Size() != 0) menu.ShowAt(self->list_, at);
  });
}

void FilePage::BuildGrips() {
  const std::weak_ptr<FilePage> weak = weak_from_this();
  // the first moves the end that stands first, whichever the person began with
  for (const bool isFirst : {true, false}) {
    controls::Grid grip;
    grip.Width(kGrip);
    grip.Height(kGrip);
    grip.Background(xaml::Media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));
    grip.ManipulationMode(xaml::Input::ManipulationModes::None);
    AutomationProperties::SetAccessibilityView(grip, xaml::Automation::Peers::AccessibilityView::Raw);
    xaml::Shapes::Ellipse dot;
    dot.Width(kGripDot);
    dot.Height(kGripDot);
    dot.Fill(colors::MakeBrush(colors::kActionText));
    dot.VerticalAlignment(xaml::VerticalAlignment::Top);
    grip.Children().Append(dot);
    grip.PointerPressed([weak, isFirst](const IInspectable& sender, const xaml::Input::PointerRoutedEventArgs& args) {
      const auto self = weak.lock();
      if (!self || !self->span_) return;
      args.Handled(true);
      const Span span = *self->span_;
      const bool inOrder = std::pair(span.from.index, span.from.at) <= std::pair(span.to.index, span.to.at);
      // the other end stays
      self->dragFrom_ = isFirst == inOrder ? span.to : span.from;
      self->dragging_ = sender.as<xaml::UIElement>().CapturePointer(args.Pointer());
      if (self->dragging_) self->dragScrolls_.Start();
    });
    grip.PointerMoved([weak](const IInspectable&, const xaml::Input::PointerRoutedEventArgs& args) {
      const auto self = weak.lock();
      if (!self || !self->dragging_) return;
      args.Handled(true);
      // the finger is under the line that it means
      Point at = args.GetCurrentPoint(self->scroller_).Position();
      at.Y -= static_cast<float>(kGrip / 2);
      self->Drag(at);
    });
    const auto ends = [weak](const IInspectable&, const xaml::Input::PointerRoutedEventArgs&) {
      const auto self = weak.lock();
      if (!self) return;
      self->dragScrolls_.Stop();
      self->dragFrom_.reset();
      if (!std::exchange(self->dragging_, false)) return;
      self->catcher_.Focus(xaml::FocusState::Programmatic);
      self->PlaceGrips();
    };
    grip.PointerReleased(ends);
    grip.PointerCaptureLost(ends);
    grips_.Children().Append(grip);
  }
  SetShown(grips_, false);
}

void FilePage::PlaceGrips() {
  const bool shows = span_ && byFinger_ && span_->from != span_->to;
  SetShown(grips_, shows);
  if (!shows) return;
  // where the rows stand is known once they are laid out
  root_.DispatcherQueue().TryEnqueue(winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [weak = weak_from_this()] {
    const auto self = weak.lock();
    if (!self || !self->span_) return;
    const auto place = [](const Spot& spot) { return std::pair(spot.index, spot.at < 0 ? INT64_MAX : spot.at); };
    const bool inOrder = place(self->span_->from) <= place(self->span_->to);
    uint32_t at = 0;
    for (const Spot& spot : {inOrder ? self->span_->from : self->span_->to, inOrder ? self->span_->to : self->span_->from}) {
      const auto grip = self->grips_.Children().GetAt(at++).as<controls::Grid>();
      const auto view = self->shown_.find(spot.index);
      SetShown(grip, view != self->shown_.end());
      if (view == self->shown_.end()) continue;
      const auto box = view->second->root().TransformToVisual(self->grips_).TransformBounds(
          view->second->BoxOf(spot.at < 0 ? self->SizeOf(spot.index) : spot.at));
      controls::Canvas::SetLeft(grip, box.X - kGrip / 2);
      controls::Canvas::SetTop(grip, box.Y + box.Height);
    }
  });
}

// ---- where it stands -----------------------------------------------------------

FilePage::Ends FilePage::EndsOf(const FileCaller& file, const Span& span) {
  const auto known = [&file](Spot spot) {
    if (spot.rowId != 0 && 0 <= spot.at) return spot;
    const auto rows = file.getPageRows(spot.index, 1);
    if (!rows || rows->empty()) return spot;
    const urnet::FilePageRow& row = rows->front();
    spot.rowId = row.id;
    if (spot.at < 0) spot.at = IsFileRowOfWords(row.kind_id) ? static_cast<int64_t>(winrt::to_hstring(row.text).size()) : 1;
    return spot;
  };
  const Spot from = known(span.from);
  const Spot to = known(span.to);
  return {.startRowId = from.rowId, .start = from.at, .endRowId = to.rowId, .end = to.at};
}

int64_t FilePage::SizeOf(int64_t index) const {
  const auto* row = RowAt(index);
  if (!row) return -1;
  return IsFileRowOfWords(row->kind_id) ? static_cast<int64_t>(winrt::to_hstring(row->text).size()) : 1;
}

FilePage::Spot FilePage::SpotAt(int64_t index, int64_t at) const {
  index = std::clamp<int64_t>(index, 0, std::max<int64_t>(0, page_.row_count - 1));
  const auto* row = RowAt(index);
  if (!row) return {.index = index, .at = at};
  const int64_t size = SizeOf(index);
  return {.index = index, .rowId = row->id, .at = at < 0 ? size : std::min(at, size)};
}

std::optional<FilePage::Spot> FilePage::SpotUnder(Point inList) const {
  std::optional<Spot> nearest;
  double least = 0;
  for (const auto& [index, view] : shown_) {
    const kit::FrameworkElement root = view->root();
    const Point top = root.TransformToVisual(list_).TransformPoint({0, 0});
    const double bottom = top.Y + root.ActualHeight();
    const double away = inList.Y < top.Y ? top.Y - inList.Y : bottom < inList.Y ? inList.Y - bottom : 0;
    if (nearest && least <= away) continue;
    least = away;
    const Point within{std::max(0.0f, inList.X - top.X),
                       static_cast<float>(std::clamp(inList.Y - top.Y, 0.0f, static_cast<float>(root.ActualHeight())))};
    nearest = SpotAt(index, view->PlaceAt(within).value_or(0));
  }
  return nearest;
}

void FilePage::Select(Spot from, Spot to) {
  if (page_.row_count == 0) return;
  StopWriting(false);
  chosenId_.reset();
  span_ = Span{from, to};
  DrawAll();
  if (!dragging_) BringIntoView(to.index);
  // what it reached is said, since the keyboard stays where it is
  const auto* row = RowAt(to.index);
  const kit::hstring spoken =
      row ? FactsLine({FileRowName(row->kind_id, row->level), NameText(row->text)}) : Loc("file_doc_page");
  AutomationProperties::SetName(catcher_, spoken);
  catcher_.IsReadOnly(!editable_);
  if (dragging_) return;
  if (catcher_.FocusState() == xaml::FocusState::Unfocused) {
    catcher_.Focus(xaml::FocusState::Programmatic);
  } else if (const auto peer = xaml::Automation::Peers::FrameworkElementAutomationPeer::FromElement(catcher_)) {
    peer.RaiseNotificationEvent(xaml::Automation::Peers::AutomationNotificationKind::Other,
                                xaml::Automation::Peers::AutomationNotificationProcessing::MostRecent, spoken, L"row");
  }
}

void FilePage::SelectAll() { Select(SpotAt(0, 0), SpotAt(page_.row_count - 1, -1)); }

void FilePage::Unselect() {
  if (!std::exchange(span_, std::nullopt)) return;
  DrawAll();
}

void FilePage::KeepSelection() {
  if (!span_) return;
  for (Spot* spot : {&span_->from, &span_->to}) {
    if (spot->rowId == 0) continue;
    const auto* row = RowAt(spot->index);
    // one that isn't held stays by its id: the file finds it, or says that it went
    if (row && row->id == spot->rowId) continue;
    if (const auto index = IndexOf(spot->rowId)) {
      spot->index = *index;
    } else if (row) {
      span_.reset();
      return;
    }
  }
}

void FilePage::DrawSelection(int64_t index, const urnet::FilePageRow& row, FileRowState& state) const {
  if (!span_) return;
  const auto place = [](const Spot& spot) { return std::pair(spot.index, spot.at < 0 ? INT64_MAX : spot.at); };
  const auto [first, last] = std::minmax({place(span_->from), place(span_->to)});
  if (index < first.first || last.first < index) return;
  const int64_t size = IsFileRowOfWords(row.kind_id) ? static_cast<int64_t>(winrt::to_hstring(row.text).size()) : 1;
  const int64_t start = index == first.first ? std::min(first.second, size) : 0;
  const int64_t end = index == last.first ? std::min(last.second, size) : size;
  if (IsFileRowOfWords(row.kind_id) && 0 < size) {
    state.markedStart = start;
    state.markedEnd = end;
  } else {
    // a thing that is selected whole, and an empty row between two others
    state.marked = start < end || (size == 0 && first.first != last.first);
  }
}

void FilePage::Drag(Point inScroller) {
  dragAt_ = inScroller;
  const auto spot = SpotUnder(scroller_.TransformToVisual(list_).TransformPoint(inScroller));
  if (!spot || !dragFrom_ || (span_ && span_->to == *spot)) return;
  Select(*dragFrom_, *spot);
}

// ---- what is done with it ------------------------------------------------------

bool FilePage::PressedSelectionKey(VirtualKey key) {
  if (!span_) return false;
  const bool shift = IsKeyDown(VirtualKey::Shift);
  if (IsKeyDown(VirtualKey::Control) && !IsKeyDown(VirtualKey::Menu)) {
    switch (key) {
      case VirtualKey::C:
      case VirtualKey::X:
        CopySelected(key == VirtualKey::X);
        return true;
      case VirtualKey::A:
        SelectAll();
        return true;
      case VirtualKey::Z:
      case VirtualKey::Y:
        host_.history(key == VirtualKey::Y || shift);
        return true;
      default:
        break;
    }
  }
  const bool isWord = IsKeyDown(VirtualKey::Control);
  Spot to = span_->to;
  const auto* row = RowAt(to.index);
  const bool isWords = row && IsFileRowOfWords(row->kind_id);
  const std::wstring text = isWords ? std::wstring(winrt::to_hstring(row->text)) : std::wstring();
  const int64_t size = SizeOf(to.index);
  if (to.at < 0) to.at = std::max<int64_t>(0, size);
  switch (key) {
    case VirtualKey::Left:
      if (0 < to.at) {
        const auto at = static_cast<size_t>(to.at);
        to.at = isWords ? static_cast<int64_t>(isWord ? FileWordBack(text, at) : FileStepBack(text, at)) : 0;
      } else if (0 < to.index) {
        to = SpotAt(to.index - 1, -1);
      }
      break;
    case VirtualKey::Right:
      if (to.at < size) {
        const auto at = static_cast<size_t>(to.at);
        to.at = isWords ? static_cast<int64_t>(isWord ? FileWordOn(text, at) : FileStepOn(text, at)) : 1;
      } else if (to.index + 1 < page_.row_count) {
        to = SpotAt(to.index + 1, 0);
      }
      break;
    case VirtualKey::Up:
      to = 0 < to.index ? SpotAt(to.index - 1, to.at) : SpotAt(0, 0);
      break;
    case VirtualKey::Down:
      to = to.index + 1 < page_.row_count ? SpotAt(to.index + 1, to.at) : SpotAt(to.index, -1);
      break;
    case VirtualKey::Home:
      to = SpotAt(isWord ? 0 : to.index, 0);
      break;
    case VirtualKey::End:
      to = SpotAt(isWord ? page_.row_count - 1 : to.index, -1);
      break;
    case VirtualKey::Escape: {
      const int64_t index = to.index;
      Unselect();
      if (const auto view = shown_.find(index); view != shown_.end()) view->second->root().Focus(xaml::FocusState::Keyboard);
      return true;
    }
    case VirtualKey::Back:
    case VirtualKey::Delete:
      if (!waiting_) {
        Replace("");
      } else if (key == VirtualKey::Back && !ahead_.empty()) {
        ahead_.pop_back();
      }
      return true;
    case VirtualKey::Enter:
      if (waiting_) {
        ahead_ += L'\r';
      } else {
        Replace("\n");
      }
      return true;
    default:
      return false;
  }
  if (shift) {
    Select(span_->from, to);
    return true;
  }
  // without Shift the cursor goes to the end that the key points to
  const auto place = [](const Spot& spot) { return std::pair(spot.index, spot.at < 0 ? INT64_MAX : spot.at); };
  const auto [first, last] = std::minmax(span_->from, span_->to, [&](const Spot& a, const Spot& b) { return place(a) < place(b); });
  const bool isBack = key == VirtualKey::Left || key == VirtualKey::Up || key == VirtualKey::Home;
  const Spot goes = isBack ? first : last;
  Unselect();
  const auto at = static_cast<size_t>(std::max<int64_t>(0, goes.at < 0 ? SizeOf(goes.index) : goes.at));
  if (CanWrite({.index = goes.index})) {
    Write({.index = goes.index}, at, at);
  } else if (const auto view = shown_.find(goes.index); view != shown_.end()) {
    view->second->root().Focus(xaml::FocusState::Keyboard);
  }
  return true;
}

void FilePage::TypedOver() {
  if (composing_) return;
  const std::wstring text(catcher_.Text());
  if (text.empty()) return;
  catcher_.Text(kit::hstring{});
  if (!editable_) return;
  if (waiting_) {
    // on its way already: these go behind it, into the row that the file names
    ahead_ += text;
  } else if (span_) {
    Replace(winrt::to_string(text));
  }
}

void FilePage::Replace(const std::string& text) {
  if (!editable_ || !span_) return;
  waiting_ = true;
  ahead_.clear();
  // it stays selected until the file did it, and where the file says no
  Do([span = *span_, text](const FileCaller& file) {
    const Ends ends = EndsOf(file, span);
    file.editRows(ends.startRowId, ends.start, ends.endRowId, ends.end, text);
  });
}

void FilePage::CopySelected(bool cuts) {
  if (!span_) return;
  host_.file->Ask<std::string>(
      [span = *span_](const FileCaller& file) {
        const Ends ends = EndsOf(file, span);
        return file.copyRows(ends.startRowId, ends.start, ends.endRowId, ends.end);
      },
      [weak = weak_from_this(), copy = host_.copy, cuts](const std::string* text, bool latest) {
        if (!text || text->empty()) return;
        copy(kit::hstring{FileRowCopied(winrt::to_hstring(*text))});
        const auto self = weak.lock();
        // only what the clipboard has goes, and only if it is still what is selected
        if (cuts && latest && self) self->Replace("");
      });
}

winrt::fire_and_forget FilePage::PasteOver() {
  const std::weak_ptr<FilePage> weak = weak_from_this();
  const kit::hstring copied = co_await CopiedText();
  if (const auto self = weak.lock(); self && !copied.empty()) self->Replace(winrt::to_string(FileOneLineEnd(copied)));
}

std::vector<kit::Action> FilePage::SelectionMenu() {
  std::vector<kit::Action> acts;
  if (!span_) return acts;
  const std::weak_ptr<FilePage> weak = weak_from_this();
  const auto add = [&](const char* key, void (*does)(FilePage&)) {
    acts.push_back({.label = Loc(key), .run = [weak, does] {
                      if (const auto self = weak.lock()) does(*self);
                    }});
  };
  const bool any = span_->from != span_->to;
  if (any && editable_) add("file_doc_cut", [](FilePage& page) { page.CopySelected(true); });
  if (any) add("file_doc_copy", [](FilePage& page) { page.CopySelected(false); });
  if (editable_) add("file_doc_paste", [](FilePage& page) { page.PasteOver(); });
  if (any && editable_) add("file_doc_delete", [](FilePage& page) { page.Replace(""); });
  return acts;
}

}  // namespace urnw::sidecar::bot
