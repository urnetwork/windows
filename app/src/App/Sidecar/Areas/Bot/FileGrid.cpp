// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/FileGrid.h"

#include <algorithm>
#include <limits>
#include <utility>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Text.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Text.h>

#include "Sidecar/Areas/Bot/BotParts.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::Foundation::Point;
using winrt::Windows::Foundation::Rect;
using winrt::Windows::System::VirtualKey;
using xaml::Automation::AutomationProperties;

namespace {

constexpr double kRowHeight = 28;
constexpr double kNumbersWidth = 48;
constexpr double kCellSide = kit::kSpaceS;
constexpr double kLineName = 56;
// drawn past what is in sight, so that a small step moves and draws nothing
constexpr int64_t kMoreRows = 12;
constexpr int64_t kMoreColumns = 4;

constexpr wchar_t kAddGlyph[] = L"\xE710";

// The next element of a kind in `canvas`, one that was there or a new one.
template <class Element, class Make>
Element NextOf(const controls::Canvas& canvas, uint32_t& at, Make make) {
  const auto children = canvas.Children();
  if (at == children.Size()) children.Append(make());
  return children.GetAt(at++).template as<Element>();
}
void DropAfter(const controls::Canvas& canvas, uint32_t count) {
  while (count < canvas.Children().Size()) canvas.Children().RemoveAtEnd();
}
void PlaceAt(const kit::FrameworkElement& element, double left, double top, double width, double height) {
  controls::Canvas::SetLeft(element, left);
  controls::Canvas::SetTop(element, top);
  element.Width(std::max(0.0, width));
  element.Height(std::max(0.0, height));
}

double LetterWidth() {
  const auto digits = kit::MakeText(L"BotGridTextStyle", L"0000000000");
  digits.Measure({std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity()});
  return digits.DesiredSize().Width / 10;
}

}  // namespace

std::shared_ptr<FileGrid> FileGrid::Make(FileHost host) {
  LoadLook();
  const std::shared_ptr<FileGrid> made(new FileGrid(std::move(host)));
  made->Build();
  return made;
}

void FileGrid::Build() {
  letter_ = LetterWidth();
  scale_ = kit::TextScale();
  for (int at = 0; at < 6; ++at) {
    controls::RowDefinition height;
    if (at != 3) height.Height(xaml::GridLengthHelper::Auto());
    root_.RowDefinitions().Append(height);
  }
  BuildLine();
  BuildView();
  sheets_ = std::make_unique<FileTools>(Loc("file_doc_sheet_name"));
  const auto foot = sheets_->root();
  foot.Margin(xaml::ThicknessHelper::FromLengths(0, kit::kSpaceS, 0, 0));
  controls::Grid::SetRow(foot, 4);
  root_.Children().Append(foot);
  kept_ = kit::MakeText(L"KitDetailTextStyle");
  kept_.Margin(xaml::ThicknessHelper::FromLengths(0, kit::kSpaceS, 0, 0));
  controls::Grid::SetRow(kept_, 5);
  root_.Children().Append(kept_);
}

void FileGrid::BuildLine() {
  controls::Grid line;
  line.ColumnSpacing(kit::kSpaceS);
  controls::ColumnDefinition name;
  name.Width(xaml::GridLengthHelper::FromPixels(kLineName * std::max(1.0, scale_)));
  line.ColumnDefinitions().Append(name);
  line.ColumnDefinitions().Append(controls::ColumnDefinition());
  name_ = kit::MakeText(L"KitBodyTextStyle");
  name_.VerticalAlignment(xaml::VerticalAlignment::Center);
  // the field beside it says the cell's name itself
  AutomationProperties::SetAccessibilityView(name_, xaml::Automation::Peers::AccessibilityView::Raw);
  line.Children().Append(name_);
  line_ = TextBox();
  BuildBox(line_, false);
  // the text stands in the middle of the frame, as in the kit's fields
  line_.Padding(xaml::ThicknessHelper::FromLengths(0, kit::kFieldInset, 0, kit::kFieldInset));
  Border frame;
  frame.Style(kit::StyleOf(L"KitFieldFrameStyle"));
  frame.Child(line_);
  controls::Grid::SetColumn(frame, 1);
  line.Children().Append(frame);
  root_.Children().Append(line);

  result_ = kit::MakeText(L"KitDetailTextStyle");
  // a result of the file's, in its own order
  result_.FlowDirection(xaml::FlowDirection::LeftToRight);
  result_.TextWrapping(xaml::TextWrapping::NoWrap);
  result_.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
  result_.Margin(xaml::ThicknessHelper::FromLengths(kLineName * std::max(1.0, scale_) + kit::kSpaceS, kit::kSpaceXs, 0, 0));
  controls::Grid::SetRow(result_, 1);
  root_.Children().Append(result_);
  old_ = kit::MakeText(L"KitDetailTextStyle", Loc("file_doc_old_results"));
  old_.Margin(xaml::ThicknessHelper::FromLengths(0, kit::kSpaceXs, 0, 0));
  controls::Grid::SetRow(old_, 2);
  root_.Children().Append(old_);
}

void FileGrid::BuildBox(const TextBox& box, bool inCell) {
  box.Style(kit::StyleOf(L"BotGridBoxStyle"));
  const std::weak_ptr<FileGrid> weak = weak_from_this();
  box.TextChanged([weak](const IInspectable& sender, const controls::TextChangedEventArgs&) {
    if (const auto self = weak.lock()) self->Typed(sender.as<TextBox>());
  });
  box.PreviewKeyDown([weak, inCell](const IInspectable&, const xaml::Input::KeyRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (self && self->PressedKey(args.Key(), inCell)) args.Handled(true);
  });
  if (!inCell) return;
  box.Paste([weak](const IInspectable&, const controls::TextControlPasteEventArgs& args) {
    const auto self = weak.lock();
    // into a text that is being written it goes as any text does
    if (!self || self->writing_) return;
    args.Handled(true);
    self->PasteCopied();
  });
}

