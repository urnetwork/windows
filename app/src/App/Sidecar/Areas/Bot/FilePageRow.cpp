// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/FilePageRow.h"

#include <algorithm>
#include <utility>

#include <winrt/Microsoft.UI.Text.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Text.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Core/FileDocumentPlaces.h"
#include "UrColors.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace documents = xaml::Documents;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::System::VirtualKey;
using xaml::Automation::AutomationProperties;

namespace {

// of a level in a list
constexpr double kIndent = 24;
// about a line's height, so that the scroll bar is right before a row was read
constexpr double kLineHeight = 32;
constexpr double kHeadingSizes[] = {28, 24, 20, 18, 16, 16};

const std::vector<urnet::FileMark>& MarksOf(const std::optional<urnet::FileMarkList>& marks) {
  static const std::vector<urnet::FileMark> kNone;
  return marks ? *marks : kNone;
}

bool SameMarks(const std::optional<urnet::FileMarkList>& a, const std::optional<urnet::FileMarkList>& b) {
  const auto& one = MarksOf(a);
  const auto& other = MarksOf(b);
  return std::equal(one.begin(), one.end(), other.begin(), other.end(),
                    [](const urnet::FileMark& x, const urnet::FileMark& y) {
                      return x.kind_id == y.kind_id && x.start == y.start && x.end == y.end && x.target == y.target;
                    });
}

bool SameCells(const std::optional<urnet::FilePageCellList>& a, const std::optional<urnet::FilePageCellList>& b) {
  if (!a || !b) return !a && !b;
  return std::equal(a->begin(), a->end(), b->begin(), b->end(),
                    [](const urnet::FilePageCell& x, const urnet::FilePageCell& y) {
                      return x.row == y.row && x.column == y.column && x.column_count == y.column_count &&
                             x.can_edit == y.can_edit && x.text == y.text && SameMarks(x.marks, y.marks);
                    });
}

// Whether both are drawn alike.
bool SameRow(const urnet::FilePageRow& a, const urnet::FilePageRow& b) {
  return a.id == b.id && a.kind_id == b.kind_id && a.level == b.level && a.indent == b.indent && a.quote == b.quote &&
         a.label == b.label && a.is_checked == b.is_checked && a.text == b.text && a.align_id == b.align_id &&
         a.language == b.language && a.row_count == b.row_count && a.column_count == b.column_count &&
         a.picture_key == b.picture_key && a.target == b.target && a.words == b.words && a.width == b.width &&
         a.height == b.height && a.kept_id == b.kept_id && a.can_edit == b.can_edit && SameMarks(a.marks, b.marks) &&
         SameCells(a.cells, b.cells);
}

bool SameState(const FileRowState& a, const FileRowState& b) {
  return a.editable == b.editable && a.chosen == b.chosen && a.marked == b.marked && a.markedStart == b.markedStart &&
         a.markedEnd == b.markedEnd && a.foundStart == b.foundStart &&
         a.foundEnd == b.foundEnd && a.foundAt == b.foundAt && a.fieldAt == b.fieldAt && a.field == b.field;
}

// `row` without the words that stand in the field.
urnet::FilePageRow WithoutField(const urnet::FilePageRow& row, const FileRowState& state) {
  urnet::FilePageRow rest = row;
  if (!state.field) return rest;
  if (state.fieldAt.row < 0) {
    rest.text.clear();
    rest.marks.reset();
  } else if (rest.cells) {
    for (urnet::FilePageCell& cell : *rest.cells) {
      if (cell.row != state.fieldAt.row || cell.column != state.fieldAt.column) continue;
      cell.text.clear();
      cell.marks.reset();
    }
  }
  return rest;
}

}  // namespace

bool IsFileRowOfWords(const std::string& kind) {
  return kind != urnet::FileRowTable && kind != urnet::FileRowPicture && kind != urnet::FileRowLine &&
         kind != urnet::FileRowCode && kind != urnet::FileRowSource && kind != urnet::FileRowKept;
}

