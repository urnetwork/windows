// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/FilePageField.h"

#include <algorithm>
#include <utility>

#include <winrt/Microsoft.UI.Text.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Text.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/FileDocumentParts.h"
#include "UrColors.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace text = winrt::Microsoft::UI::Text;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::Foundation::Point;
using winrt::Windows::Foundation::Rect;
using winrt::Windows::System::VirtualKey;

namespace {

// the box's own frame and ground, which its style can't take from every state
void HideFrame(const controls::RichEditBox& box) {
  const auto resources = box.Resources();
  const xaml::Media::SolidColorBrush none(winrt::Windows::UI::Color{0, 0, 0, 0});
  for (const wchar_t* key :
       {L"TextControlBackgroundPointerOver", L"TextControlBackgroundFocused", L"TextControlBackgroundDisabled",
        L"TextControlBorderBrushPointerOver", L"TextControlBorderBrushFocused", L"TextControlBorderBrushDisabled"}) {
    resources.Insert(winrt::box_value(kit::hstring{key}), none);
  }
  resources.Insert(winrt::box_value(kit::hstring{L"TextControlBorderThemeThicknessFocused"}),
                   winrt::box_value(xaml::ThicknessHelper::FromUniformLength(0)));
}

text::FormatEffect EffectOf(bool on) { return on ? text::FormatEffect::On : text::FormatEffect::Off; }

}  // namespace

std::shared_ptr<FilePageField> FilePageField::Make(Acts acts, const Look& look) {
  LoadLook();
  const std::shared_ptr<FilePageField> made(new FilePageField(std::move(acts)));
  made->Build(look);
  return made;
}

void FilePageField::Build(const Look& look) {
  box_ = controls::RichEditBox();
  box_.Style(kit::StyleOf(look.styleKey));
  HideFrame(box_);
  if (0 < look.size) box_.FontSize(look.size);
  if (look.bold) box_.FontWeight(text::FontWeights::SemiBold());
  if (look.alignId == "center") box_.TextAlignment(xaml::TextAlignment::Center);
  if (look.alignId == "right") box_.TextAlignment(xaml::TextAlignment::Right);
  xaml::Automation::AutomationProperties::SetName(box_, look.name);
  // Undo is the file's
  box_.Document().UndoLimit(0);

  const std::weak_ptr<FilePageField> weak = weak_from_this();
  box_.TextChanged([weak](const IInspectable&, const xaml::RoutedEventArgs&) {
    if (const auto self = weak.lock()) self->OnText();
  });
  box_.SelectionChanged([weak](const IInspectable&, const xaml::RoutedEventArgs&) {
    if (const auto self = weak.lock()) self->OnSelected();
  });
  box_.TextCompositionStarted([weak](const auto&, const auto&) {
    if (const auto self = weak.lock()) self->composing_ = true;
  });
  box_.TextCompositionEnded([weak](const auto&, const auto&) {
    const auto self = weak.lock();
    if (!self) return;
    self->composing_ = false;
    self->OnText();
  });
  box_.PreviewKeyDown([weak](const IInspectable&, const xaml::Input::KeyRoutedEventArgs& args) {
    if (const auto self = weak.lock()) self->OnKey(args);
  });
  box_.CharacterReceived([weak](const auto&, const xaml::Input::CharacterReceivedRoutedEventArgs& args) {
    const auto self = weak.lock();
    // a control's own letter is no text; Return and Back are
    if (!self || !self->waiting_ || !self->acts_.ahead) return;
    const wchar_t letter = args.Character();
    if (letter < L' ' && letter != L'\r' && letter != L'\b') return;
    args.Handled(true);
    self->acts_.ahead(letter);
  });
  // plain text alone: what a copied text looked like is not the file's to have
  box_.Paste([weak](const IInspectable&, const controls::TextControlPasteEventArgs& args) {
    args.Handled(true);
    if (const auto self = weak.lock()) self->Paste();
  });
  box_.Loaded([weak](const IInspectable&, const xaml::RoutedEventArgs&) {
    if (const auto self = weak.lock()) self->Place();
  });
}