void FileGrid::BuildView() {
  view_.Margin(xaml::ThicknessHelper::FromLengths(0, kit::kSpaceS, 0, 0));
  // a sheet lies from the left in every language
  view_.FlowDirection(xaml::FlowDirection::LeftToRight);
  const std::weak_ptr<FileGrid> weak = weak_from_this();
  for (Pane* pane : {&body_, &top_, &left_, &corner_, &names_, &frozenNames_, &numbers_, &frozenNumbers_}) {
    for (const Canvas& layer : {pane->lines, pane->grounds, pane->texts}) pane->moved.Children().Append(layer);
    pane->moved.RenderTransform(pane->move);
    pane->root.Children().Append(pane->moved);
    pane->root.Clip(pane->clip);
    pane->root.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    pane->root.VerticalAlignment(xaml::VerticalAlignment::Top);
    view_.Children().Append(pane->root);
  }
  // the numbers and the names say where a cell is, and each cell says that itself
  for (Pane* pane : {&names_, &frozenNames_, &numbers_, &frozenNumbers_}) {
    AutomationProperties::SetAccessibilityView(pane->root, xaml::Automation::Peers::AccessibilityView::Raw);
  }
  edge_.Style(kit::StyleOf(L"BotGridHeadStyle"));
  edge_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  edge_.VerticalAlignment(xaml::VerticalAlignment::Top);
  view_.Children().Append(edge_);

  size_.Background(xaml::Media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));
  size_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  size_.VerticalAlignment(xaml::VerticalAlignment::Top);
  scroller_.Content(size_);
  scroller_.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  scroller_.HorizontalScrollMode(controls::ScrollMode::Auto);
  scroller_.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  scroller_.IsTabStop(false);
  scroller_.ViewChanging([weak](const IInspectable&, const controls::ScrollViewerViewChangingEventArgs&) {
    if (const auto self = weak.lock()) self->Lay();
  });
  scroller_.ViewChanged([weak](const IInspectable&, const controls::ScrollViewerViewChangedEventArgs&) {
    if (const auto self = weak.lock()) self->Lay();
  });
  view_.Children().Append(scroller_);

  range_.Style(kit::StyleOf(L"BotGridRangeStyle"));
  chosen_.Style(kit::StyleOf(L"BotGridChosenStyle"));
  chosen_.IsHitTestVisible(false);
  boxGround_.Style(kit::StyleOf(L"BotGridGroundStyle"));
  box_ = TextBox();
  BuildBox(box_, true);
  box_.Padding(xaml::ThicknessHelper::FromLengths(kCellSide, 0, kCellSide, 0));
  boxGround_.Child(box_);
  over_.Children().Append(range_);
  over_.Children().Append(boxGround_);
  over_.Children().Append(chosen_);
  over_.Clip(overClip_);
  view_.Children().Append(over_);
  controls::Grid::SetRow(view_, 3);
  root_.Children().Append(view_);

  view_.SizeChanged([weak](const IInspectable&, const xaml::SizeChangedEventArgs&) {
    const auto self = weak.lock();
    if (!self) return;
    self->Measure();
    self->ReadSoon();
  });

  // the mouse and the pen choose at once and drag; a finger scrolls, and chooses with a tap
  size_.PointerPressed([weak](const IInspectable& sender, const xaml::Input::PointerRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self || args.Pointer().PointerDeviceType() == winrt::Microsoft::UI::Input::PointerDeviceType::Touch) return;
    const auto point = args.GetCurrentPoint(self->view_);
    if (!point.Properties().IsLeftButtonPressed()) return;
    args.Handled(true);
    self->Pressed(self->At(point.Position()), IsKeyDown(VirtualKey::Shift));
    self->dragging_ = sender.as<xaml::UIElement>().CapturePointer(args.Pointer());
  });
  size_.PointerMoved([weak](const IInspectable&, const xaml::Input::PointerRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self || !self->dragging_) return;
    const Hit hit = self->At(args.GetCurrentPoint(self->view_).Position());
    if (hit.on == Hit::On::Cell) self->Extend(hit.row, hit.column);
  });
  const auto released = [weak](const IInspectable&, const xaml::Input::PointerRoutedEventArgs&) {
    if (const auto self = weak.lock()) self->dragging_ = false;
  };
  size_.PointerReleased(released);
  size_.PointerCaptureLost(released);
  size_.Tapped([weak](const IInspectable&, const xaml::Input::TappedRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self || args.PointerDeviceType() != winrt::Microsoft::UI::Input::PointerDeviceType::Touch) return;
    self->Pressed(self->At(args.GetPosition(self->view_)), false);
  });
  size_.DoubleTapped([weak](const IInspectable&, const xaml::Input::DoubleTappedRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self || self->At(args.GetPosition(self->view_)).on != Hit::On::Cell) return;
    self->Write(std::nullopt);
  });
  size_.RightTapped([weak](const IInspectable&, const xaml::Input::RightTappedRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self) return;
    args.Handled(true);
    const Point place = args.GetPosition(self->view_);
    const Hit hit = self->At(place);
    if (hit.on == Hit::On::Corner) return;
    // a second click on what is selected keeps it
    if (!self->Selected().Has(hit.row, hit.column)) self->Pressed(hit, false);
    controls::MenuFlyout menu;
    FillFileMenu(menu, self->MenuOf(hit));
    if (menu.Items().Size() != 0) menu.ShowAt(self->view_, place);
  });
}

// ---- reading -------------------------------------------------------------------

void FileGrid::Show(const urnet::FileDocument& document, bool editable) {
  editable_ = editable;
  if (!document.grid) return;
  const bool another = revision_ != -1 && grid_.sheet_id != document.grid->sheet_id;
  const bool moved = revision_ == -1 || another || grid_.row != document.grid->row || grid_.column != document.grid->column;
  grid_ = *document.grid;
  if (another) {
    cells_.clear();
    heldRows_ = heldColumns_ = {};
    rows_.Forget();
    writing_ = false;
    scroller_.ChangeView(0.0, 0.0, nullptr, true);
  }
  if (moved) other_.reset();
  Measure();
  DrawLine();
  DrawSheets();
  SetWords(kept_, FileKeptLine(ValuesOf(document.kept_ids)));
  if (moved && 0 < grid_.row_count) BringIntoView(grid_.row, grid_.column);
  if (std::exchange(revision_, document.revision) != document.revision || another) ReadSoon();
  if (document.found && document.found->revision != std::exchange(foundRevision_, document.found->revision) &&
      0 <= document.found->row && 0 <= document.found->column) {
    BringIntoView(document.found->row, document.found->column);
  }
}