FileRowLook FileRowLookOf(const urnet::FilePageRow& row) {
  FileRowLook look;
  if (row.kind_id == urnet::FileRowHeading) {
    look.size = kHeadingSizes[std::clamp<int64_t>(row.level, 1, 6) - 1];
    look.bold = true;
  } else if (row.kind_id == urnet::FileRowCode) {
    look.wordsStyleKey = L"BotFileRowCodeTextStyle";
    look.boxStyleKey = L"BotFileRowCodeBoxStyle";
  } else if (row.kind_id == urnet::FileRowSource) {
    look.wordsStyleKey = L"BotFileRowSourceTextStyle";
    look.boxStyleKey = L"BotFileRowCodeBoxStyle";
  }
  return look;
}

kit::hstring FileRowName(const std::string& kind, int64_t level) {
  if (kind == urnet::FileRowHeading) return Say("file_doc_row_heading", std::wstring(kit::CountText(level)));
  return Loc(FileRowKey(kind));
}

std::shared_ptr<FilePageRow> FilePageRow::Make(FileRowActs acts) {
  LoadLook();
  const std::shared_ptr<FilePageRow> made(new FilePageRow(std::move(acts)));
  made->Build();
  return made;
}

void FilePageRow::Build() {
  root_.Style(kit::StyleOf(L"BotFileRowStyle"));
  root_.Content(frame_);
  const std::weak_ptr<FilePageRow> weak = weak_from_this();
  root_.KeyDown([weak](const IInspectable&, const xaml::Input::KeyRoutedEventArgs& args) {
    const auto self = weak.lock();
    // not one that the field, a box or a link in the row is asked
    if (!self || args.OriginalSource() != self->root_ || !self->acts_.key) return;
    if (self->acts_.key(self->index_, args.Key())) args.Handled(true);
  });
  frame_.Tapped([weak](const IInspectable&, const xaml::Input::TappedRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self || !self->acts_.pressed) return;
    self->acts_.pressed({.index = self->index_}, {-1, -1}, IsKeyDown(VirtualKey::Shift));
    args.Handled(true);
  });
}

std::optional<int64_t> FilePageRow::PlaceAt(winrt::Windows::Foundation::Point point) const {
  if (!drawn_) return std::nullopt;
  if (!IsFileRowOfWords(drawn_->kind_id)) return point.Y < root_.ActualHeight() / 2 ? 0 : 1;
  if (!words_) return std::nullopt;
  return PlaceUnder(root_.TransformToVisual(words_).TransformPoint(point));
}

std::optional<int64_t> FilePageRow::PlaceUnder(winrt::Windows::Foundation::Point inWords) const {
  if (!words_ || inWords.X < 0) return std::nullopt;
  const auto place = words_.GetPositionFromPoint(inWords);
  if (!place) return std::nullopt;
  int64_t behind = 0;
  for (const Piece& piece : pieces_) {
    const int64_t start = piece.run.ContentStart().Offset();
    if (place.Offset() <= start) return piece.start;
    if (place.Offset() <= piece.run.ContentEnd().Offset()) {
      return piece.start + std::min<int64_t>(piece.size, place.Offset() - start);
    }
    behind = piece.start + piece.size;
  }
  return behind;
}

winrt::Windows::Foundation::Rect FilePageRow::BoxOf(int64_t place) const {
  const auto width = static_cast<float>(root_.ActualWidth());
  const auto height = static_cast<float>(root_.ActualHeight());
  for (const Piece& piece : pieces_) {
    if (piece.start + piece.size < place) continue;
    const auto at = piece.run.ContentStart().GetPositionAtOffset(
        static_cast<int32_t>(std::max<int64_t>(0, place - piece.start)), documents::LogicalDirection::Forward);
    if (!at) break;
    return words_.TransformToVisual(root_).TransformBounds(at.GetCharacterRect(documents::LogicalDirection::Forward));
  }
  return {place <= 0 ? 0 : width, 0, 0, height};
}

void FilePageRow::Clear() {
  words_ = nullptr;
  pieces_.clear();
  index_ = -1;
  drawn_.reset();
  state_ = {};
  frame_.Child(nullptr);
  AutomationProperties::SetName(root_, {});
}

