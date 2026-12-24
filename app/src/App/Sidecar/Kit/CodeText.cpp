// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Kit/CodeText.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.Data.Text.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>

#include "Localization.h"

namespace urnw::sidecar::kit {

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace documents = xaml::Documents;
using controls::TextBlock;

// longer than this it is a log and no command, and wraps as any text does
constexpr size_t kMostUnits = 64'000;
constexpr double kArrow = 7;
constexpr double kArrowGap = 2;

double WidthOf(const wchar_t* styleKey, const std::wstring& text) {
  constexpr float kAny = std::numeric_limits<float>::infinity();
  const TextBlock block = MakeText(styleKey, hstring{text});
  block.TextWrapping(xaml::TextWrapping::NoWrap);
  block.Measure({kAny, kAny});
  return block.DesiredSize().Width;
}

// What each unit of a text takes in a line, by a style whose font has one width. What
// that font lacks is drawn in another one, so each such character is measured once.
class Widths {
 public:
  Widths(const wchar_t* styleKey, double scale)
      : styleKey_(styleKey), scale_(scale), column_(WidthOf(styleKey, std::wstring(kSample, L'0')) / kSample) {}
  bool Is(const wchar_t* styleKey, double scale) const { return styleKey_ == styleKey && scale_ == scale; }
  double column() const { return column_; }

  std::vector<double> Of(std::wstring_view text) {
    std::vector<double> widths(text.size(), 0);
    bool joined = false;
    for (size_t i = 0; i < text.size(); ++i) {
      const bool two = i + 1 < text.size() && IS_SURROGATE_PAIR(text[i], text[i + 1]);
      const char32_t c = two ? 0x10000 + ((text[i] - 0xD800) << 10) + (text[i + 1] - 0xDC00) : text[i];
      // what a joiner joins is one picture
      if (!std::exchange(joined, c == 0x200D) && c != 0x200D) widths[i] = Of(c, text.substr(i, two ? 2 : 1));
      if (two) ++i;
    }
    SetTabWidths(text, column_, widths);
    return widths;
  }

 private:
  static constexpr size_t kSample = 64;

  double Of(char32_t c, std::wstring_view units) {
    if (0x20 <= c && c < 0x7F) return column_;
    // by where it stands (SetTabWidths)
    if (c == L'\t') return 0;
    // the ideographs, and Hangul, each have one width
    const char32_t like = 0x4E00 <= c && c <= 0x9FFF ? 0x4E00 : 0xAC00 <= c && c <= 0xD7A3 ? 0xAC00 : c;
    const auto found = others_.find(like);
    if (found != others_.end()) return found->second;
    std::wstring sample = L"0";
    for (int i = 0; i < 8; ++i) sample += units;
    sample += L'0';
    // less than this is a mark on the character before it
    double width = (WidthOf(styleKey_, sample) - 2 * column_) / 8;
    if (width < column_ / 8) width = 0;
    return others_[like] = width;
  }

  const wchar_t* styleKey_;
  double scale_;
  double column_;
  std::unordered_map<char32_t, double> others_;
};

Widths& WidthsOf(const wchar_t* styleKey, double scale) {
  // for the process, never freed
  static auto* kept = new std::vector<std::unique_ptr<Widths>>();
  for (const auto& widths : *kept) {
    if (widths->Is(styleKey, scale)) return *widths;
  }
  kept->push_back(std::make_unique<Widths>(styleKey, scale));
  return *kept->back();
}

// Where Thai's words begin: it writes no spaces between them.
std::set<size_t> ThaiWords(const hstring& text) {
  std::set<size_t> starts;
  if (std::none_of(text.begin(), text.end(), [](wchar_t c) { return 0x0E00 <= c && c <= 0x0E7F; })) return starts;
  try {
    const winrt::Windows::Data::Text::WordsSegmenter segmenter(L"th");
    for (const auto& word : segmenter.GetTokens(text)) {
      const size_t at = word.SourceTextSegment().StartPosition;
      if (0 < at && at < text.size() && 0x0E00 <= text[static_cast<uint32_t>(at)] &&
          0x0E00 <= text[static_cast<uint32_t>(at - 1)]) {
        starts.insert(at);
      }
    }
  } catch (const winrt::hresult_error&) {
    // then a word is as long as Thai writes on
  }
  return starts;
}

// Down and back at a line's end, down and on where a word begins again.
xaml::Shapes::Polyline ArrowOf(bool atEnd) {
  xaml::Shapes::Polyline arrow;
  arrow.Style(StyleOf(L"KitCodeArrowStyle"));
  const auto x = [atEnd](double from) { return static_cast<float>(atEnd ? kArrow - from : from); };
  constexpr float kTurn = static_cast<float>(kArrow * 0.6);
  constexpr float kHead = static_cast<float>(kArrow * 0.35);
  const auto points = arrow.Points();
  points.Append({x(0), 0});
  points.Append({x(0), kTurn});
  points.Append({x(kArrow), kTurn});
  points.Append({x(kArrow - kHead), kTurn - kHead});
  points.Append({x(kArrow), kTurn});
  points.Append({x(kArrow - kHead), kTurn + kHead});
  return arrow;
}

bool IsCopyKey(winrt::Windows::System::VirtualKey key) {
  using winrt::Windows::System::VirtualKey;
  const auto down = [](VirtualKey of) {
    constexpr auto kDown = winrt::Windows::UI::Core::CoreVirtualKeyStates::Down;
    return (winrt::Microsoft::UI::Input::InputKeyboardSource::GetKeyStateForCurrentThread(of) & kDown) == kDown;
  };
  // AltGr is both
  return (key == VirtualKey::C || key == VirtualKey::Insert) && down(VirtualKey::Control) && !down(VirtualKey::Menu);
}

}  // namespace

