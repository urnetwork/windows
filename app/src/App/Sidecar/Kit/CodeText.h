// The exact text a person decides on, copies or types: a command, a path, a key, what
// an agent wants to send. It goes on in a next line where Core/CodeLines.h says. A line
// that goes on has a small arrow at its end, and where a word goes on the next line
// begins with one. The arrows are drawn in the margin beside root(), kCodeMargin wide:
// they are no part of what is selected, copied or read aloud, which is the text itself. A
// tab is drawn as spaces up to its stop, and copied as the tab it is.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>

#include "Sidecar/Core/CodeLines.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::kit {

// What a caller leaves free at each side, as KitCodeStyle does.
inline constexpr double kCodeMargin = kSpaceM;

class CodeText : public std::enable_shared_from_this<CodeText> {
 public:
  // A TextBlock's style whose font has one width. Where it lets a person select, the text
  // can be copied. Without an alignment by its content, as a row's title, the text stands
  // where the page's lines begin.
  static std::shared_ptr<CodeText> Make(const wchar_t* styleKey = L"KitCodeTextStyle");
  FrameworkElement root() const { return root_; }
  // What a screen reader reads.
  FrameworkElement words() const { return words_; }
  void Show(const hstring& text);
  hstring text() const { return text_; }

 private:
  using TextBlock = winrt::Microsoft::UI::Xaml::Controls::TextBlock;

  explicit CodeText(const wchar_t* styleKey);
  void Break();
  std::wstring DrawnOf(const CodeLine& line) const;
  size_t SpacesOf(size_t tab) const;
  void Mark();
  void CopySelected();
  size_t PlaceOf(const winrt::Microsoft::UI::Xaml::Documents::TextPointer& at) const;

  const wchar_t* const styleKey_;
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  TextBlock words_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Canvas arrows_;
  hstring text_;
  // of text_, at the text scale they were measured with
  std::vector<double> widths_;
  double column_ = 0;
  double scale_ = 0;
  std::vector<CodeLine> lines_;
  std::vector<winrt::Microsoft::UI::Xaml::Documents::Run> runs_;
  bool atPageStart_ = false;
  bool marking_ = false;
  winrt::Microsoft::UI::Xaml::FrameworkElement::LayoutUpdated_revoker laidOut_;
};

}  // namespace urnw::sidecar::kit