std::wstring FilePageField::Shown() const {
  winrt::hstring shown;
  box_.Document().GetText(text::TextGetOptions::None, shown);
  std::wstring made(shown);
  // the box ends every text with one more line's end
  if (!made.empty() && made.back() == L'\r') made.pop_back();
  return made;
}

void FilePageField::Take(const std::string& file, const std::vector<urnet::FileMark>& marks) {
  if (composing_) return;
  std::wstring next = FileRowToBox(winrt::to_hstring(file));
  const auto same = [](const urnet::FileMark& a, const urnet::FileMark& b) {
    return a.kind_id == b.kind_id && a.start == b.start && a.end == b.end && a.target == b.target;
  };
  const bool another = next != text_;
  if (!another && marked_ && std::equal(marks.begin(), marks.end(), marks_.begin(), marks_.end(), same)) return;
  taking_ = true;
  const auto document = box_.Document();
  const bool locked = box_.IsReadOnly();
  // a box that can only be read takes no text from the app either
  if (locked) box_.IsReadOnly(false);
  if (another) {
    const int32_t start = document.Selection().StartPosition();
    const int32_t end = document.Selection().EndPosition();
    text_ = std::move(next);
    document.SetText(text::TextSetOptions::None, text_);
    const auto size = static_cast<int32_t>(text_.size());
    document.Selection().SetRange(std::min(start, size), std::min(end, size));
  }
  marks_ = marks;
  Mark(marks);
  marked_ = true;
  if (locked) box_.IsReadOnly(true);
  taking_ = false;
}

void FilePageField::Mark(const std::vector<urnet::FileMark>& marks) {
  const auto document = box_.Document();
  for (const FileRun& run : FileRunsOf(text_.size(), marks)) {
    const auto format =
        document.GetRange(static_cast<int32_t>(run.start), static_cast<int32_t>(run.end)).CharacterFormat();
    const bool isLink = 0 <= run.target && !run.picture;
    format.Bold(EffectOf(run.bold || text::FontWeights::SemiBold().Weight <= box_.FontWeight().Weight));
    format.Italic(EffectOf(run.italic));
    format.Strikethrough(EffectOf(run.strike));
    format.Underline(run.underline || isLink ? text::UnderlineType::Single : text::UnderlineType::None);
    format.Name(run.code ? kit::hstring{L"Consolas"} : box_.FontFamily().Source());
    format.ForegroundColor(isLink ? colors::kActionText : colors::kText);
  }
}

void FilePageField::OnText() {
  // a word that an input method still composes isn't sent
  if (composing_ || taking_) return;
  Flush();
}

void FilePageField::Flush() {
  if (taking_) return;
  std::wstring now = Shown();
  auto edit = FileRowEditOf(text_, now);
  if (!edit) return;
  text_ = std::move(now);
  // the marks over an edit are the file's to say again
  marked_ = false;
  edit->text = FileRowFromBox(edit->text);
  if (acts_.typed) acts_.typed(*edit);
}

void FilePageField::OnSelected() {
  if (composing_ || taking_ || waiting_) return;
  Flush();
  const auto selection = box_.Document().Selection();
  const auto within = [this](int32_t at) { return std::min(text_.size(), static_cast<size_t>(std::max(0, at))); };
  if (acts_.selected) acts_.selected(within(selection.StartPosition()), within(selection.EndPosition()));
}

double FilePageField::LineOf(int32_t at) const {
  Rect place;
  int32_t hit = 0;
  box_.Document().GetRange(at, at).GetRect(text::PointOptions::ClientCoordinates, place, hit);
  return place.Y;
}

