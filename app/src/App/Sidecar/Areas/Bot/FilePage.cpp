// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/FilePage.h"

#include <algorithm>
#include <tuple>
#include <utility>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.System.h>

#include "Sidecar/Areas/Bot/BotParts.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::Foundation::Point;
using winrt::Windows::System::VirtualKey;

namespace {

// a line that is comfortable to read
constexpr double kPageWidth = 760;
// rows on each side of those in sight that are read with them
constexpr int64_t kAround = 50;
// more rows that come or go at once than this are another list
constexpr int64_t kMostSteps = 2'000;

constexpr wchar_t kBoldGlyph[] = L"\xE8DD";
constexpr wchar_t kItalicGlyph[] = L"\xE8DB";
constexpr wchar_t kUnderlineGlyph[] = L"\xE8DC";
constexpr wchar_t kStrikeGlyph[] = L"\xEDE0";
constexpr wchar_t kCodeGlyph[] = L"\xE943";
constexpr wchar_t kLinkGlyph[] = L"\xE71B";
constexpr wchar_t kLessDeepGlyph[] = L"\xE72B";
constexpr wchar_t kDeeperGlyph[] = L"\xE72A";
constexpr wchar_t kAddGlyph[] = L"\xE710";
constexpr wchar_t kRemoveGlyph[] = L"\xE74D";

struct PageRows : winrt::implements<PageRows, xaml::IElementFactory> {
  explicit PageRows(std::weak_ptr<FilePage> page) : page_(std::move(page)) {}

  xaml::UIElement GetElement(const xaml::ElementFactoryGetArgs& args) {
    const auto page = page_.lock();
    if (!page) return controls::Grid();
    return page->ElementOf(winrt::unbox_value<int64_t>(args.Data()));
  }
  void RecycleElement(const xaml::ElementFactoryRecycleArgs& args) {
    if (const auto page = page_.lock()) page->Recycle(args.Element().as<kit::FrameworkElement>());
  }

 private:
  const std::weak_ptr<FilePage> page_;
};

// Whether a row is one text to write in.
bool IsText(const std::string& kind) {
  return kind != urnet::FileRowTable && kind != urnet::FileRowPicture && kind != urnet::FileRowLine &&
         kind != urnet::FileRowKept;
}

const urnet::FilePageCell* CellAt(const urnet::FilePageRow& row, int64_t at, int64_t column) {
  if (!row.cells) return nullptr;
  const auto cell = std::ranges::find_if(
      *row.cells, [&](const urnet::FilePageCell& it) { return it.row == at && it.column == column; });
  return cell == row.cells->end() || cell->column_count == 0 ? nullptr : &*cell;
}

}  // namespace

std::shared_ptr<FilePage> FilePage::Make(FileHost host) {
  LoadLook();
  const std::shared_ptr<FilePage> made(new FilePage(std::move(host)));
  made->Build();
  return made;
}

void FilePage::Build() {
  tracked_ = kit::MakeText(L"KitDetailTextStyle");
  kept_ = kit::MakeText(L"KitDetailTextStyle");
  for (const auto& line : {tracked_, kept_}) {
    line.Margin(xaml::ThicknessHelper::FromLengths(kit::kSpaceS, kit::kSpaceS, kit::kSpaceS, kit::kSpaceS));
    SetShown(line, false);
  }
  list_.ItemTemplate(winrt::make<PageRows>(weak_from_this()));
  // the page is one stop, and the arrows go from row to row
  list_.TabFocusNavigation(xaml::Input::KeyboardNavigationMode::Once);
  xaml::Automation::AutomationProperties::SetName(list_, Loc("file_doc_page"));
  column_.MaxWidth(kPageWidth);
  column_.Padding(xaml::ThicknessHelper::FromLengths(kit::kSpaceL, kit::kSpaceS, kit::kSpaceL, kit::kSpaceXxl));
  for (const kit::FrameworkElement& part : {kit::FrameworkElement(tracked_), kit::FrameworkElement(list_),
                                            kit::FrameworkElement(kept_)}) {
    column_.Children().Append(part);
  }
  controls::Grid rows;
  rows.Children().Append(column_);
  rows.Children().Append(grips_);
  scroller_.Content(rows);
  scroller_.HorizontalScrollMode(controls::ScrollMode::Disabled);
  scroller_.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  scroller_.IsTabStop(false);
  scroller_.Background(xaml::Media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));
  BuildSelection();
  // under the last row the person writes on in it, and in an empty file in its first
  scroller_.Tapped([weak = weak_from_this()](const IInspectable&, const xaml::Input::TappedRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self || args.Handled() || !self->editable_) return;
    if (self->page_.row_count == 0) {
      self->Make([](const FileCaller& file) { file.addRow(0, urnet::FileRowText, 0); });
    } else if (const auto* last = self->RowAt(self->page_.row_count - 1); last && IsText(last->kind_id)) {
      const size_t end = winrt::to_hstring(last->text).size();
      self->Write({.index = self->page_.row_count - 1}, end, end);
    }
  });
}

// ---- what is read --------------------------------------------------------------

