// A Markdown file or a document as a page (DESIGN-UI.md T44): its rows from top to bottom,
// each read as it comes into sight, and one of them at a time written in. The file decides
// what a letter, Return, a tool or a tick makes of it: each goes to it as one act, and the
// rows are read again.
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
#include <tuple>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "Sidecar/Areas/Bot/FileDocumentParts.h"
#include "Sidecar/Areas/Bot/FilePageField.h"
#include "Sidecar/Areas/Bot/FilePageRow.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::bot {

class FilePage : public std::enable_shared_from_this<FilePage> {
 public:
  static std::shared_ptr<FilePage> Make(FileHost host);

  kit::FrameworkElement root() const { return root_; }
  // The document as it is now. Its rows are read where another revision has come.
  void Show(const urnet::FileDocument& document, bool editable);
  // The tools for what is selected, over the page.
  std::vector<FileTool> Tools();
  // `changed` runs when they are others.
  void OnTools(std::function<void()> changed) { toolsChanged_ = std::move(changed); }
  // Sends what an input method still composes: before Save, Undo and Back.
  void Flush();
  void Focus();

  // ---- the list's ----
  kit::FrameworkElement ElementOf(int64_t index);
  void Recycle(const kit::FrameworkElement& element);

 private:
  struct Read {
    std::optional<urnet::FilePage> page;
    int64_t from = 0;
    std::vector<urnet::FilePageRow> rows;
    bool refused = false;
  };
  // The row or the cell that is written in.
  struct Writing {
    int64_t rowId = 0;
    FilePlace at;
    std::shared_ptr<FilePageField> field;
  };

  explicit FilePage(FileHost host) : host_(std::move(host)) {}
  void Build();

  // ---- reading ----
  void ReadSoon();
  void ReadRows();
  void Take(const Read& read);
  void SetCount(int64_t count);
  const urnet::FilePageRow* RowAt(int64_t index) const;
  std::optional<int64_t> IndexOf(int64_t rowId) const;
  void Draw(FilePageRow& view, int64_t index);
  void DrawAll();
  void BringIntoView(int64_t index);
  void Picture(const std::string& key, std::function<void(const FileImage&)> then);

  // ---- writing ----
  bool CanWrite(FilePlace at) const;
  void Pressed(FilePlace at, winrt::Windows::Foundation::Point place, bool extends);
  // Writes on in a row, with the cursor at `start`, or where it was pressed.
  void Write(FilePlace at, size_t start, size_t end, std::optional<winrt::Windows::Foundation::Point> place = {});
  void StopWriting(bool keepsRow);
  // An act of the person's; the rows are read again after it.
  void Do(std::function<void(const FileCaller&)> action);
  // One that makes, joins or takes rows: what is typed meanwhile goes into the row that the
  // file names.
  void Make(std::function<void(const FileCaller&)> action);
  void Typed(const FileRowEdit& edit);
  void Selected(size_t start, size_t end);
  bool PressedKey(const FilePageField::Key& key);
  bool PressedRowKey(int64_t index, winrt::Windows::System::VirtualKey key);
  bool GoToCell(int step);
  // The next row that can be written in, up or down.
  bool GoToRow(int64_t from, int step);
  void Choose(int64_t index);

  // ---- several rows that are selected (FilePageSelection.cpp) ----
  // A place in a row's words, 0 before and 1 behind a row that is one thing, -1 for its end.
  // The id is 0 for a row that isn't held: the file is asked for it.
  struct Spot {
    int64_t index = 0;
    int64_t rowId = 0;
    int64_t at = 0;

    bool operator==(const Spot&) const = default;
  };
  // from the place where it began to the one that moves
  struct Span {
    Spot from;
    Spot to;
  };
  struct Ends {
    int64_t startRowId = 0;
    int64_t start = 0;
    int64_t endRowId = 0;
    int64_t end = 0;
  };
  static Ends EndsOf(const FileCaller& file, const Span& span);
  void BuildSelection();
  Spot SpotAt(int64_t index, int64_t at) const;
  int64_t SizeOf(int64_t index) const;
  void Select(Spot from, Spot to);
  void SelectAll();
  void Unselect();
  // The row where it began may have moved, or gone.
  void KeepSelection();
  void DrawSelection(int64_t index, const urnet::FilePageRow& row, FileRowState& state) const;
  bool PressedSelectionKey(winrt::Windows::System::VirtualKey key);
  void TypedOver();
  // `text` in the place of what is selected, "" to take it out.
  void Replace(const std::string& text);
  void CopySelected(bool cuts);
  winrt::fire_and_forget PasteOver();
  std::vector<kit::Action> SelectionMenu();
  std::optional<Spot> SpotUnder(winrt::Windows::Foundation::Point inList) const;
  void Drag(winrt::Windows::Foundation::Point inScroller);
  // What a finger moves the two ends with.
  void BuildGrips();
  void PlaceGrips();

  // ---- the tools ----
  void Style(const std::string& style);
  void AskLinkAddress();
  void ShowLinkSheet();
  std::vector<kit::Action> KindMenu();
  std::vector<kit::Action> CellMenu(FilePlace at);
  std::vector<kit::Action> AddMenu();
  bool Has(const std::string& style) const;

  const FileHost host_;
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer scroller_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel column_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock tracked_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock kept_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ItemsRepeater list_;
  winrt::Windows::Foundation::Collections::IObservableVector<winrt::Windows::Foundation::IInspectable> items_{nullptr};
  std::function<void()> toolsChanged_;

  bool editable_ = false;
  std::string kindId_;
  urnet::FilePage page_;
  std::optional<urnet::FileFound> found_;
  int64_t revision_ = -1;
  int64_t foundRevision_ = 0;
  // the last place the file sent the person to
  std::optional<int64_t> focusRevision_;

  // the rows held, from `from_`
  int64_t from_ = 0;
  std::vector<urnet::FilePageRow> rows_;
  bool reading_ = false;
  bool again_ = false;
  bool asked_ = false;

  // the elements in use, by the row they draw, and those that wait
  std::map<int64_t, std::shared_ptr<FilePageRow>> shown_;
  std::vector<std::shared_ptr<FilePageRow>> free_;

  std::optional<Writing> writing_;
  // the row that the file sent the person to and that isn't read yet
  std::optional<std::pair<int64_t, size_t>> next_;
  bool waiting_ = false;
  std::wstring ahead_;
  std::tuple<int64_t, int64_t, int64_t, size_t, size_t> selected_{};
  std::optional<int64_t> chosenId_;

  std::optional<Span> span_;
  // nobody sees it: while several rows are selected it has the keyboard, so a letter that an
  // input method makes arrives whole
  winrt::Microsoft::UI::Xaml::Controls::TextBox catcher_{nullptr};
  bool composing_ = false;
  // where the pointer went down, and whether it has moved from there with its button held
  std::optional<Spot> dragFrom_;
  winrt::Windows::Foundation::Point dragStart_{};
  winrt::Windows::Foundation::Point dragAt_{};
  bool dragging_ = false;
  bool dragged_ = false;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer dragScrolls_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Canvas grips_;
  // whether a finger selected, so the two show
  bool byFinger_ = false;

  SheetSlot sheet_;
  bool linkOpen_ = false;
  std::string linkAddress_;
  std::map<std::string, FileImage> pictures_;
  std::map<std::string, std::vector<std::function<void(const FileImage&)>>> picturesAsked_;
};

}  // namespace urnw::sidecar::bot