std::shared_ptr<CodeText> CodeText::Make(const wchar_t* styleKey) {
  std::shared_ptr<CodeText> made(new CodeText(styleKey));
  const std::weak_ptr<CodeText> weak = made;
  made->root_.SizeChanged([weak](const auto&, const auto&) {
    if (const auto self = weak.lock()) self->Break();
  });
  if (!made->words_.IsTextSelectionEnabled()) return made;
  // a TextBlock doesn't ask before it copies, and would copy the line ends with it
  made->words_.PreviewKeyDown([weak](const auto&, const xaml::Input::KeyRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self || !IsCopyKey(args.Key())) return;
    args.Handled(true);
    self->CopySelected();
  });
  const auto offer = [weak] {
    controls::MenuFlyoutItem copy;
    copy.Text(hstring{Localized("copy")});
    copy.Click([weak](const auto&, const auto&) {
      if (const auto self = weak.lock()) self->CopySelected();
    });
    controls::MenuFlyout menu;
    menu.Items().Append(copy);
    return menu;
  };
  made->words_.ContextFlyout(offer());
  // the one that comes up beside a selection
  made->words_.SelectionFlyout(offer());
  return made;
}

CodeText::CodeText(const wchar_t* styleKey) : styleKey_(styleKey) {
  words_ = MakeText(styleKey);
  atPageStart_ = words_.TextAlignment() != xaml::TextAlignment::DetectFromContent;
  // as its words have it, so the arrows stand where the lines begin and end
  root_.FlowDirection(xaml::FlowDirection::LeftToRight);
  arrows_.IsHitTestVisible(false);
  xaml::Automation::AutomationProperties::SetAccessibilityView(arrows_,
                                                               xaml::Automation::Peers::AccessibilityView::Raw);
  root_.Children().Append(words_);
  root_.Children().Append(arrows_);
}

void CodeText::Show(const hstring& text) {
  if (text == text_) return;
  text_ = text;
  widths_.clear();
  lines_.clear();
  runs_.clear();
  arrows_.Children().Clear();
  words_.Text(text);
  // its lines are no part of it to a screen reader
  xaml::Automation::AutomationProperties::SetName(words_, text);
  Break();
}