void FilePage::Show(const urnet::FileDocument& document, bool editable) {
  const bool changed = std::exchange(editable_, editable) != editable;
  kindId_ = document.kind_id;
  if (!editable && writing_) StopWriting(false);

  const auto& kept = ValuesOf(document.kept_ids);
  const bool hasTracked = document.kind_id == urnet::FileDocumentWord && HoldsOne(kept, kFileKeptChanges);
  std::vector<std::string> rest;
  for (const std::string& id : kept) {
    if (!hasTracked || id != kFileKeptChanges) rest.push_back(id);
  }
  SetWords(tracked_, hasTracked ? FileKeptLine({std::string(kFileKeptChanges)}) : kit::hstring{});
  SetWords(kept_, FileKeptLine(rest));

  const auto found = document.found;
  const bool goes = found && found->revision != std::exchange(foundRevision_, found->revision) && 0 <= found->row_index;
  found_ = found;
  if (document.page && revision_ == -1) {
    page_ = *document.page;
    focusRevision_ = page_.focus_revision;
    SetCount(page_.row_count);
  }
  if (std::exchange(revision_, document.revision) != document.revision || changed) ReadSoon();
  if (goes && found->row_index < page_.row_count) BringIntoView(found->row_index);
  DrawAll();
}

void FilePage::ReadSoon() {
  if (std::exchange(asked_, true)) return;
  scroller_.DispatcherQueue().TryEnqueue([weak = weak_from_this()] {
    const auto self = weak.lock();
    if (!self) return;
    self->asked_ = false;
    self->ReadRows();
  });
}

void FilePage::ReadRows() {
  if (host_.sample) {
    Take({.page = page_, .from = 0, .rows = host_.sample->rows});
    return;
  }
  // one read at a time: the next one says what the acts since made of the page
  if (reading_) {
    again_ = true;
    return;
  }
  reading_ = true;
  int64_t first = shown_.empty() ? 0 : shown_.begin()->first;
  int64_t last = shown_.empty() ? 0 : shown_.rbegin()->first;
  if (next_) {
    first = last = next_->first;
  } else if (writing_ && 0 <= writing_->at.index && first - kAround <= writing_->at.index &&
             writing_->at.index <= last + kAround) {
    first = std::min(first, writing_->at.index);
    last = std::max(last, writing_->at.index);
  }
  const int64_t from = std::max<int64_t>(0, first - kAround);
  const int64_t count = last + kAround + 1 - from;
  host_.file->Ask<Read>(
      [from, count](const FileCaller& file) {
        Read read{.from = from};
        if (const auto view = file.getView(); view && view->document) {
          read.page = view->document->page;
          read.refused = !view->document->refused_id.empty();
        }
        if (auto rows = file.getPageRows(from, count)) read.rows = std::move(*rows);
        return read;
      },
      [weak = weak_from_this()](const Read* read, bool latest) {
        const auto self = weak.lock();
        if (!self) return;
        self->reading_ = false;
        // what was typed since is newer than this, and another read follows
        if (read && latest) self->Take(*read);
        if (std::exchange(self->again_, false) || !latest) self->ReadSoon();
      });
}

void FilePage::Take(const Read& read) {
  if (!read.page) return;
  page_ = *read.page;
  from_ = read.from;
  rows_ = read.rows;
  SetCount(page_.row_count);
  const bool goes = focusRevision_ && *focusRevision_ != page_.focus_revision && !read.refused;
  focusRevision_ = page_.focus_revision;
  if (goes && 0 <= page_.focus_row && page_.focus_row < page_.row_count) {
    next_ = {page_.focus_row, static_cast<size_t>(std::max<int64_t>(0, page_.focus_at))};
  }
  if (next_ && !RowAt(next_->first)) {
    // it isn't among those that were read, and is read next; the letters still wait
    if (next_->first < page_.row_count) {
      BringIntoView(next_->first);
      ReadSoon();
      return;
    }
    next_.reset();
  }
  const bool waited = std::exchange(waiting_, false);
  if (writing_) {
    writing_->field->SetWaiting(false);
    if (const auto index = IndexOf(writing_->rowId)) {
      writing_->at.index = *index;
      const urnet::FilePageRow& row = *RowAt(*index);
      const auto* cell = writing_->at.row < 0 ? nullptr : CellAt(row, writing_->at.row, writing_->at.column);
      if (0 <= writing_->at.row ? cell != nullptr : IsText(row.kind_id)) {
        writing_->field->Take(cell ? cell->text : row.text, ValuesOf(cell ? cell->marks : row.marks));
      } else {
        writing_.reset();
      }
    } else if (from_ <= writing_->at.index && writing_->at.index < from_ + static_cast<int64_t>(rows_.size())) {
      // the row went
      writing_.reset();
    }
  }
  KeepSelection();
  if (const auto next = std::exchange(next_, std::nullopt)) Write({.index = next->first}, next->second, next->second);
  DrawAll();
  if (toolsChanged_) toolsChanged_();

  const std::wstring ahead = waited ? std::exchange(ahead_, {}) : std::wstring();
  if (ahead.empty() || !writing_ || 0 <= writing_->at.row) return;
  if (ahead.find(L'\r') == std::wstring::npos) {
    writing_->field->Type(ahead);
  } else {
    // Return was among them: the file makes the rows
    const auto at = static_cast<int64_t>(std::max<int64_t>(0, page_.focus_at));
    Make([id = writing_->rowId, at, text = winrt::to_string(FileRowFromBox(ahead))](const FileCaller& file) {
      file.editRow(id, at, at, text);
    });
  }
}

