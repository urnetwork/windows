// A file's own text to read and to edit (DESIGN-UI.md T44), with the number of each line
// beside it. A line that wraps has its number at its first part alone.
//
// The person's text is here, a moment ahead of the sdk: what they type goes to it as the
// range that changed (FileText.h), and the sdk's own text comes back only when it is
// another one, after an undo or a merge.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/FileText.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::bot {

class FileField : public std::enable_shared_from_this<FileField> {
 public:
  struct Acts {
    std::function<void(int64_t revision, const FileText::Edit& edit, size_t cursor)> typed;
    // the box's own undo would know nothing of a merge
    std::function<void(bool forward)> history;
  };
  static std::shared_ptr<FileField> Make(Acts acts);

  kit::FrameworkElement root() const { return root_; }
  // What a screen reader says it is.
  void SetName(const kit::hstring& name);
  // The sdk's text of `revision`, where it is not the one that is here.
  void Take(int64_t revision, const std::string& text, int64_t cursor);
  void SetEditable(bool editable);
  // Selects what was found at a place of the file and brings it into view.
  void Select(size_t at, size_t length);
  // Sends what an input method still composes too: before Save, Undo and Back.
  void Flush();
  void Focus();
  // Nothing of the file stays.
  void Clear();

 private:
  using TextBox = winrt::Microsoft::UI::Xaml::Controls::TextBox;

  explicit FileField(Acts acts);
  void Start();
  void OnText();
  // The top of a line in the box, and its height.
  winrt::Windows::Foundation::Rect PlaceOf(size_t line) const;
  // The numbers of the lines in view, where the text, the scroll or the size changed.
  void Number();

  const Acts acts_;
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  winrt::Microsoft::UI::Xaml::Controls::Canvas numbers_;
  TextBox text_;
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer scroller_{nullptr};
  FileText file_;
  std::vector<size_t> starts_{0};
  int64_t revision_ = -1;
  bool composing_ = false;

  struct Drawn {
    uint64_t text = 0;
    double offset = -1;
    double width = -1;
    double height = -1;
    double scale = -1;
    bool operator==(const Drawn&) const = default;
  };
  Drawn drawn_;
  uint64_t textCount_ = 0;
  winrt::Microsoft::UI::Xaml::FrameworkElement::LayoutUpdated_revoker laidOut_;
};

}  // namespace urnw::sidecar::bot