void FileGrid::ReadSoon() {
  if (std::exchange(asked_, true)) return;
  root_.DispatcherQueue().TryEnqueue([weak = weak_from_this()] {
    const auto self = weak.lock();
    if (!self) return;
    self->asked_ = false;
    self->ReadCells();
  });
}

void FileGrid::ReadCells() {
  const double width = view_.ActualWidth();
  const double height = view_.ActualHeight();
  if (width <= 0 || height <= 0 || revision_ == -1) return;
  if (host_.sample) {
    Take({.grid = grid_, .rows = {0, grid_.row_count}, .columns = {0, grid_.column_count}, .cells = host_.sample->cells});
    return;
  }
  if (reading_) {
    again_ = true;
    return;
  }
  reading_ = true;
  // what is in sight and a screen around it, and the rows and columns that always are
  const FileGridSpan rows = rows_.InSight(scroller_.VerticalOffset() - height, 3 * height);
  const FileGridSpan columns = columns_.InSight(scroller_.HorizontalOffset() - width, 3 * width);
  const int64_t frozenRows = std::min(grid_.frozen_row_count, rows.from);
  const int64_t frozenColumns = std::min(grid_.frozen_column_count, columns.from);
  host_.file->Ask<Read>(
      [rows, columns, frozenRows, frozenColumns](const FileCaller& file) {
        Read read{.rows = rows, .columns = columns};
        if (const auto view = file.getView(); view && view->document) read.grid = view->document->grid;
        const auto add = [&](FileGridSpan down, FileGridSpan across) {
          if (down.until <= down.from || across.until <= across.from) return;
          auto cells = file.getGridRows(down.from, down.until - down.from, across.from, across.until - across.from);
          if (!cells) return;
          read.cells.insert(read.cells.end(), std::make_move_iterator(cells->begin()), std::make_move_iterator(cells->end()));
        };
        add(rows, columns);
        add({0, frozenRows}, columns);
        add(rows, {0, frozenColumns});
        add({0, frozenRows}, {0, frozenColumns});
        return read;
      },
      [weak = weak_from_this()](const Read* read, bool latest) {
        const auto self = weak.lock();
        if (!self) return;
        self->reading_ = false;
        if (read && latest) self->Take(*read);
        if (std::exchange(self->again_, false) || !latest) self->ReadSoon();
      });
}

void FileGrid::Take(Read read) {
  if (!read.grid || read.grid->sheet_id != grid_.sheet_id) return;
  const bool moved = grid_.row != read.grid->row || grid_.column != read.grid->column;
  grid_ = *read.grid;
  cells_.clear();
  std::vector<int64_t> hidden;
  for (urnet::FileGridRow& row : read.cells) {
    auto& held = cells_[row.row];
    if (row.is_hidden && read.rows.from <= row.row && !held.is_hidden) hidden.push_back(row.row);
    held.row = row.row;
    held.is_hidden = row.is_hidden;
    if (!row.cells) continue;
    if (!held.cells) held.cells.emplace();
    held.cells->insert(held.cells->end(), row.cells->begin(), row.cells->end());
  }
  std::ranges::sort(hidden);
  rows_.Hide(read.rows.from, read.rows.until, hidden);
  heldRows_ = read.rows;
  heldColumns_ = read.columns;
  // all is drawn again
  for (Pane* pane : {&body_, &top_, &left_, &corner_, &names_, &frozenNames_, &numbers_, &frozenNumbers_}) {
    pane->rows = pane->columns = {};
  }
  Measure();
  DrawLine();
  if (moved) {
    other_.reset();
    BringIntoView(grid_.row, grid_.column);
  }
}

// ---- where things are ----------------------------------------------------------

void FileGrid::Measure() {
  const double width = view_.ActualWidth();
  std::vector<double> widths;
  for (const urnet::FileColumn& column : ValuesOf(grid_.columns)) {
    widths.push_back(column.is_hidden ? 0 : FileColumnWidth(column.width, letter_, width));
  }
  // one that says nothing of itself is as wide as most
  while (static_cast<int64_t>(widths.size()) < grid_.column_count) widths.push_back(FileColumnWidth(10, letter_, width));
  widths.resize(static_cast<size_t>(std::max<int64_t>(0, grid_.column_count)));
  columns_.Take(widths);
  rows_.Take(grid_.row_count, kRowHeight * std::max(1.0, scale_));
  size_.Width(kNumbersWidth * std::max(1.0, scale_) + columns_.total());
  size_.Height(rows_.height() + rows_.total());
  laid_ = false;
  Lay();
}

// Those that stay in sight do so while they leave half of the view to the others.
double FileGrid::FrozenWidth() const {
  const double width = columns_.Start(grid_.frozen_column_count);
  return kNumbersWidth * std::max(1.0, scale_) + width <= view_.ActualWidth() / 2 ? width : 0;
}
double FileGrid::FrozenHeight() const {
  const double height = rows_.Start(std::min(grid_.frozen_row_count, grid_.row_count));
  return rows_.height() + height <= view_.ActualHeight() / 2 ? height : 0;
}