void FilePage::SetCount(int64_t count) {
  const int64_t before = items_ ? static_cast<int64_t>(items_.Size()) : 0;
  if (items_ && count == before) return;
  if (!items_ || kMostSteps < std::abs(count - before)) {
    std::vector<IInspectable> all;
    all.reserve(static_cast<size_t>(count));
    for (int64_t at = 0; at < count; ++at) all.push_back(winrt::box_value(at));
    items_ = winrt::single_threaded_observable_vector<IInspectable>(std::move(all));
    list_.ItemsSource(items_);
    return;
  }
  // each stands for its place alone: rows that move in are drawn again by theirs
  for (int64_t at = before; at < count; ++at) items_.Append(winrt::box_value(at));
  for (int64_t at = before; count < at; --at) items_.RemoveAtEnd();
}

const urnet::FilePageRow* FilePage::RowAt(int64_t index) const {
  const int64_t at = index - from_;
  return 0 <= at && at < static_cast<int64_t>(rows_.size()) ? &rows_[static_cast<size_t>(at)] : nullptr;
}

std::optional<int64_t> FilePage::IndexOf(int64_t rowId) const {
  const auto row = std::ranges::find(rows_, rowId, &urnet::FilePageRow::id);
  if (row == rows_.end()) return std::nullopt;
  return from_ + (row - rows_.begin());
}

kit::FrameworkElement FilePage::ElementOf(int64_t index) {
  std::shared_ptr<FilePageRow> row;
  if (free_.empty()) {
    const std::weak_ptr<FilePage> weak = weak_from_this();
    row = FilePageRow::Make(
        {.pressed =
             [weak](FilePlace at, Point place, bool extends) {
               if (const auto self = weak.lock()) self->Pressed(at, place, extends);
             },
         .checked =
             [weak](int64_t index, bool on) {
               const auto self = weak.lock();
               const auto* row = self ? self->RowAt(index) : nullptr;
               if (row) self->Do([id = row->id, on](const FileCaller& file) { file.checkRow(id, on); });
             },
         .follow = host_.follow,
         .picture =
             [weak](const std::string& key, std::function<void(const FileImage&)> then) {
               if (const auto self = weak.lock()) self->Picture(key, std::move(then));
             },
         .menu =
             [weak](FilePlace at) {
               const auto self = weak.lock();
               return self ? self->CellMenu(at) : std::vector<kit::Action>();
             },
         .key =
             [weak](int64_t index, VirtualKey key) {
               const auto self = weak.lock();
               return self && self->PressedRowKey(index, key);
             }});
  } else {
    row = std::move(free_.back());
    free_.pop_back();
  }
  shown_[index] = row;
  Draw(*row, index);
  // one that isn't held is read with those around it
  if (!RowAt(index)) ReadSoon();
  return row->root();
}

void FilePage::Recycle(const kit::FrameworkElement& element) {
  const auto held = std::ranges::find_if(shown_, [&](const auto& it) { return it.second->root() == element; });
  if (held == shown_.end()) return;
  held->second->Clear();
  free_.push_back(std::move(held->second));
  shown_.erase(held);
}

void FilePage::Draw(FilePageRow& view, int64_t index) {
  const urnet::FilePageRow* row = RowAt(index);
  FileRowState state{.editable = editable_};
  if (row) {
    state.chosen = chosenId_ == row->id;
    DrawSelection(index, *row, state);
    if (found_ && found_->row_id == row->id) {
      state.foundStart = found_->start;
      state.foundEnd = found_->end;
      state.foundAt = {index, found_->row, found_->column};
    }
    if (writing_ && writing_->rowId == row->id) {
      state.fieldAt = writing_->at;
      state.field = writing_->field->root();
      state.moves = [field = writing_->field] { field->Keep(); };
    }
  }
  view.Show(index, row, state);
}

void FilePage::DrawAll() {
  for (const auto& [index, view] : shown_) Draw(*view, index);
  PlaceGrips();
}

void FilePage::BringIntoView(int64_t index) {
  if (!items_ || index < 0 || static_cast<int64_t>(items_.Size()) <= index) return;
  const auto element = list_.GetOrCreateElement(static_cast<int32_t>(index));
  element.UpdateLayout();
  xaml::BringIntoViewOptions options;
  options.AnimationDesired(false);
  element.StartBringIntoView(options);
}