void FilePageRow::Show(int64_t index, const urnet::FilePageRow* row, const FileRowState& state) {
  if (row) {
    urnet::FilePageRow next = WithoutField(*row, state);
    if (index_ == index && drawn_ && SameRow(*drawn_, next) && SameState(state_, state)) return;
    drawn_ = std::move(next);
  } else {
    drawn_.reset();
  }
  index_ = index;
  state_ = state;
  if (state.field && state.moves) state.moves();
  frame_.Child(nullptr);
  words_ = nullptr;
  pieces_.clear();
  frame_.Style(kit::StyleOf(state.chosen   ? L"BotFileFrameChosenStyle"
                            : state.marked ? L"BotFileFrameMarkedStyle"
                                           : L"BotFileFrameStyle"));
  root_.MinHeight(row ? 0 : kLineHeight);
  if (!row) {
    AutomationProperties::SetName(root_, {});
    AutomationProperties::SetHeadingLevel(root_, xaml::Automation::Peers::AutomationHeadingLevel::None);
    return;
  }
  // quotes and lists stand in, each level by the same
  controls::Grid line;
  int32_t column = 0;
  const auto add = [&](const kit::FrameworkElement& part, bool fills) {
    controls::ColumnDefinition width;
    if (!fills) width.Width(xaml::GridLengthHelper::Auto());
    line.ColumnDefinitions().Append(width);
    controls::Grid::SetColumn(part, column++);
    line.Children().Append(part);
  };
  for (int64_t at = 0; at < std::min<int64_t>(row->quote, 12); ++at) {
    controls::Border mark;
    mark.Style(kit::StyleOf(L"BotFileQuoteStyle"));
    add(mark, false);
  }
  line.Margin(xaml::ThicknessHelper::FromLengths(kIndent * static_cast<double>(std::clamp<int64_t>(row->indent, 0, kit::kSpaceM)), 0,
                                                 0, 0));
  if (row->kind_id == urnet::FileRowBullet || row->kind_id == urnet::FileRowNumber) {
    const auto label = kit::MakeText(
        L"BotFileLabelStyle", row->kind_id == urnet::FileRowBullet ? kit::hstring{L"\u2022"} : NameText(row->label));
    label.Margin(xaml::ThicknessHelper::FromLengths(0, 0, kit::kSpaceS, 0));
    label.MinWidth(kIndent - kit::kSpaceS);
    AutomationProperties::SetAccessibilityView(label, xaml::Automation::Peers::AccessibilityView::Raw);
    add(label, false);
  } else if (row->kind_id == urnet::FileRowCheck) {
    controls::CheckBox box;
    box.MinWidth(0);
    box.MinHeight(0);
    box.Padding(xaml::ThicknessHelper::FromUniformLength(0));
    box.Margin(xaml::ThicknessHelper::FromLengths(0, 0, kit::kSpaceS, 0));
    box.VerticalAlignment(xaml::VerticalAlignment::Top);
    box.IsChecked(row->is_checked);
    box.IsEnabled(state.editable && row->can_edit);
    AutomationProperties::SetName(box, row->text.empty() ? Loc("file_doc_row_check") : NameText(row->text));
    box.Click([weak = weak_from_this(), on = row->is_checked](const IInspectable& sender, const xaml::RoutedEventArgs&) {
      // the change is the file's to make, and its next state shows it
      sender.as<controls::CheckBox>().IsChecked(on);
      const auto self = weak.lock();
      if (self && self->acts_.checked) self->acts_.checked(self->index_, !on);
    });
    add(box, false);
  }
  add(MakePart(*row, state), true);
  frame_.Child(line);

  // a heading is one to a screen reader, with its level, and every other row says what it is
  AutomationProperties::SetHeadingLevel(
      root_, row->kind_id == urnet::FileRowHeading
                 ? static_cast<xaml::Automation::Peers::AutomationHeadingLevel>(std::clamp<int64_t>(row->level, 1, 6))
                 : xaml::Automation::Peers::AutomationHeadingLevel::None);
  const kit::hstring kind = row->kind_id == urnet::FileRowText || row->kind_id == urnet::FileRowSource ||
                                    row->kind_id == urnet::FileRowHeading
                                ? kit::hstring{}
                            : row->kind_id == urnet::FileRowKept ? Loc(FileKeptKey(row->kept_id))
                                                                 : FileRowName(row->kind_id, row->level);
  AutomationProperties::SetName(
      root_, FactsLine({kind, NameText(row->label), StartOf(row->text.empty() ? row->words : row->text)}));
}

