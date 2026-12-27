// The one row, or the one cell, of a page that the person writes in (FilePage.h). It shows the
// row's text with its marks, sends what was typed as the range that changed, and gives the
// keys that are the page's to it: Return, Tab, and those that leave the row at its edges.
//
// The person's text is here, a moment ahead of the file's: what comes back takes its place
// only where it is another one.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.System.h>

#include "Sidecar/Core/FileDocumentPlaces.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

class FilePageField : public std::enable_shared_from_this<FilePageField> {
 public:
  struct Key {
    winrt::Windows::System::VirtualKey key{};
    bool control = false;
    bool shift = false;
    // what is selected in the row's text
    size_t start = 0;
    size_t end = 0;
    size_t size = 0;
    // no line of the row stands over the one of the cursor, or under it
    bool onFirstLine = false;
    bool onLastLine = false;
  };
  struct Acts {
    std::function<void(const FileRowEdit& edit)> typed;
    std::function<void(size_t start, size_t end)> selected;
    // true where the page answers the key
    std::function<bool(const Key& key)> pressed;
    // text of several lines, which makes rows
    std::function<void(size_t start, size_t end, std::wstring text)> pasted;
    // what was typed while the page waits for the next row
    std::function<void(wchar_t letter)> ahead;
  };
  struct Look {
    const wchar_t* styleKey = L"BotFileRowBoxStyle";
    double size = 0;
    bool bold = false;
    std::string alignId;
    kit::hstring name;
  };

  static std::shared_ptr<FilePageField> Make(Acts acts, const Look& look);

  kit::FrameworkElement root() const { return box_; }
  // The file's text and its marks, where they are not what stands here.
  void Take(const std::string& text, const std::vector<urnet::FileMark>& marks);
  const std::wstring& text() const { return text_; }
  // The cursor there once it is laid out, with the keyboard.
  void Start(size_t start, size_t end);
  void StartAt(winrt::Windows::Foundation::Point place);
  // It is about to stand in another element: the keyboard and the selection come with it.
  void Keep();
  // As if it was typed at the cursor.
  void Type(const std::wstring& text);
  // The next row is on its way: letters go to it.
  void SetWaiting(bool waiting);
  // Sends what an input method still composes too.
  void Flush();

 private:
  explicit FilePageField(Acts acts) : acts_(std::move(acts)) {}
  void Build(const Look& look);
  std::wstring Shown() const;
  void OnText();
  void OnSelected();
  void OnKey(const winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs& args);
  winrt::fire_and_forget Paste();
  void Mark(const std::vector<urnet::FileMark>& marks);
  void Place();
  double LineOf(int32_t at) const;

  const Acts acts_;
  winrt::Microsoft::UI::Xaml::Controls::RichEditBox box_{nullptr};
  // of the file, in the letters of the box
  std::wstring text_;
  std::vector<urnet::FileMark> marks_;
  bool marked_ = false;
  bool composing_ = false;
  bool waiting_ = false;
  // it writes the file's text itself
  bool taking_ = false;
  std::optional<std::pair<size_t, size_t>> place_;
  std::optional<winrt::Windows::Foundation::Point> placeAt_;
};

}  // namespace urnw::sidecar::bot