void FilePage::Picture(const std::string& key, std::function<void(const FileImage&)> then) {
  if (const auto held = pictures_.find(key); held != pictures_.end()) {
    then(held->second);
    return;
  }
  auto& asked = picturesAsked_[key];
  asked.push_back(std::move(then));
  if (1 < asked.size()) return;
  host_.file->Ask<FileBytes>(
      [key](const FileCaller& file) { return file.getPicture(key); },
      [weak = weak_from_this(), key](const FileBytes* bytes, bool) {
        const auto self = weak.lock();
        if (!self || !bytes || bytes->empty()) return;
        ReadFileImage(std::make_shared<const FileBytes>(*bytes), false, [weak, key](const FileImage& image) {
          const auto self = weak.lock();
          if (!self || !image.whole) return;
          self->pictures_[key] = image;
          for (const auto& then : std::exchange(self->picturesAsked_[key], {})) then(image);
        });
      });
}

// ---- what is written -----------------------------------------------------------

bool FilePage::CanWrite(FilePlace at) const {
  const auto* row = RowAt(at.index);
  if (!editable_ || !row) return false;
  if (at.row < 0) return row->can_edit && IsText(row->kind_id);
  const auto* cell = CellAt(*row, at.row, at.column);
  return cell && cell->can_edit;
}

void FilePage::Pressed(FilePlace at, Point place, bool extends) {
  // the end of a drag is no press
  if (std::exchange(dragged_, false)) return;
  if (extends) {
    const auto view = shown_.find(at.index);
    const auto to = view == shown_.end() ? std::nullopt : view->second->PlaceUnder(place);
    Spot from = SpotAt(at.index, 0);
    if (span_) {
      from = span_->from;
    } else if (writing_ && writing_->at.row < 0) {
      from = SpotAt(writing_->at.index, static_cast<int64_t>(std::get<3>(selected_)));
    }
    Select(from, SpotAt(at.index, to.value_or(-1)));
    return;
  }
  Unselect();
  if (!editable_) return;
  if (!CanWrite(at)) {
    Choose(at.index);
  } else if (place.X < 0) {
    const size_t end = winrt::to_hstring(RowAt(at.index)->text).size();
    Write(at, end, end);
  } else {
    Write(at, 0, 0, place);
  }
}

void FilePage::Write(FilePlace at, size_t start, size_t end, std::optional<Point> place) {
  const auto* row = RowAt(at.index);
  if (!row) return;
  if (!CanWrite(at)) {
    Choose(at.index);
    return;
  }
  const auto begins = [&](FilePageField& field) {
    if (place) {
      field.StartAt(*place);
    } else {
      field.Start(start, end);
    }
  };
  if (writing_ && writing_->rowId == row->id && writing_->at.row == at.row && writing_->at.column == at.column) {
    begins(*writing_->field);
    return;
  }
  StopWriting(false);
  chosenId_.reset();
  span_.reset();
  selected_ = {};

  const auto* cell = at.row < 0 ? nullptr : CellAt(*row, at.row, at.column);
  const FileRowLook look = cell ? FileRowLook{.bold = at.row == 0} : FileRowLookOf(*row);
  const std::weak_ptr<FilePage> weak = weak_from_this();
  const auto field = FilePageField::Make(
      {.typed =
           [weak](const FileRowEdit& edit) {
             if (const auto self = weak.lock()) self->Typed(edit);
           },
       .selected =
           [weak](size_t start, size_t end) {
             if (const auto self = weak.lock()) self->Selected(start, end);
           },
       .pressed =
           [weak](const FilePageField::Key& key) {
             const auto self = weak.lock();
             return self && self->PressedKey(key);
           },
       .pasted =
           [weak](size_t start, size_t end, std::wstring text) {
             const auto self = weak.lock();
             if (!self || !self->writing_) return;
             if (0 <= self->writing_->at.row) {
               // a cell holds one text: its lines go on in it
               std::ranges::replace(text, L'\n', L'\v');
               self->writing_->field->Type(text);
               return;
             }
             self->Make([id = self->writing_->rowId, start = static_cast<int64_t>(start), end = static_cast<int64_t>(end),
                         text = winrt::to_string(text)](const FileCaller& file) { file.editRow(id, start, end, text); });
           },
       .ahead =
           [weak](wchar_t letter) {
             const auto self = weak.lock();
             if (!self) return;
             if (letter != L'\b') {
               self->ahead_ += letter;
             } else if (!self->ahead_.empty()) {
               self->ahead_.pop_back();
             }
           }},
      {.styleKey = look.boxStyleKey,
       .size = look.size,
       .bold = look.bold,
       .alignId = row->align_id,
       .name = cell ? Loc("file_doc_row_table") : FileRowName(row->kind_id, row->level)});
  writing_ = Writing{.rowId = row->id, .at = at, .field = field};
  field->Take(cell ? cell->text : row->text, ValuesOf(cell ? cell->marks : row->marks));
  begins(*field);
  DrawAll();
  BringIntoView(at.index);
}