// The field, out of the element it stood in.
kit::FrameworkElement FieldOf(const FileRowState& state) {
  if (const auto before = state.field.Parent()) {
    if (const auto frame = before.try_as<controls::Border>()) frame.Child(nullptr);
    if (const auto grid = before.try_as<controls::Panel>()) {
      uint32_t at = 0;
      if (grid.Children().IndexOf(state.field, at)) grid.Children().RemoveAt(at);
    }
    if (const auto content = before.try_as<controls::ContentControl>()) content.Content(nullptr);
    if (const auto scroller = before.try_as<controls::ScrollViewer>()) scroller.Content(nullptr);
  }
  return state.field;
}

kit::FrameworkElement FilePageRow::MakePart(const urnet::FilePageRow& row, const FileRowState& state) {
  const FilePlace at{.index = index_};
  if (row.kind_id == urnet::FileRowLine) {
    controls::Border rule;
    rule.Style(kit::StyleOf(L"BotFileRuleStyle"));
    return rule;
  }
  if (row.kind_id == urnet::FileRowKept) return MakeKept(row.kept_id);
  if (row.kind_id == urnet::FileRowPicture) return MakePicture(row);
  if (row.kind_id == urnet::FileRowTable) return MakeTable(row, state);

  const FileRowLook look = FileRowLookOf(row);
  const kit::FrameworkElement words =
      state.field && state.fieldAt == at
          ? FieldOf(state)
          : MakeWords(row.text, MarksOf(row.marks), look.wordsStyleKey, look.size, look.bold, row.align_id, at, state);
  if (row.kind_id != urnet::FileRowCode && row.kind_id != urnet::FileRowSource) return words;

  // code doesn't wrap: it scrolls sideways alone
  controls::ScrollViewer scroller;
  scroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  scroller.HorizontalScrollMode(controls::ScrollMode::Auto);
  scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
  scroller.VerticalScrollMode(controls::ScrollMode::Disabled);
  scroller.FlowDirection(xaml::FlowDirection::LeftToRight);
  scroller.Content(words);
  if (row.kind_id == urnet::FileRowSource) return scroller;
  controls::Border ground;
  ground.Style(kit::StyleOf(L"KitCodeStyle"));
  controls::Grid both;
  both.Children().Append(scroller);
  if (!row.language.empty()) {
    const auto language = kit::MakeText(L"KitDetailTextStyle", NameText(row.language));
    language.HorizontalAlignment(xaml::HorizontalAlignment::Right);
    language.VerticalAlignment(xaml::VerticalAlignment::Top);
    language.IsHitTestVisible(false);
    both.Children().Append(language);
  }
  ground.Child(both);
  return ground;
}