void FileGrid::Lay() {
  const double width = view_.ActualWidth();
  const double height = view_.ActualHeight();
  if (width <= 0 || height <= 0) return;
  const double head = rows_.height();
  const double side = kNumbersWidth * std::max(1.0, scale_);
  const double frozenWidth = FrozenWidth();
  const double frozenHeight = FrozenHeight();
  const double x = scroller_.HorizontalOffset();
  const double y = scroller_.VerticalOffset();
  const int64_t firstRow = 0 < frozenHeight ? grid_.frozen_row_count : 0;
  const int64_t firstColumn = 0 < frozenWidth ? grid_.frozen_column_count : 0;

  const auto lay = [](Pane& pane, Rect place, double moveX, double moveY) {
    pane.root.Margin(xaml::ThicknessHelper::FromLengths(place.X, place.Y, 0, 0));
    pane.root.Width(std::max(0.0f, place.Width));
    pane.root.Height(std::max(0.0f, place.Height));
    pane.clip.Rect({0, 0, std::max(0.0f, place.Width), std::max(0.0f, place.Height)});
    pane.move.X(moveX);
    pane.move.Y(moveY);
  };
  const auto rect = [](double left, double top, double right, double bottom) {
    return Rect{static_cast<float>(left), static_cast<float>(top), static_cast<float>(std::max(0.0, right - left)),
                static_cast<float>(std::max(0.0, bottom - top))};
  };
  const double left = side + frozenWidth;
  const double top = head + frozenHeight;
  // each pane shows a sheet's part at the place it has there: moved by where the pane begins
  lay(body_, rect(left, top, width, height), -x - frozenWidth, -y - frozenHeight);
  lay(top_, rect(left, head, width, top), -x - frozenWidth, 0);
  lay(left_, rect(side, top, left, height), 0, -y - frozenHeight);
  lay(corner_, rect(side, head, left, top), 0, 0);
  lay(names_, rect(left, 0, width, head), -x - frozenWidth, 0);
  lay(frozenNames_, rect(side, 0, left, head), 0, 0);
  lay(numbers_, rect(0, top, side, height), 0, -y - frozenHeight);
  lay(frozenNumbers_, rect(0, head, side, top), 0, 0);
  edge_.Width(side);
  edge_.Height(head);
  overClip_.Rect(rect(side, head, width, height));

  const FileGridSpan rows = rows_.InSight(y + frozenHeight, height - top);
  const FileGridSpan columns = columns_.InSight(x + frozenWidth, width - left);
  // not `small`: Windows' own rpcndr.h makes that word `char`
  const auto within = [](FileGridSpan inner, FileGridSpan outer) {
    return outer.from <= inner.from && inner.until <= outer.until && outer.from < outer.until;
  };
  if (!laid_ || !within(rows, body_.rows) || !within(columns, body_.columns)) {
    laid_ = true;
    const FileGridSpan moreRows{std::max(firstRow, rows.from - kMoreRows), std::min(grid_.row_count, rows.until + kMoreRows)};
    const FileGridSpan moreColumns{std::max(firstColumn, columns.from - kMoreColumns),
                                   std::min(grid_.column_count, columns.until + kMoreColumns)};
    Fill(body_, moreRows, moreColumns);
    Fill(top_, {0, firstRow}, moreColumns);
    Fill(left_, moreRows, {0, firstColumn});
    Fill(corner_, {0, firstRow}, {0, firstColumn});
    FillNames(names_, moreColumns);
    FillNames(frozenNames_, {0, firstColumn});
    FillNumbers(numbers_, moreRows);
    FillNumbers(frozenNumbers_, {0, firstRow});
  }
  // more is read before what is held ends
  if (revision_ != -1 && (!within(rows, heldRows_) || !within(columns, heldColumns_))) ReadSoon();
  DrawChosen();
}

void FileGrid::Fill(Pane& pane, FileGridSpan rows, FileGridSpan columns) {
  pane.rows = rows;
  pane.columns = columns;
  uint32_t lines = 0;
  uint32_t grounds = 0;
  uint32_t texts = 0;
  const auto line = [&](double left, double top, double width, double height) {
    PlaceAt(NextOf<Border>(pane.lines, lines,
                           [] {
                             Border made;
                             made.Style(kit::StyleOf(L"BotGridLineStyle"));
                             return made;
                           }),
            left, top, width, height);
  };
  if (rows.from < rows.until && columns.from < columns.until) {
    const double left = columns_.Start(columns.from);
    const double top = rows_.Start(rows.from);
    const double right = columns_.Start(columns.until);
    const double bottom = rows_.Start(rows.until);
    for (int64_t row = rows.from; row < rows.until; ++row) {
      if (!rows_.IsHidden(row)) line(left, rows_.Start(row + 1) - 1, right - left, 1);
    }
    for (int64_t column = columns.from; column < columns.until; ++column) {
      if (0 < columns_.Width(column)) line(columns_.Start(column + 1) - 1, top, 1, bottom - top);
    }
  }
  for (auto held = cells_.lower_bound(rows.from); held != cells_.end() && held->first < rows.until; ++held) {
    if (held->second.is_hidden) continue;
    for (const urnet::FileGridCell& cell : ValuesOf(held->second.cells)) {
      // another one stands over it
      if (cell.column < columns.from || columns.until <= cell.column || cell.column_count == 0) continue;
      const double left = columns_.Start(cell.column);
      const double top = rows_.Start(held->first);
      const double width = columns_.Width(cell.column, cell.column_count);
      const double height = rows_.Height(held->first, std::max<int64_t>(1, cell.row_count));
      if (width <= 0) continue;
      if (1 < cell.column_count || 1 < cell.row_count) {
        // no line goes through a cell that stands over others
        PlaceAt(NextOf<Border>(pane.grounds, grounds,
                               [] {
                                 Border made;
                                 made.Style(kit::StyleOf(L"BotGridGroundStyle"));
                                 return made;
                               }),
                left, top, width - 1, height - 1);
      }
      const auto text = NextOf<TextBlock>(pane.texts, texts, [] { return TextBlock(); });
      text.Style(kit::StyleOf(cell.is_error ? L"BotGridErrorTextStyle"
                              : cell.is_old ? L"BotGridOldTextStyle"
                                            : L"BotGridTextStyle"));
      text.FontWeight(cell.is_bold ? winrt::Microsoft::UI::Text::FontWeights::SemiBold()
                                   : winrt::Microsoft::UI::Text::FontWeights::Normal());
      text.FontStyle(cell.is_italic ? winrt::Windows::UI::Text::FontStyle::Italic
                                    : winrt::Windows::UI::Text::FontStyle::Normal);
      text.TextAlignment(cell.align_id == "right"    ? xaml::TextAlignment::Right
                         : cell.align_id == "center" ? xaml::TextAlignment::Center
                                                     : xaml::TextAlignment::Left);
      // as the file wrote it: a number's form is its own. An older result has a dot
      const std::wstring shown = (cell.is_old ? L"\u2022 " : L"") + std::wstring(winrt::to_hstring(cell.text));
      if (text.Text() != shown) text.Text(kit::hstring{shown});
      AutomationProperties::SetName(text, FactsLine({NameOf(held->first, cell.column), NameText(cell.text)}));
      const double inset = std::max(0.0, (rows_.height() - 20 * std::max(1.0, scale_)) / 2);
      PlaceAt(text, left + kCellSide, top + inset, width - 2 * kCellSide, height - inset);
    }
  }
  DropAfter(pane.lines, lines);
  DropAfter(pane.grounds, grounds);
  DropAfter(pane.texts, texts);
}