void FilePage::StopWriting(bool keepsRow) {
  if (!writing_) return;
  writing_->field->Flush();
  const Writing was = *std::exchange(writing_, std::nullopt);
  // until the next read the row shows what stood in its field
  if (const auto index = IndexOf(was.rowId)) {
    urnet::FilePageRow& row = rows_[static_cast<size_t>(*index - from_)];
    const std::string text = winrt::to_string(FileRowFromBox(was.field->text()));
    if (was.at.row < 0) {
      row.text = text;
    } else if (row.cells) {
      for (urnet::FilePageCell& cell : *row.cells) {
        if (cell.row == was.at.row && cell.column == was.at.column) cell.text = text;
      }
    }
  }
  DrawAll();
  if (!keepsRow) return;
  if (const auto view = shown_.find(was.at.index); view != shown_.end()) {
    view->second->root().Focus(xaml::FocusState::Keyboard);
  }
}

void FilePage::Do(std::function<void(const FileCaller&)> action) {
  if (!editable_) return;
  host_.file->Act(std::move(action));
  ReadSoon();
}

void FilePage::Make(std::function<void(const FileCaller&)> action) {
  if (!editable_) return;
  if (writing_) {
    writing_->field->Flush();
    writing_->field->SetWaiting(true);
    waiting_ = true;
    ahead_.clear();
  }
  Do(std::move(action));
}

void FilePage::Typed(const FileRowEdit& edit) {
  if (!writing_) return;
  Do([at = writing_->at, id = writing_->rowId, start = static_cast<int64_t>(edit.start),
      end = static_cast<int64_t>(edit.end), text = winrt::to_string(edit.text)](const FileCaller& file) {
    if (at.row < 0) {
      file.editRow(id, start, end, text);
    } else {
      file.editTableCell(id, at.row, at.column, start, end, text);
    }
  });
}

void FilePage::Selected(size_t start, size_t end) {
  if (!writing_) return;
  const auto now = std::tuple(writing_->rowId, writing_->at.row, writing_->at.column, start, end);
  if (std::exchange(selected_, now) == now) return;
  Do([at = writing_->at, id = writing_->rowId, start = static_cast<int64_t>(start), end = static_cast<int64_t>(end)](
         const FileCaller& file) { file.selectRow(id, at.row, at.column, start, end); });
}

void FilePage::Flush() {
  if (writing_) writing_->field->Flush();
}

void FilePage::Focus() {
  if (writing_) {
    writing_->field->root().Focus(xaml::FocusState::Programmatic);
  } else if (!shown_.empty()) {
    shown_.begin()->second->root().Focus(xaml::FocusState::Programmatic);
  }
}

// ---- its keys ------------------------------------------------------------------

bool FilePage::PressedKey(const FilePageField::Key& key) {
  if (!writing_) return false;
  const FilePlace at = writing_->at;
  const int64_t id = writing_->rowId;
  const bool inCell = 0 <= at.row;
  const bool alone = key.start == key.end;
  if (key.control) {
    switch (key.key) {
      case VirtualKey::B:
        Style(urnet::FileMarkBold);
        return true;
      case VirtualKey::I:
        Style(urnet::FileMarkItalic);
        return true;
      case VirtualKey::U:
        if (page_.can_underline) Style(urnet::FileMarkUnderline);
        return true;
      case VirtualKey::K:
        AskLinkAddress();
        return true;
      case VirtualKey::X:
        if (!key.shift) return false;
        Style(urnet::FileMarkStrike);
        return true;
      case VirtualKey::A:
        // the row first, and then the page
        if (inCell || key.start != 0 || key.end != key.size) return false;
        SelectAll();
        return true;
      case VirtualKey::Z:
      case VirtualKey::Y:
        host_.history(key.key == VirtualKey::Y || key.shift);
        return true;
      default:
        return false;
    }
  }
  // out of the row, on from where the selection in it began
  const auto leaves = [&](int step) {
    const int64_t to = at.index + step;
    if (to < 0 || page_.row_count <= to) return false;
    const bool whole = !IsFileRowOfWords(RowAt(at.index)->kind_id);
    const int64_t start = whole ? (step < 0 ? 1 : 0) : static_cast<int64_t>(step < 0 ? key.end : key.start);
    const bool isUp = key.key == VirtualKey::Up || key.key == VirtualKey::Down;
    const int64_t size = SizeOf(to);
    Select(SpotAt(at.index, start), SpotAt(to, isUp && !whole ? std::min(start, size) : step < 0 ? size : 0));
    return true;
  };
  switch (key.key) {
    case VirtualKey::Enter:
      if (inCell) {
        writing_->field->Type(L"\v");
      } else {
        Make([id, start = static_cast<int64_t>(key.start), end = static_cast<int64_t>(key.end)](const FileCaller& file) {
          file.editRow(id, start, end, "\n");
        });
      }
      return true;
    case VirtualKey::Back:
      if (inCell || !alone || key.start != 0) return false;
      Make([id](const FileCaller& file) { file.joinRow(id); });
      return true;
    case VirtualKey::Delete: {
      const auto* next = RowAt(at.index + 1);
      if (inCell || !alone || key.start != key.size || !next) return false;
      Make([id = next->id](const FileCaller& file) { file.joinRow(id); });
      return true;
    }
    case VirtualKey::Tab: {
      if (inCell) return GoToCell(key.shift ? -1 : 1);
      const auto* row = RowAt(at.index);
      if (row && row->kind_id == urnet::FileRowCode && !key.shift) {
        writing_->field->Type(L"\t");
        return true;
      }
      // where a row can't go deeper Tab leaves the page, as on any other
      if (!(key.shift ? page_.can_outdent : page_.can_indent)) return false;
      Do([id, deeper = !key.shift](const FileCaller& file) { file.indentRow(id, deeper); });
      return true;
    }
    case VirtualKey::Up:
      if (!key.onFirstLine) return false;
      return key.shift ? leaves(-1) : GoToRow(at.index, -1);
    case VirtualKey::Down:
      if (!key.onLastLine) return false;
      return key.shift ? leaves(1) : GoToRow(at.index, 1);
    case VirtualKey::Left:
      if (inCell || !alone || key.start != 0) return false;
      return key.shift ? leaves(-1) : GoToRow(at.index, -1);
    case VirtualKey::Right:
      if (inCell || !alone || key.start != key.size) return false;
      return key.shift ? leaves(1) : GoToRow(at.index, 1);
    case VirtualKey::Escape:
      StopWriting(true);
      return true;
    default:
      return false;
  }
}

