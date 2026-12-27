// A table or a workbook's sheet (DESIGN-UI.md T44): the chosen cell's name and what was typed
// in it, the cells under the names of their columns and beside the numbers of their rows,
// and the sheets. Only what is in sight and one screen around it is read. Which cell a key
// goes to, what a text means and how a number is written is the file's to say.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include "Sidecar/Areas/Bot/FileDocumentParts.h"
#include "Sidecar/Core/FileDocumentPlaces.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::bot {

class FileGrid : public std::enable_shared_from_this<FileGrid> {
 public:
  static std::shared_ptr<FileGrid> Make(FileHost host);

  kit::FrameworkElement root() const { return root_; }
  void Show(const urnet::FileDocument& document, bool editable);
  // What was typed goes into its cell: before Save, Undo and Back.
  void Flush();
  void Focus();

 private:
  using Canvas = winrt::Microsoft::UI::Xaml::Controls::Canvas;
  using TextBlock = winrt::Microsoft::UI::Xaml::Controls::TextBlock;
  using TextBox = winrt::Microsoft::UI::Xaml::Controls::TextBox;
  using Border = winrt::Microsoft::UI::Xaml::Controls::Border;

  // The cells of one part of the sheet, which moves as one while it scrolls. Its elements are
  // used again for other cells.
  struct Pane {
    Canvas root;
    Canvas moved;
    Canvas lines;
    Canvas grounds;
    Canvas texts;
    winrt::Microsoft::UI::Xaml::Media::TranslateTransform move;
    winrt::Microsoft::UI::Xaml::Media::RectangleGeometry clip;
    // what is drawn in it
    FileGridSpan rows;
    FileGridSpan columns;
  };
  struct Read {
    std::optional<urnet::FileGrid> grid;
    FileGridSpan rows;
    FileGridSpan columns;
    std::vector<urnet::FileGridRow> cells;
  };
  // What a place of the view is.
  struct Hit {
    enum class On { Corner, Name, Number, Cell };
    On on = On::Cell;
    int64_t row = 0;
    int64_t column = 0;
  };

  explicit FileGrid(FileHost host) : host_(std::move(host)) {}
  void Build();
  void BuildLine();
  void BuildView();
  void BuildBox(const TextBox& box, bool inCell);

  // ---- reading and drawing ----
  void ReadSoon();
  void ReadCells();
  void Take(Read read);
  void Measure();
  void Lay();
  void Fill(Pane& pane, FileGridSpan rows, FileGridSpan columns);
  void FillNames(Pane& pane, FileGridSpan columns);
  void FillNumbers(Pane& pane, FileGridSpan rows);
  void DrawLine();
  void DrawSheets();
  void DrawChosen();
  void PlaceOver(const kit::FrameworkElement& element, const FileCells& cells);
  const urnet::FileGridCell* CellAt(int64_t row, int64_t column) const;
  kit::hstring NameOf(int64_t row, int64_t column) const;
  void BringIntoView(int64_t row, int64_t column);
  Hit At(winrt::Windows::Foundation::Point place) const;
  double FrozenWidth() const;
  double FrozenHeight() const;

  // ---- the person's ----
  void Choose(int64_t row, int64_t column);
  void Extend(int64_t row, int64_t column);
  FileCells Selected() const;
  void Pressed(const Hit& hit, bool extends);
  void Write(const std::optional<std::wstring>& text);
  void Typed(const TextBox& from);
  // The typed text into the chosen cell, then a step of the file's own, "" for none.
  void Commit(const std::string& move);
  void Cancel();
  bool PressedKey(winrt::Windows::System::VirtualKey key, bool inCell);
  void Copy(bool cuts);
  winrt::fire_and_forget PasteCopied();
  void Clear();
  std::vector<kit::Action> MenuOf(const Hit& hit);
  void AddRowActs(std::vector<kit::Action>& acts, int64_t row, int64_t count);
  void AddColumnActs(std::vector<kit::Action>& acts, int64_t column, int64_t count);
  void Do(std::function<void(const FileCaller&)> action);
  void AskSheetName(std::optional<int64_t> renames, const std::string& name);

  const FileHost host_;
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  TextBlock name_{nullptr};
  TextBox line_{nullptr};
  TextBlock result_{nullptr};
  TextBlock old_{nullptr};
  TextBlock kept_{nullptr};
  std::unique_ptr<FileTools> sheets_;

  // the parts of the sheet lie under a scroller that has nothing in it but the sheet's size
  winrt::Microsoft::UI::Xaml::Controls::Grid view_;
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer scroller_;
  Canvas size_;
  Pane body_;
  Pane top_;
  Pane left_;
  Pane corner_;
  Pane names_;
  Pane frozenNames_;
  Pane numbers_;
  Pane frozenNumbers_;
  Border edge_;
  // over the scroller: the chosen cell, those that are selected, and the box that is written in
  Canvas over_;
  winrt::Microsoft::UI::Xaml::Media::RectangleGeometry overClip_;
  Border range_;
  Border chosen_;
  Border boxGround_;
  TextBox box_{nullptr};

  bool editable_ = false;
  urnet::FileGrid grid_;
  int64_t revision_ = -1;
  int64_t foundRevision_ = 0;
  FileGridColumns columns_;
  FileGridRows rows_;
  double letter_ = 8;
  double scale_ = 1;
  bool laid_ = false;

  // the cells held, by their row
  std::map<int64_t, urnet::FileGridRow> cells_;
  FileGridSpan heldRows_;
  FileGridSpan heldColumns_;
  bool reading_ = false;
  bool again_ = false;
  bool asked_ = false;

  // where a selection of several cells ends that starts at the chosen one
  std::optional<std::pair<int64_t, int64_t>> other_;
  bool dragging_ = false;
  // a text that is typed and in no cell so far
  bool writing_ = false;
  bool filling_ = false;
  // Escape was pressed, so Tab leaves the sheet
  bool leaves_ = false;

  SheetSlot sheet_;
  std::string sheetName_;
};

}  // namespace urnw::sidecar::bot