namespace {

void DrawHead(const controls::Canvas& grounds, const controls::Canvas& texts, uint32_t& at, const kit::hstring& name,
              Rect place, bool chosen, double scale) {
  uint32_t ground = at;
  const auto back = NextOf<controls::Border>(grounds, ground, [] { return controls::Border(); });
  back.Style(kit::StyleOf(L"BotGridHeadStyle"));
  PlaceAt(back, place.X, place.Y, place.Width - 1, place.Height - 1);
  const auto text = NextOf<controls::TextBlock>(texts, at, [] { return kit::MakeText(L"BotGridNameStyle"); });
  kit::SetText(text, name);
  text.FontWeight(chosen ? winrt::Microsoft::UI::Text::FontWeights::Bold() : winrt::Microsoft::UI::Text::FontWeights::Normal());
  const double inset = std::max(0.0, (place.Height - 18 * scale) / 2);
  PlaceAt(text, place.X, place.Y + inset, place.Width, place.Height - inset);
}

}  // namespace

void FileGrid::FillNames(Pane& pane, FileGridSpan columns) {
  pane.columns = columns;
  uint32_t at = 0;
  const FileCells selected = Selected();
  for (int64_t column = columns.from; column < columns.until; ++column) {
    const double width = columns_.Width(column);
    if (width <= 0) continue;
    const auto& all = ValuesOf(grid_.columns);
    DrawHead(pane.grounds, pane.texts, at,
             static_cast<size_t>(column) < all.size() ? winrt::to_hstring(all[static_cast<size_t>(column)].name) : kit::hstring{},
             {static_cast<float>(columns_.Start(column)), 0, static_cast<float>(width), static_cast<float>(rows_.height())},
             selected.column <= column && column < selected.column + selected.columns, std::max(1.0, scale_));
  }
  DropAfter(pane.grounds, at);
  DropAfter(pane.texts, at);
}

void FileGrid::FillNumbers(Pane& pane, FileGridSpan rows) {
  pane.rows = rows;
  uint32_t at = 0;
  const FileCells selected = Selected();
  for (int64_t row = rows.from; row < rows.until; ++row) {
    if (rows_.IsHidden(row)) continue;
    // a row's name, as its formulas write it
    DrawHead(pane.grounds, pane.texts, at, winrt::to_hstring(row + 1),
             {0, static_cast<float>(rows_.Start(row)), static_cast<float>(kNumbersWidth * std::max(1.0, scale_)),
              static_cast<float>(rows_.height())},
             selected.row <= row && row < selected.row + selected.rows, std::max(1.0, scale_));
  }
  DropAfter(pane.grounds, at);
  DropAfter(pane.texts, at);
}

const urnet::FileGridCell* FileGrid::CellAt(int64_t row, int64_t column) const {
  const auto held = cells_.find(row);
  if (held == cells_.end()) return nullptr;
  const auto& cells = ValuesOf(held->second.cells);
  const auto cell = std::ranges::find(cells, column, &urnet::FileGridCell::column);
  return cell == cells.end() ? nullptr : &*cell;
}

kit::hstring FileGrid::NameOf(int64_t row, int64_t column) const {
  const auto& all = ValuesOf(grid_.columns);
  if (column < 0 || static_cast<int64_t>(all.size()) <= column) return winrt::to_hstring(row + 1);
  return winrt::to_hstring(all[static_cast<size_t>(column)].name + std::to_string(row + 1));
}

void FileGrid::BringIntoView(int64_t row, int64_t column) {
  const double width = view_.ActualWidth();
  const double height = view_.ActualHeight();
  if (width <= 0 || height <= 0) return;
  const double side = kNumbersWidth * std::max(1.0, scale_);
  const auto needed = [](double start, double size, double offset, double frozen, double room) {
    if (start < frozen) return offset;  // it always is in sight
    if (start < offset + frozen) return start - frozen;
    if (offset + room < start + size) return std::min(start - frozen, start + size - room);
    return offset;
  };
  const double x = needed(columns_.Start(column), columns_.Width(column), scroller_.HorizontalOffset(), FrozenWidth(), width - side);
  const double y = needed(rows_.Start(row), rows_.height(), scroller_.VerticalOffset(), FrozenHeight(), height - rows_.height());
  if (x != scroller_.HorizontalOffset() || y != scroller_.VerticalOffset()) scroller_.ChangeView(x, y, nullptr, true);
}

FileGrid::Hit FileGrid::At(Point place) const {
  const double side = kNumbersWidth * std::max(1.0, scale_);
  const double x = place.X - side;
  const double y = place.Y - rows_.height();
  Hit hit;
  hit.column = columns_.At(x < FrozenWidth() ? x : x + scroller_.HorizontalOffset());
  hit.row = rows_.At(y < FrozenHeight() ? y : y + scroller_.VerticalOffset());
  if (x < 0 && y < 0) {
    hit.on = Hit::On::Corner;
  } else if (y < 0) {
    hit.on = Hit::On::Name;
  } else if (x < 0) {
    hit.on = Hit::On::Number;
  }
  return hit;
}

// ---- the chosen cell -----------------------------------------------------------