bool FilePage::PressedRowKey(int64_t index, VirtualKey key) {
  const auto* row = RowAt(index);
  if (!row) return false;
  const bool extends = IsKeyDown(VirtualKey::Shift);
  const auto go = [&](int64_t to) {
    to = std::clamp<int64_t>(to, 0, page_.row_count - 1);
    if (extends) {
      Select(SpotAt(index, to < index ? -1 : 0), SpotAt(to == index + 1 || to == index - 1 ? index : to, to < index ? 0 : -1));
    } else {
      Unselect();
      BringIntoView(to);
      if (const auto view = shown_.find(to); view != shown_.end()) view->second->root().Focus(xaml::FocusState::Keyboard);
    }
    return true;
  };
  if (IsKeyDown(VirtualKey::Control)) {
    if (key == VirtualKey::C) {
      span_ = Span{SpotAt(index, 0), SpotAt(index, -1)};
      DrawAll();
      CopySelected(false);
      return true;
    }
    if (key == VirtualKey::A) {
      SelectAll();
      return true;
    }
    if (key == VirtualKey::Z || key == VirtualKey::Y) {
      host_.history(key == VirtualKey::Y || extends);
      return true;
    }
    return false;
  }
  switch (key) {
    case VirtualKey::Up:
      return go(index - 1);
    case VirtualKey::Down:
      return go(index + 1);
    case VirtualKey::Home:
      return go(0);
    case VirtualKey::End:
      return go(page_.row_count - 1);
    case VirtualKey::Space:
      if (!editable_ || row->kind_id != urnet::FileRowCheck || !row->can_edit) return false;
      Do([id = row->id, on = !row->is_checked](const FileCaller& file) { file.checkRow(id, on); });
      return true;
    case VirtualKey::Enter:
    case VirtualKey::F2: {
      if (!editable_) return false;
      FilePlace at{.index = index};
      if (row->kind_id == urnet::FileRowTable) at.row = at.column = 0;
      const size_t end = at.row < 0 ? winrt::to_hstring(row->text).size() : 0;
      Write(at, end, end);
      return true;
    }
    case VirtualKey::Delete:
    case VirtualKey::Back:
      // words go letter by letter, and what is one thing goes whole
      if (!editable_ || IsText(row->kind_id) || !row->can_edit) return false;
      Do([id = row->id](const FileCaller& file) { file.removeRow(id); });
      return true;
    case VirtualKey::Escape:
      if (!span_) return false;
      Unselect();
      return true;
    default:
      return false;
  }
}

bool FilePage::GoToCell(int step) {
  const auto* row = writing_ ? RowAt(writing_->at.index) : nullptr;
  if (!row || !row->cells) return false;
  std::vector<FilePlace> cells;
  size_t now = 0;
  for (const urnet::FilePageCell& cell : *row->cells) {
    if (cell.column_count == 0 || !cell.can_edit) continue;
    if (cell.row == writing_->at.row && cell.column == writing_->at.column) now = cells.size();
    cells.push_back({writing_->at.index, cell.row, cell.column});
  }
  if (step < 0 ? now == 0 : cells.size() <= now + 1) return false;
  const FilePlace to = cells[step < 0 ? now - 1 : now + 1];
  Write(to, 0, winrt::to_hstring(CellAt(*row, to.row, to.column)->text).size());
  return true;
}

bool FilePage::GoToRow(int64_t from, int step) {
  // a line of the same table first
  if (writing_ && 0 <= writing_->at.row) {
    const FilePlace to{from, writing_->at.row + step, writing_->at.column};
    if (CanWrite(to)) {
      Write(to, 0, 0);
      return true;
    }
  }
  const int64_t index = from + step;
  if (index < 0 || page_.row_count <= index) return false;
  const auto* row = RowAt(index);
  if (!row) {
    // it is on its way, and the person goes there with it
    next_ = {index, 0};
    BringIntoView(index);
    ReadSoon();
    return true;
  }
  FilePlace to{.index = index};
  if (row->kind_id == urnet::FileRowTable) {
    to.row = step < 0 ? std::max<int64_t>(0, row->row_count - 1) : 0;
    to.column = 0;
  }
  const size_t at = step < 0 && to.row < 0 ? winrt::to_hstring(row->text).size() : 0;
  Write(to, at, at);
  return true;
}