kit::FrameworkElement FilePageRow::MakeWords(const std::string& text, const std::vector<urnet::FileMark>& marks,
                                             const wchar_t* styleKey, double size, bool bold, const std::string& alignId,
                                             FilePlace at, const FileRowState& state) {
  RichTextBlock words;
  words.Style(kit::StyleOf(styleKey));
  if (0 < size) words.FontSize(size);
  if (bold) words.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
  if (alignId == "center") words.TextAlignment(xaml::TextAlignment::Center);
  if (alignId == "right") words.TextAlignment(xaml::TextAlignment::Right);
  // over the rows the page selects; within a cell or a block of code where nobody writes, these
  const bool isRow = at.row < 0 && drawn_ && IsFileRowOfWords(drawn_->kind_id);
  words.IsTextSelectionEnabled(!state.editable && !isRow);
  if (isRow) words_ = words;

  const std::wstring whole(winrt::to_hstring(text));
  documents::Paragraph paragraph;
  for (const FileRun& run : FileRunsOf(whole.size(), marks)) {
    const std::wstring piece = whole.substr(run.start, run.end - run.start);
    const urnet::FileMark* target = run.target < 0 ? nullptr : &marks[static_cast<size_t>(run.target)];
    if (run.picture || (run.kept && piece == std::wstring(1, kFileObject))) {
      documents::InlineUIContainer place;
      if (run.picture) {
        controls::Image image;
        image.MaxHeight(240);
        image.MaxWidth(480);
        AutomationProperties::SetName(image, Loc("file_doc_row_picture"));
        if (target && acts_.picture) {
          acts_.picture(target->target, [weak = winrt::make_weak(image)](const FileImage& read) {
            if (const auto image = weak.get()) image.Source(read.whole);
          });
        }
        place.Child(image);
      } else {
        place.Child(MakeKept({}));
      }
      paragraph.Inlines().Append(place);
      continue;
    }
    documents::Run drawn;
    drawn.Text(kit::hstring{piece});
    if (isRow) {
      pieces_.push_back({drawn, static_cast<int64_t>(run.start), static_cast<int64_t>(run.end - run.start)});
    }
    if (run.bold) drawn.FontWeight(winrt::Microsoft::UI::Text::FontWeights::SemiBold());
    if (run.italic) drawn.FontStyle(winrt::Windows::UI::Text::FontStyle::Italic);
    if (run.code) drawn.FontFamily(xaml::Media::FontFamily(L"Consolas"));
    using winrt::Windows::UI::Text::TextDecorations;
    drawn.TextDecorations((run.underline ? TextDecorations::Underline : TextDecorations::None) |
                          (run.strike ? TextDecorations::Strikethrough : TextDecorations::None));
    if (run.kept) drawn.Foreground(colors::MakeBrush(colors::kTextMuted));
    if (!target) {
      paragraph.Inlines().Append(drawn);
      continue;
    }
    documents::Hyperlink link;
    link.Foreground(colors::MakeBrush(colors::kActionText));
    link.Inlines().Append(drawn);
    // it has no address of its own that a press would open: the app's sheet shows it first
    link.Click([follow = acts_.follow, address = target->target, followed = std::weak_ptr(followed_)](
                   const documents::Hyperlink&, const documents::HyperlinkClickEventArgs&) {
      if (const auto was = followed.lock()) *was = true;
      if (follow) follow(address);
    });
    paragraph.Inlines().Append(link);
  }
  words.Blocks().Append(paragraph);

  if (state.foundAt == at && 0 <= state.foundStart && state.foundStart < state.foundEnd) {
    documents::TextHighlighter found;
    found.Background(colors::MakeBrush(colors::kActionText));
    found.Foreground(colors::MakeBrush(colors::kBackground));
    found.Ranges().Append({static_cast<int32_t>(state.foundStart), static_cast<int32_t>(state.foundEnd - state.foundStart)});
    words.TextHighlighters().Append(found);
  }

  if (isRow && 0 <= state.markedStart && state.markedStart < state.markedEnd) {
    documents::TextHighlighter marked;
    const auto ground = colors::MakeBrush(colors::kActionText);
    ground.Opacity(0.3);
    marked.Background(ground);
    marked.Foreground(colors::MakeBrush(colors::kText));
    marked.Ranges().Append(
        {static_cast<int32_t>(state.markedStart), static_cast<int32_t>(state.markedEnd - state.markedStart)});
    words.TextHighlighters().Append(marked);
  }

  // an empty row is still one line to press
  controls::Grid place;
  place.Background(xaml::Media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));
  place.MinHeight(24);
  place.Children().Append(words);
  place.Tapped([weak = weak_from_this(), at, words = winrt::make_weak(words)](
                   const IInspectable&, const xaml::Input::TappedRoutedEventArgs& args) {
    const auto self = weak.lock();
    const auto text = words.get();
    if (!self || !text) return;
    args.Handled(true);
    const auto where = args.GetPosition(text);
    const bool extends = IsKeyDown(VirtualKey::Shift);
    // a link's own press comes in the same turn, before or behind this one
    text.DispatcherQueue().TryEnqueue([weak, at, where, extends] {
      const auto self = weak.lock();
      if (!self || std::exchange(*self->followed_, false) || self->index_ != at.index) return;
      if (self->acts_.pressed) self->acts_.pressed(at, where, extends);
    });
  });
  return place;
}