FileCells FileGrid::Selected() const {
  return other_ ? FileCellsOf(grid_.row, grid_.column, other_->first, other_->second)
                : FileCells{grid_.row, grid_.column, 1, 1};
}

void FileGrid::PlaceOver(const kit::FrameworkElement& element, const FileCells& cells) {
  const double side = kNumbersWidth * std::max(1.0, scale_);
  const auto left = [&](int64_t column) {
    const double at = columns_.Start(column);
    return side + (at < FrozenWidth() ? at : at - scroller_.HorizontalOffset());
  };
  const auto top = [&](int64_t row) {
    const double at = rows_.Start(row);
    return rows_.height() + (at < FrozenHeight() ? at : at - scroller_.VerticalOffset());
  };
  PlaceAt(element, left(cells.column) - 1, top(cells.row) - 1, columns_.Width(cells.column, cells.columns) + 1,
          rows_.Height(cells.row, cells.rows) + 1);
}

void FileGrid::DrawChosen() {
  const bool any = 0 < grid_.row_count && 0 < grid_.column_count;
  SetShown(chosen_, any);
  SetShown(boxGround_, any);
  SetShown(range_, any && other_.has_value());
  if (!any) return;
  FileCells cell{grid_.row, grid_.column, 1, 1};
  if (const auto* held = CellAt(grid_.row, grid_.column)) {
    cell.rows = std::max<int64_t>(1, held->row_count);
    cell.columns = std::max<int64_t>(1, held->column_count);
  }
  PlaceOver(chosen_, cell);
  PlaceOver(boxGround_, cell);
  if (other_) PlaceOver(range_, Selected());
  // the box has the keyboard while nothing is written, and is seen once something is
  boxGround_.Opacity(writing_ ? 1 : 0);
  boxGround_.IsHitTestVisible(writing_);
}

void FileGrid::DrawLine() {
  kit::SetText(name_, winrt::to_hstring(grid_.cell));
  if (!writing_) {
    filling_ = true;
    const kit::hstring input = winrt::to_hstring(grid_.input);
    if (line_.Text() != input) line_.Text(input);
    if (!box_.Text().empty()) box_.Text({});
    filling_ = false;
  }
  line_.IsReadOnly(!editable_);
  box_.IsReadOnly(!editable_);
  const kit::hstring name = Say("file_doc_cell", std::wstring(winrt::to_hstring(grid_.cell)));
  const auto* held = CellAt(grid_.row, grid_.column);
  const kit::hstring spoken = FactsLine({name, held ? NameText(held->text) : kit::hstring{}});
  AutomationProperties::SetName(line_, name);
  if (AutomationProperties::GetName(box_) != spoken) {
    AutomationProperties::SetName(box_, spoken);
    // the keyboard stays in the same box, so the next cell is said
    if (box_.FocusState() != xaml::FocusState::Unfocused) {
      if (const auto peer = xaml::Automation::Peers::FrameworkElementAutomationPeer::FromElement(box_)) {
        peer.RaiseNotificationEvent(xaml::Automation::Peers::AutomationNotificationKind::Other,
                                    xaml::Automation::Peers::AutomationNotificationProcessing::MostRecent, spoken, L"cell");
      }
    }
  }
  SetWords(result_, grid_.result.empty() ? kit::hstring{} : kit::hstring{L"= " + std::wstring(winrt::to_hstring(grid_.result))});
  SetShown(old_, 0 < grid_.old_count);
}

void FileGrid::DrawSheets() {
  const std::weak_ptr<FileGrid> weak = weak_from_this();
  std::vector<FileTool> tools;
  const auto& sheets = ValuesOf(grid_.sheets);
  for (const urnet::FileSheet& sheet : sheets) {
    FileTool tool{.key = "sheet-" + std::to_string(sheet.id),
                  .name = NameText(sheet.name),
                  .on = sheet.id == grid_.sheet_id,
                  .run = [weak, id = sheet.id] {
                    const auto self = weak.lock();
                    if (!self) return;
                    self->Flush();
                    // to look at another one is no change, also where nothing can be changed
                    self->host_.file->Act([id](const FileCaller& file) { file.chooseSheet(id); });
                  }};
    if (editable_ && grid_.can_change_sheets) {
      tool.more.push_back({.label = Loc("file_doc_sheet_rename"), .run = [weak, sheet] {
                             if (const auto self = weak.lock()) self->AskSheetName(sheet.id, sheet.name);
                           }});
      tool.more.push_back(
          {.label = Loc("file_doc_sheet_remove"),
           .run =
               [weak, sheet] {
                 const auto self = weak.lock();
                 if (!self) return;
                 self->host_.ask({.title = Say("file_doc_sheet_remove_title", InSentence(sheet.name)),
                                  .text = Loc("file_doc_sheet_remove_body"),
                                  .action = {.label = Loc("file_doc_sheet_remove"),
                                             .run =
                                                 [weak, id = sheet.id] {
                                                   const auto self = weak.lock();
                                                   if (self) self->Do([id](const FileCaller& file) { file.removeSheet(id); });
                                                 },
                                             .danger = true}});
               },
           .danger = true,
           .enabled = 1 < sheets.size()});
    }
    tools.push_back(std::move(tool));
  }
  if (editable_ && grid_.can_change_sheets) {
    tools.push_back({.key = "add", .name = Loc("file_doc_sheet_add"), .glyph = kAddGlyph, .run = [weak] {
                       if (const auto self = weak.lock()) self->AskSheetName(std::nullopt, "");
                     }});
  }
  SetShown(sheets_->root(), !tools.empty());
  sheets_->Show(std::move(tools));
}

// ---- what the person does ------------------------------------------------------

void FileGrid::Do(std::function<void(const FileCaller&)> action) {
  if (!editable_) return;
  host_.file->Act(std::move(action));
  ReadSoon();
}

void FileGrid::Choose(int64_t row, int64_t column) {
  leaves_ = false;
  if (writing_) Commit("");
  other_.reset();
  // where only looking is allowed a cell can still be chosen, to see all of it
  host_.file->Act([row, column](const FileCaller& file) { file.chooseCell(row, column); });
  // its frame at once; the file says whether another cell stands there
  grid_.row = row;
  grid_.column = column;
  ReadSoon();
  DrawChosen();
}