void FilePage::Choose(int64_t index) {
  const auto* row = RowAt(index);
  if (!row) return;
  StopWriting(false);
  // words that can't be changed are only read
  chosenId_ = IsText(row->kind_id) ? std::nullopt : std::optional(row->id);
  Do([id = row->id](const FileCaller& file) { file.selectRow(id, -1, -1, 0, 0); });
  DrawAll();
  BringIntoView(index);
  if (const auto view = shown_.find(index); view != shown_.end()) view->second->root().Focus(xaml::FocusState::Programmatic);
}

// ---- its tools -----------------------------------------------------------------

bool FilePage::Has(const std::string& style) const { return HoldsOne(ValuesOf(page_.style_ids), style); }

void FilePage::Style(const std::string& style) {
  Flush();
  Do([style, on = !Has(style)](const FileCaller& file) { file.styleSelection(style, on); });
}

std::vector<FileTool> FilePage::Tools() {
  std::vector<FileTool> tools;
  if (!editable_) return tools;
  const bool isMarkdown = kindId_ == urnet::FileDocumentMarkdown;
  const bool chosen = 0 <= page_.selected_row;
  const bool words = chosen && IsText(page_.selected_kind_id);
  const std::weak_ptr<FilePage> weak = weak_from_this();
  const auto run = [weak](void (FilePage::*does)(const std::string&), const char* style) -> std::function<void()> {
    return [weak, does, style] {
      if (const auto self = weak.lock()) ((*self).*does)(style);
    };
  };
  const auto style = [&](const char* id, const wchar_t* glyph, const wchar_t* shortcut) {
    tools.push_back({.key = std::string("style-") + id,
                     .name = Loc(FileStyleKey(id)),
                     .glyph = glyph,
                     .on = Has(id),
                     .enabled = words,
                     .run = run(&FilePage::Style, id),
                     .shortcut = shortcut});
  };
  tools.push_back({.key = "kind",
                   .name = FileRowName(chosen ? page_.selected_kind_id : std::string(urnet::FileRowText), page_.selected_level),
                   .enabled = words,
                   .menu = KindMenu()});
  style(urnet::FileMarkBold, kBoldGlyph, L"Ctrl+B");
  style(urnet::FileMarkItalic, kItalicGlyph, L"Ctrl+I");
  style(urnet::FileMarkStrike, kStrikeGlyph, L"Ctrl+Shift+X");
  if (page_.can_underline) style(urnet::FileMarkUnderline, kUnderlineGlyph, L"Ctrl+U");
  if (isMarkdown) style(urnet::FileMarkCode, kCodeGlyph, L"");
  tools.push_back({.key = "link",
                   .name = Loc(FileStyleKey(urnet::FileMarkLink)),
                   .glyph = kLinkGlyph,
                   .on = !page_.selected_link.empty(),
                   .enabled = words,
                   .run =
                       [weak] {
                         if (const auto self = weak.lock()) self->AskLinkAddress();
                       },
                   .shortcut = L"Ctrl+K"});
  const auto indent = [&](const char* key, const wchar_t* glyph, bool enabled, bool deeper, const wchar_t* shortcut) {
    tools.push_back({.key = key,
                     .name = Loc(deeper ? "file_doc_deeper" : "file_doc_less_deep"),
                     .glyph = glyph,
                     .enabled = enabled,
                     .run =
                         [weak, deeper] {
                           const auto self = weak.lock();
                           if (!self) return;
                           self->Flush();
                           self->Do([id = self->page_.selected_row_id, deeper](const FileCaller& file) {
                             file.indentRow(id, deeper);
                           });
                         },
                     .shortcut = shortcut});
  };
  // as the page reads: the arrow that goes deeper points where a line goes on
  const bool fromRight = kit::LaidOutFromRight();
  indent("less-deep", fromRight ? kDeeperGlyph : kLessDeepGlyph, page_.can_outdent, false, L"Shift+Tab");
  indent("deeper", fromRight ? kLessDeepGlyph : kDeeperGlyph, page_.can_indent, true, L"Tab");
  tools.push_back({.key = "add",
                   .name = Loc("file_doc_add"),
                   .glyph = kAddGlyph,
                   .enabled = chosen || page_.row_count == 0,
                   .menu = AddMenu()});
  if (writing_ && 0 <= writing_->at.row) {
    tools.push_back({.key = "cell", .name = Loc("file_doc_row_table"), .menu = CellMenu(writing_->at)});
  }
  if (chosenId_) {
    tools.push_back({.key = "remove", .name = Loc("remove"), .glyph = kRemoveGlyph, .run = [weak] {
                       const auto self = weak.lock();
                       if (!self || !self->chosenId_) return;
                       self->Do([id = *self->chosenId_](const FileCaller& file) { file.removeRow(id); });
                     }});
  }
  return tools;
}