kit::FrameworkElement FilePageRow::MakeTable(const urnet::FilePageRow& row, const FileRowState& state) {
  controls::Grid grid;
  for (int64_t at = 0; at < row.column_count; ++at) {
    controls::ColumnDefinition width;
    width.Width(xaml::GridLengthHelper::Auto());
    grid.ColumnDefinitions().Append(width);
  }
  for (int64_t at = 0; at < row.row_count; ++at) {
    controls::RowDefinition height;
    height.Height(xaml::GridLengthHelper::Auto());
    grid.RowDefinitions().Append(height);
  }
  for (const urnet::FilePageCell& cell : row.cells ? *row.cells : urnet::FilePageCellList{}) {
    // another cell stands over it
    if (cell.column_count == 0) continue;
    const FilePlace at{index_, cell.row, cell.column};
    controls::Border frame;
    frame.Style(kit::StyleOf(L"BotFileCellStyle"));
    frame.Child(state.field && state.fieldAt == at
                    ? FieldOf(state)
                    : MakeWords(cell.text, MarksOf(cell.marks), L"BotFileRowTextStyle", 0, cell.row == 0, {}, at, state));
    controls::Grid::SetRow(frame, static_cast<int32_t>(cell.row));
    controls::Grid::SetColumn(frame, static_cast<int32_t>(cell.column));
    controls::Grid::SetColumnSpan(frame, static_cast<int32_t>(std::max<int64_t>(1, cell.column_count)));
    if (state.editable && acts_.menu) {
      controls::MenuFlyout menu;
      menu.Items().Append(controls::MenuFlyoutItem());
      menu.Opening([weak = weak_from_this(), at](const IInspectable& sender, const IInspectable&) {
        if (const auto self = weak.lock()) FillFileMenu(sender.as<controls::MenuFlyout>(), self->acts_.menu(at));
      });
      frame.ContextFlyout(menu);
    }
    grid.Children().Append(frame);
  }
  controls::Border table;
  table.Style(kit::StyleOf(L"BotFileTableStyle"));
  table.Child(grid);
  // wider than the page it scrolls sideways alone
  controls::ScrollViewer scroller;
  scroller.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  scroller.HorizontalScrollMode(controls::ScrollMode::Auto);
  scroller.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
  scroller.VerticalScrollMode(controls::ScrollMode::Disabled);
  scroller.Margin(xaml::ThicknessHelper::FromLengths(0, kit::kSpaceS, 0, kit::kSpaceS));
  scroller.Content(table);
  return scroller;
}

kit::FrameworkElement FilePageRow::MakePicture(const urnet::FilePageRow& row) {
  const kit::hstring words = NameText(row.words);
  controls::StackPanel lines;
  lines.Spacing(kit::kSpaceXs);
  if (row.picture_key.empty()) {
    // it isn't in the file, and nothing loads it: its words, and where it is
    lines.Children().Append(kit::MakeText(L"KitBodyTextStyle", words.empty() ? Loc("file_doc_row_picture") : words));
    if (!row.target.empty()) {
      controls::HyperlinkButton link;
      link.Content(kit::MakeText(L"KitActionTextStyle", PathText(row.target)));
      link.Padding(xaml::ThicknessHelper::FromUniformLength(0));
      link.Click([follow = acts_.follow, address = row.target](const IInspectable&, const xaml::RoutedEventArgs&) {
        if (follow) follow(address);
      });
      lines.Children().Append(link);
    }
    return lines;
  }
  controls::Image image;
  image.Stretch(xaml::Media::Stretch::Uniform);
  image.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  // a photo is never turned about, whatever side the page reads from
  image.FlowDirection(xaml::FlowDirection::LeftToRight);
  if (0 < row.width) image.MaxWidth(static_cast<double>(row.width));
  if (0 < row.height) image.MaxHeight(static_cast<double>(row.height));
  AutomationProperties::SetName(image, words.empty() ? Loc("file_doc_row_picture") : words);
  if (acts_.picture) {
    acts_.picture(row.picture_key, [weak = winrt::make_weak(image)](const FileImage& read) {
      if (const auto image = weak.get()) image.Source(read.whole);
    });
  }
  lines.Children().Append(image);
  if (!words.empty()) lines.Children().Append(kit::MakeText(L"KitDetailTextStyle", words));
  return lines;
}

kit::FrameworkElement FilePageRow::MakeKept(const std::string& id) const {
  return kit::MakeChip(Loc(FileKeptKey(id)), kit::Tone::Neutral);
}

}  // namespace urnw::sidecar::bot