void FileGrid::Extend(int64_t row, int64_t column) {
  if (writing_ || (row == grid_.row && column == grid_.column && !other_)) return;
  const std::pair to{std::clamp<int64_t>(row, 0, std::max<int64_t>(0, grid_.row_count - 1)),
                     std::clamp<int64_t>(column, 0, std::max<int64_t>(0, grid_.column_count - 1))};
  if (other_ == to) return;
  other_ = to;
  laid_ = false;
  Lay();
}

void FileGrid::Pressed(const Hit& hit, bool extends) {
  if (hit.on == Hit::On::Corner) return;
  const bool onLine = line_.FocusState() != xaml::FocusState::Unfocused;
  if (hit.on == Hit::On::Cell && extends) {
    Extend(hit.row, hit.column);
  } else if (hit.on == Hit::On::Cell) {
    Choose(hit.row, hit.column);
  } else {
    // the whole row or column, as far as the sheet goes
    const bool isRow = hit.on == Hit::On::Number;
    Choose(isRow ? hit.row : 0, isRow ? 0 : hit.column);
    Extend(isRow ? hit.row : grid_.row_count - 1, isRow ? grid_.column_count - 1 : hit.column);
  }
  // the line keeps the keyboard while other cells are pressed
  if (!onLine) box_.Focus(xaml::FocusState::Programmatic);
}

// Writes in the cell itself, on from what stands in it or with a new text.
void FileGrid::Write(const std::optional<std::wstring>& text) {
  if (!editable_) return;
  filling_ = true;
  box_.Text(text ? kit::hstring{*text} : line_.Text());
  filling_ = false;
  writing_ = true;
  other_.reset();
  box_.Focus(xaml::FocusState::Programmatic);
  box_.SelectionStart(static_cast<int32_t>(box_.Text().size()));
  DrawChosen();
}

void FileGrid::Typed(const TextBox& from) {
  if (filling_ || !editable_) return;
  const kit::hstring text = from.Text();
  if (!writing_) {
    // its own event of what the app put there comes a turn later
    if (from == line_ ? text == winrt::to_hstring(grid_.input) : text.empty()) return;
    writing_ = true;
    leaves_ = false;
    other_.reset();
  }
  filling_ = true;
  const TextBox other = from == line_ ? box_ : line_;
  if (other.Text() != text) other.Text(text);
  filling_ = false;
  DrawChosen();
}

void FileGrid::Commit(const std::string& move) {
  std::optional<std::string> text;
  if (std::exchange(writing_, false)) text = winrt::to_string(line_.Text());
  // the next text begins with nothing
  filling_ = true;
  box_.Text({});
  filling_ = false;
  other_.reset();
  if (!text && move.empty()) return;
  host_.file->Act([text = editable_ ? text : std::nullopt, move](const FileCaller& file) {
    if (text) {
      // the cell that the acts before this one came to: a text never goes into another
      const auto view = file.getView();
      if (!view || !view->document || !view->document->grid) return;
      file.setCell(view->document->grid->row, view->document->grid->column, *text);
      const auto after = file.getView();
      // what the file refused is still there to be typed again
      if (after && after->document && !after->document->refused_id.empty()) return;
    }
    if (!move.empty()) file.moveCell(move);
  });
  ReadSoon();
  DrawChosen();
}

void FileGrid::Cancel() {
  writing_ = false;
  DrawLine();
  DrawChosen();
}

void FileGrid::Flush() {
  if (writing_) Commit("");
}

void FileGrid::Focus() { box_.Focus(xaml::FocusState::Programmatic); }

bool FileGrid::PressedKey(VirtualKey key, bool inCell) {
  const bool control = IsKeyDown(VirtualKey::Control) && !IsKeyDown(VirtualKey::Menu);
  const bool shift = IsKeyDown(VirtualKey::Shift);
  if (control) {
    if (key == VirtualKey::Z || key == VirtualKey::Y) {
      host_.history(key == VirtualKey::Y || shift);
      return true;
    }
    if (!inCell || writing_) return false;
    if (key == VirtualKey::C || key == VirtualKey::X) {
      Copy(key == VirtualKey::X);
      return true;
    }
    if (key == VirtualKey::A) {
      Extend(grid_.filled_row_count - 1, grid_.filled_column_count - 1);
      return true;
    }
    if (key == VirtualKey::Home) {
      Choose(0, 0);
      return true;
    }
    return false;
  }
  switch (key) {
    case VirtualKey::Enter:
      Commit(shift ? urnet::FileMoveUp : urnet::FileMoveBelow);
      return true;
    case VirtualKey::Tab:
      // after Escape it leaves the sheet, as it leaves any other field
      if (std::exchange(leaves_, false)) return false;
      Commit(shift ? urnet::FileMoveBack : urnet::FileMoveNext);
      return true;
    case VirtualKey::Escape:
      if (writing_) {
        Cancel();
      } else {
        leaves_ = true;
        other_.reset();
        DrawChosen();
      }
      return true;
    default:
      break;
  }
  if (!inCell || writing_) return false;
  const auto step = [&](const char* move, int64_t down, int64_t across) {
    if (!shift) {
      Commit(move);
      return true;
    }
    auto [row, column] = other_.value_or(std::pair(grid_.row, grid_.column));
    row += down;
    column += across;
    while (0 < row && row < grid_.row_count - 1 && down != 0 && rows_.IsHidden(row)) row += down;
    while (0 < column && column < grid_.column_count - 1 && across != 0 && columns_.Width(column) <= 0) column += across;
    Extend(row, column);
    if (other_) BringIntoView(other_->first, other_->second);
    return true;
  };
  const auto screen = std::max<int64_t>(1, static_cast<int64_t>((view_.ActualHeight() - 2 * rows_.height()) / rows_.height()));
  switch (key) {
    case VirtualKey::Up:
      return step(urnet::FileMoveUp, -1, 0);
    case VirtualKey::Down:
      return step(urnet::FileMoveDown, 1, 0);
    case VirtualKey::Left:
      return step(urnet::FileMoveLeft, 0, -1);
    case VirtualKey::Right:
      return step(urnet::FileMoveRight, 0, 1);
    case VirtualKey::PageUp:
      Choose(std::max<int64_t>(0, grid_.row - screen), grid_.column);
      return true;
    case VirtualKey::PageDown:
      Choose(std::min(grid_.row_count - 1, grid_.row + screen), grid_.column);
      return true;
    case VirtualKey::Home:
      Choose(grid_.row, 0);
      return true;
    case VirtualKey::F2:
      Write(std::nullopt);
      return true;
    case VirtualKey::Delete:
    case VirtualKey::Back:
      Clear();
      return true;
    case VirtualKey::Application: {
      controls::MenuFlyout menu;
      FillFileMenu(menu, MenuOf({.row = grid_.row, .column = grid_.column}));
      menu.ShowAt(chosen_);
      return true;
    }
    default:
      return false;
  }
}