std::vector<kit::Action> FilePage::KindMenu() {
  std::vector<kit::Action> kinds;
  const auto add = [&](const char* kind, int64_t level) {
    const bool on = page_.selected_kind_id == kind && (level == 0 || page_.selected_level == level);
    kinds.push_back({.label = FileRowName(kind, level),
                     .run =
                         [weak = weak_from_this(), kind = std::string(kind), level] {
                           const auto self = weak.lock();
                           if (!self) return;
                           self->Flush();
                           self->Do([id = self->page_.selected_row_id, kind, level](const FileCaller& file) {
                             file.setRowKind(id, kind, level);
                           });
                         },
                     .checked = on});
  };
  add(urnet::FileRowText, 0);
  for (int64_t level = 1; level <= 3; ++level) add(urnet::FileRowHeading, level);
  add(urnet::FileRowBullet, 0);
  add(urnet::FileRowNumber, 0);
  if (kindId_ == urnet::FileDocumentMarkdown) {
    add(urnet::FileRowCheck, 0);
    add(urnet::FileRowCode, 0);
  }
  return kinds;
}

std::vector<kit::Action> FilePage::AddMenu() {
  std::vector<kit::Action> adds;
  for (const char* kind : {urnet::FileRowTable, urnet::FileRowLine}) {
    adds.push_back({.label = Loc(FileRowKey(kind)), .run = [weak = weak_from_this(), kind = std::string(kind)] {
                      const auto self = weak.lock();
                      if (!self) return;
                      self->Make([after = self->page_.selected_row_id, kind](const FileCaller& file) {
                        file.addRow(after, kind, 0);
                      });
                    }});
  }
  return adds;
}

std::vector<kit::Action> FilePage::CellMenu(FilePlace at) {
  const auto* row = RowAt(at.index);
  const auto* cell = row ? CellAt(*row, at.row, at.column) : nullptr;
  if (!editable_ || !cell) return {};
  std::vector<kit::Action> acts;
  const auto add = [&](const char* key, bool rows, int64_t place, bool adds) {
    acts.push_back({.label = Loc(key),
                    .run =
                        [weak = weak_from_this(), id = row->id, rows, place, adds] {
                          const auto self = weak.lock();
                          if (!self) return;
                          // its cells are others after it
                          self->StopWriting(false);
                          self->Do([=](const FileCaller& file) {
                            if (rows) {
                              file.changeTableRow(id, place, adds);
                            } else {
                              file.changeTableColumn(id, place, adds);
                            }
                          });
                        },
                    .danger = !adds});
  };
  add("file_doc_row_above", true, at.row, true);
  add("file_doc_row_below", true, at.row + 1, true);
  add("file_doc_row_remove", true, at.row, false);
  add("file_doc_column_before", false, at.column, true);
  add("file_doc_column_after", false, at.column + cell->column_count, true);
  add("file_doc_column_remove", false, at.column, false);
  return acts;
}

void FilePage::AskLinkAddress() {
  if (!editable_ || page_.selected_row < 0) return;
  Flush();
  linkOpen_ = true;
  linkAddress_ = page_.selected_link;
  ShowLinkSheet();
}

void FilePage::ShowLinkSheet() {
  if (!linkOpen_) return;
  const std::weak_ptr<FilePage> weak = weak_from_this();
  const auto links = [weak](const std::string& address) {
    const auto self = weak.lock();
    if (!self) return;
    self->linkOpen_ = false;
    self->sheet_.Close([weak] {
      if (const auto self = weak.lock()) self->Focus();
    });
    self->Do([address](const FileCaller& file) { file.linkSelection(address); });
  };
  SheetParts parts{.title = Loc("file_doc_style_link")};
  parts.items.push_back({.key = "address",
                         .part = kit::Field{.label = Loc("file_doc_link_address"),
                                            .text = winrt::to_hstring(linkAddress_),
                                            .placeholder = L"https://",
                                            .exact = true,
                                            .edited =
                                                [weak](std::string address) {
                                                  const auto self = weak.lock();
                                                  if (!self) return;
                                                  self->linkAddress_ = std::move(address);
                                                  self->ShowLinkSheet();
                                                },
                                            .entered =
                                                [weak, links] {
                                                  const auto self = weak.lock();
                                                  if (self && !self->linkAddress_.empty()) links(self->linkAddress_);
                                                }}});
  if (!page_.selected_link.empty()) {
    parts.items.push_back(
        {.key = "remove",
         .part = kit::Actions{{{.label = Loc("remove"), .run = [links] { links(""); }, .danger = true}}}});
  }
  parts.action = {.label = Loc("done"), .run = [links, address = linkAddress_] { links(address); },
                  .enabled = !linkAddress_.empty()};
  sheet_.Show(host_.root(), host_.context, std::move(parts), [weak] {
    const auto self = weak.lock();
    if (!self) return;
    self->linkOpen_ = false;
    self->Focus();
  });
}

}  // namespace urnw::sidecar::bot
