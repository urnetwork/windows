// One row of a page as it is drawn (FilePage.h): words with their marks, a heading, an item
// of a list, a box to tick, code, a table, a picture, a line, and what is kept and not shown.
// The row that is written in has its field in the place of its words.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Windows.Foundation.h>

#include "Sidecar/Areas/Bot/FileDocumentParts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// Where in a page: a row from 0, and a cell of its table, -1 for the row itself.
struct FilePlace {
  int64_t index = -1;
  int64_t row = -1;
  int64_t column = -1;

  bool operator==(const FilePlace&) const = default;
};

struct FileRowActs {
  // the words were pressed, at a place of theirs; `extends` with Shift
  std::function<void(FilePlace at, winrt::Windows::Foundation::Point place, bool extends)> pressed;
  std::function<void(int64_t index, bool on)> checked;
  // an address in the file, by the person's own press
  std::function<void(const std::string& address)> follow;
  // The file's own picture of a key, now or once it was read; `then` doesn't run for one that
  // can't be drawn.
  std::function<void(const std::string& key, std::function<void(const FileImage&)> then)> picture;
  // what a second click on a cell offers
  std::function<std::vector<kit::Action>(FilePlace at)> menu;
  // a key while the row itself has the keyboard; true where the page answered it
  std::function<bool(int64_t index, winrt::Windows::System::VirtualKey key)> key;
};

// How a row stands on its page.
struct FileRowState {
  bool editable = false;
  // a picture, a line or the like that is chosen whole
  bool chosen = false;
  // what of its words is selected, none for -1; a row that is one thing is selected whole
  int64_t markedStart = -1;
  int64_t markedEnd = -1;
  bool marked = false;
  // where Find stands in the row, none for -1
  int64_t foundStart = -1;
  int64_t foundEnd = -1;
  FilePlace foundAt;
  // the field that stands in the place of the words of `fieldAt`
  FilePlace fieldAt;
  kit::FrameworkElement field{nullptr};
  // the field moves here from another element, or this one is drawn anew
  std::function<void()> moves;
};

class FilePageRow : public std::enable_shared_from_this<FilePageRow> {
 public:
  static std::shared_ptr<FilePageRow> Make(FileRowActs acts);

  winrt::Microsoft::UI::Xaml::Controls::ContentControl root() const { return root_; }
  int64_t index() const { return index_; }
  // Null for a row that wasn't read: it keeps about the room of one line. What stands here
  // already isn't drawn again, or each letter would take the keyboard from the field.
  void Show(int64_t index, const urnet::FilePageRow* row, const FileRowState& state);
  // The place in its words at a point of `root`: 0 before and 1 behind what is one thing. None
  // where its words are in the field.
  std::optional<int64_t> PlaceAt(winrt::Windows::Foundation::Point point) const;
  // Where a place in its words is seen, in `root`: a thin box as high as the line.
  winrt::Windows::Foundation::Rect BoxOf(int64_t place) const;
  // The same for a point of its words, as `pressed` has it.
  std::optional<int64_t> PlaceUnder(winrt::Windows::Foundation::Point inWords) const;
  // Nothing of the file stays in an element that waits to be used again.
  void Clear();

 private:
  using RichTextBlock = winrt::Microsoft::UI::Xaml::Controls::RichTextBlock;

  explicit FilePageRow(FileRowActs acts) : acts_(std::move(acts)) {}
  void Build();
  kit::FrameworkElement MakePart(const urnet::FilePageRow& row, const FileRowState& state);
  kit::FrameworkElement MakeWords(const std::string& text, const std::vector<urnet::FileMark>& marks, const wchar_t* styleKey,
                                  double size, bool bold, const std::string& alignId, FilePlace at,
                                  const FileRowState& state);
  kit::FrameworkElement MakeTable(const urnet::FilePageRow& row, const FileRowState& state);
  kit::FrameworkElement MakePicture(const urnet::FilePageRow& row);
  kit::FrameworkElement MakeKept(const std::string& id) const;

  const FileRowActs acts_;
  winrt::Microsoft::UI::Xaml::Controls::ContentControl root_;
  winrt::Microsoft::UI::Xaml::Controls::Border frame_;
  // the row's own words, and where each piece of them starts in its text
  struct Piece {
    winrt::Microsoft::UI::Xaml::Documents::Run run{nullptr};
    int64_t start = 0;
    int64_t size = 0;
  };
  RichTextBlock words_{nullptr};
  std::vector<Piece> pieces_;
  int64_t index_ = -1;
  // what was drawn last, without the words that the field has
  std::optional<urnet::FilePageRow> drawn_;
  FileRowState state_;
  // a link was pressed, so the same press writes nowhere
  const std::shared_ptr<bool> followed_ = std::make_shared<bool>(false);
};

// Whether a row's words are selected letter by letter. The others are selected whole.
bool IsFileRowOfWords(const std::string& kind);

// The size and the style of a row's letters, which its field takes over.
struct FileRowLook {
  const wchar_t* wordsStyleKey = L"BotFileRowTextStyle";
  const wchar_t* boxStyleKey = L"BotFileRowBoxStyle";
  double size = 0;
  bool bold = false;
};
FileRowLook FileRowLookOf(const urnet::FilePageRow& row);
// What a screen reader calls it, before its words: "Heading 2".
kit::hstring FileRowName(const std::string& kind, int64_t level);

}  // namespace urnw::sidecar::bot