void FilePageField::OnKey(const xaml::Input::KeyRoutedEventArgs& args) {
  if (composing_) return;
  if (waiting_) {
    // the letters come as such, and the keys that move are for the next row
    return;
  }
  const auto selection = box_.Document().Selection();
  const auto size = static_cast<int32_t>(text_.size());
  Key key{.key = args.Key(),
          .control = IsKeyDown(VirtualKey::Control) && !IsKeyDown(VirtualKey::Menu),
          .shift = IsKeyDown(VirtualKey::Shift),
          .start = static_cast<size_t>(std::clamp(selection.StartPosition(), 0, size)),
          .end = static_cast<size_t>(std::clamp(selection.EndPosition(), 0, size)),
          .size = text_.size()};
  if (key.key == VirtualKey::Up) key.onFirstLine = LineOf(selection.StartPosition()) <= LineOf(0);
  if (key.key == VirtualKey::Down) key.onLastLine = LineOf(size) <= LineOf(selection.EndPosition());
  // a line that goes on in the same row
  if (key.key == VirtualKey::Enter && key.shift && !key.control) {
    args.Handled(true);
    Type(L"\v");
    return;
  }
  if (acts_.pressed && acts_.pressed(key)) args.Handled(true);
}

winrt::fire_and_forget FilePageField::Paste() {
  const std::weak_ptr<FilePageField> weak = weak_from_this();
  const kit::hstring copied = co_await CopiedText();
  const auto self = weak.lock();
  if (!self || copied.empty() || self->box_.IsReadOnly()) co_return;
  std::wstring lines = FileOneLineEnd(copied);
  if (lines.find(L'\n') == std::wstring::npos) {
    self->Type(lines);
    co_return;
  }
  self->Flush();
  const auto selection = self->box_.Document().Selection();
  const auto size = static_cast<int32_t>(self->text_.size());
  if (self->acts_.pasted) {
    self->acts_.pasted(static_cast<size_t>(std::clamp(selection.StartPosition(), 0, size)),
                       static_cast<size_t>(std::clamp(selection.EndPosition(), 0, size)), std::move(lines));
  }
}

void FilePageField::Type(const std::wstring& typed) {
  if (typed.empty() || box_.IsReadOnly()) return;
  const auto selection = box_.Document().Selection();
  selection.SetText(text::TextSetOptions::None, FileRowToBox(typed));
  selection.Collapse(false);
  Flush();
}

void FilePageField::SetWaiting(bool waiting) {
  waiting_ = waiting;
  box_.IsReadOnly(waiting);
}

void FilePageField::Start(size_t start, size_t end) {
  place_ = {start, end};
  placeAt_.reset();
  Place();
}

void FilePageField::StartAt(Point place) {
  placeAt_ = place;
  place_.reset();
  Place();
}

void FilePageField::Keep() {
  if (place_ || placeAt_ || box_.FocusState() == xaml::FocusState::Unfocused) return;
  const auto selection = box_.Document().Selection();
  place_ = {static_cast<size_t>(std::max(0, selection.StartPosition())),
            static_cast<size_t>(std::max(0, selection.EndPosition()))};
}

void FilePageField::Place() {
  if (!box_.IsLoaded() || (!place_ && !placeAt_)) return;
  const auto document = box_.Document();
  if (const auto at = std::exchange(placeAt_, std::nullopt)) {
    // where the same text was pressed a moment ago
    box_.UpdateLayout();
    const auto range = document.GetRangeFromPoint(*at, text::PointOptions::ClientCoordinates);
    place_ = {static_cast<size_t>(std::max(0, range.StartPosition())), static_cast<size_t>(std::max(0, range.StartPosition()))};
  }
  const auto place = *std::exchange(place_, std::nullopt);
  const auto within = [this](size_t at) { return static_cast<int32_t>(std::min(at, text_.size())); };
  document.Selection().SetRange(within(place.first), within(place.second));
  box_.Focus(xaml::FocusState::Programmatic);
  OnSelected();
}

}  // namespace urnw::sidecar::bot