void CodeText::Break() {
  // the platform rounds where it lays out, and a line one pixel too wide would wrap again
  const double room = root_.ActualWidth() - 1;
  if (room <= 0 || text_.empty() || kMostUnits < text_.size()) return;
  if (atPageStart_) {
    const auto page = xaml::Media::VisualTreeHelper::GetParent(root_).try_as<FrameworkElement>();
    const bool fromRight = page && page.FlowDirection() == xaml::FlowDirection::RightToLeft;
    words_.TextAlignment(fromRight ? xaml::TextAlignment::Right : xaml::TextAlignment::Left);
  }
  const double scale = TextScale();
  if (widths_.empty() || scale != scale_) {
    Widths& widths = WidthsOf(styleKey_, scale);
    widths_ = widths.Of(text_);
    column_ = widths.column();
    scale_ = scale;
  }
  const std::wstring_view text = text_;
  const std::set<size_t> words = ThaiWords(text_);
  std::vector<CodeLine> lines = CodeLinesOf(text, widths_, room, [&](size_t at) {
    return words.contains(at) || WrapsBetween(text[at - 1], text[at]);
  });
  if (lines != lines_) {
    lines_ = std::move(lines);
    runs_.clear();
    const auto inlines = words_.Inlines();
    inlines.Clear();
    for (const CodeLine& line : lines_) {
      if (!runs_.empty()) inlines.Append(documents::LineBreak());
      documents::Run run;
      run.Text(hstring{DrawnOf(line)});
      inlines.Append(run);
      runs_.push_back(run);
    }
  }
  if (std::none_of(lines_.begin(), lines_.end(), [](const CodeLine& line) { return line.goesOn; })) {
    arrows_.Children().Clear();
    return;
  }
  if (std::exchange(marking_, true)) return;
  // where a line stands is known once it is laid out
  const std::weak_ptr<CodeText> weak = weak_from_this();
  laidOut_ = words_.LayoutUpdated(winrt::auto_revoke, [weak](const auto&, const auto&) {
    const auto self = weak.lock();
    if (!self) return;
    self->marking_ = false;
    self->laidOut_.revoke();
    self->Mark();
  });
}

void CodeText::Mark() {
  const auto drawn = arrows_.Children();
  drawn.Clear();
  if (runs_.size() != lines_.size()) return;
  const double width = root_.ActualWidth();
  const auto put = [&](size_t line, bool atEnd) {
    const auto first = runs_[line].ContentStart().GetCharacterRect(documents::LogicalDirection::Forward);
    const auto last = runs_[line].ContentEnd().GetCharacterRect(documents::LogicalDirection::Backward);
    // Arabic text begins at the right
    const bool turned = last.X < first.X;
    const xaml::Shapes::Polyline arrow = ArrowOf(atEnd != turned);
    const double x = atEnd    ? turned ? -kArrowGap - kArrow : width + kArrowGap
                     : turned ? first.X + kArrowGap
                              : first.X - kArrowGap - kArrow;
    controls::Canvas::SetLeft(arrow, x);
    controls::Canvas::SetTop(arrow, first.Y + (first.Height - kArrow) / 2);
    drawn.Append(arrow);
  };
  for (size_t i = 0; i < lines_.size(); ++i) {
    if (lines_[i].goesOn) put(i, true);
    if (lines_[i].inWord) put(i, false);
  }
}

size_t CodeText::SpacesOf(size_t tab) const {
  return column_ <= 0 ? 1 : static_cast<size_t>(std::max(1L, std::lround(widths_[tab] / column_)));
}

std::wstring CodeText::DrawnOf(const CodeLine& line) const {
  std::wstring drawn;
  for (size_t i = line.from; i < line.to; ++i) {
    if (text_[static_cast<uint32_t>(i)] == L'\t') {
      drawn.append(SpacesOf(i), L' ');
    } else {
      drawn += text_[static_cast<uint32_t>(i)];
    }
  }
  return drawn;
}

// The place in text_ of one between or in the lines that are drawn.
size_t CodeText::PlaceOf(const documents::TextPointer& at) const {
  const int32_t offset = at.Offset();
  for (size_t i = runs_.size(); 0 < i; --i) {
    const int32_t begins = runs_[i - 1].ContentStart().Offset();
    if (offset < begins) continue;
    const CodeLine& line = lines_[i - 1];
    size_t left = static_cast<size_t>(offset - begins);
    size_t place = line.from;
    while (place < line.to && 0 < left) {
      const size_t drawn = text_[static_cast<uint32_t>(place)] == L'\t' ? SpacesOf(place) : 1;
      // in the middle of a tab is before it
      if (left < drawn) break;
      left -= drawn;
      ++place;
    }
    return place;
  }
  return 0;
}

// What is copied is the text, and none of the line ends that are only drawn. Where
// nothing is selected it is all of it.
void CodeText::CopySelected() {
  if (words_.SelectedText().empty()) {
    kit::Copy(text_);
    return;
  }
  if (runs_.empty()) {
    kit::Copy(words_.SelectedText());
    return;
  }
  const documents::TextPointer one = words_.SelectionStart();
  const documents::TextPointer two = words_.SelectionEnd();
  if (!one || !two) return;
  const auto [from, to] = std::minmax({PlaceOf(one), PlaceOf(two)});
  if (from < to) kit::Copy(hstring{std::wstring_view(text_).substr(from, to - from)});
}

}  // namespace urnw::sidecar::kit