void FileGrid::Copy(bool cuts) {
  const FileCells cells = Selected();
  host_.file->Ask<std::string>(
      [cells](const FileCaller& file) { return file.copyCells(cells.row, cells.column, cells.rows, cells.columns); },
      [weak = weak_from_this(), copy = host_.copy, cuts, cells](const std::string* text, bool) {
        if (!text) return;
        copy(winrt::to_hstring(*text));
        const auto self = weak.lock();
        // only what was copied goes
        if (cuts && self) {
          self->Do([cells](const FileCaller& file) { file.clearCells(cells.row, cells.column, cells.rows, cells.columns); });
        }
      });
}

winrt::fire_and_forget FileGrid::PasteCopied() {
  const std::weak_ptr<FileGrid> weak = weak_from_this();
  const FileCells cells = Selected();
  const kit::hstring copied = co_await CopiedText();
  const auto self = weak.lock();
  if (!self || copied.empty()) co_return;
  self->Do([cells, text = winrt::to_string(copied)](const FileCaller& file) {
    file.pasteCells(cells.row, cells.column, text);
  });
}

void FileGrid::Clear() {
  Do([cells = Selected()](const FileCaller& file) { file.clearCells(cells.row, cells.column, cells.rows, cells.columns); });
}

void FileGrid::AddRowActs(std::vector<kit::Action>& acts, int64_t row, int64_t count) {
  const auto add = [&](const char* key, int64_t place, bool adds) {
    acts.push_back({.label = Loc(key),
                    .run =
                        [weak = weak_from_this(), place, count, adds] {
                          if (const auto self = weak.lock()) {
                            self->Do([=](const FileCaller& file) { file.changeRows(place, count, adds); });
                          }
                        },
                    .danger = !adds,
                    .enabled = row != grid_.row || grid_.can_change_rows});
  };
  add("file_doc_row_above", row, true);
  add("file_doc_row_below", row + count, true);
  add("file_doc_row_remove", row, false);
}

void FileGrid::AddColumnActs(std::vector<kit::Action>& acts, int64_t column, int64_t count) {
  const auto add = [&](const char* key, int64_t place, bool adds) {
    acts.push_back({.label = Loc(key),
                    .run =
                        [weak = weak_from_this(), place, count, adds] {
                          if (const auto self = weak.lock()) {
                            self->Do([=](const FileCaller& file) { file.changeColumns(place, count, adds); });
                          }
                        },
                    .danger = !adds,
                    .enabled = column != grid_.column || grid_.can_change_columns});
  };
  add("file_doc_column_before", column, true);
  add("file_doc_column_after", column + count, true);
  add("file_doc_column_remove", column, false);
}

std::vector<kit::Action> FileGrid::MenuOf(const Hit& hit) {
  const std::weak_ptr<FileGrid> weak = weak_from_this();
  const auto run = [weak](void (*does)(FileGrid&)) -> std::function<void()> {
    return [weak, does] {
      if (const auto self = weak.lock()) does(*self);
    };
  };
  const FileCells cells = Selected();
  std::vector<kit::Action> acts;
  if (hit.on == Hit::On::Cell) {
    if (editable_) acts.push_back({.label = Loc("file_doc_cut"), .run = run([](FileGrid& it) { it.Copy(true); })});
    acts.push_back({.label = Loc("file_doc_copy"), .run = run([](FileGrid& it) { it.Copy(false); })});
    if (editable_) {
      acts.push_back({.label = Loc("file_doc_paste"), .run = run([](FileGrid& it) { it.PasteCopied(); })});
      acts.push_back({.label = Loc("file_doc_clear"), .run = run([](FileGrid& it) { it.Clear(); })});
    }
  }
  if (!editable_) return acts;
  if (hit.on != Hit::On::Name) AddRowActs(acts, cells.row, cells.rows);
  if (hit.on != Hit::On::Number) AddColumnActs(acts, cells.column, cells.columns);
  return acts;
}

void FileGrid::AskSheetName(std::optional<int64_t> renames, const std::string& name) {
  sheetName_ = name;
  const std::weak_ptr<FileGrid> weak = weak_from_this();
  const auto done = [weak, renames] {
    const auto self = weak.lock();
    if (!self || self->sheetName_.empty()) return;
    self->sheet_.Close();
    self->Do([renames, name = self->sheetName_](const FileCaller& file) {
      if (renames) {
        file.renameSheet(*renames, name);
      } else {
        file.addSheet(name);
      }
    });
  };
  SheetParts parts{.title = Loc(renames ? "file_doc_sheet_rename" : "file_doc_sheet_add")};
  parts.items.push_back({.key = "name",
                         .part = kit::Field{.label = Loc("file_doc_sheet_name"),
                                            .text = winrt::to_hstring(name),
                                            .edited =
                                                [weak](std::string typed) {
                                                  if (const auto self = weak.lock()) self->sheetName_ = std::move(typed);
                                                },
                                            .entered = done}});
  parts.action = {.label = Loc("done"), .run = done};
  sheet_.Show(host_.root(), host_.context, std::move(parts), {});
}

}  // namespace urnw::sidecar::bot
