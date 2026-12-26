// The connect page's Optimize row (OptimizePresentation.h says what it draws):
// one quiet line under the status headline, a mark and a text, the whole of it
// the button while a tap starts a run. Its box is there in every state, empty
// or not, as high as the line at the user's text size, so the page around it
// never moves; what it shows changes in place, with no animation of its own.
// Built in code, not markup: a new x:Name is a stale-object startup crash
// without a full .obj wipe. UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "OptimizePresentation.h"

namespace urnw {

class OptimizeRow {
 public:
  // `onTap`: a tap where the sdk takes one, starts a run
  explicit OptimizeRow(std::function<void()> onTap);

  winrt::Microsoft::UI::Xaml::Controls::Button root() const { return line_; }

  // Draws the sdk's snapshot and tells a screen reader what the user should
  // hear of the change (optimize::Announces).
  void Apply(optimize::Snapshot const& snapshot);
  // The words again in the language in force.
  void ApplyStrings();

  // A line of the status block that keeps its box while it has nothing to
  // say: drawn, hit, focused and read only while `shows`.
  static void SetLineShows(winrt::Microsoft::UI::Xaml::Controls::Button const& line, bool shows);

 private:
  void Draw();

  winrt::Microsoft::UI::Xaml::Controls::Button line_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Grid markBox_{nullptr};
  winrt::Microsoft::UI::Xaml::UIElement icon_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ProgressRing ring_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock text_{nullptr};
  optimize::Snapshot snapshot_;
  bool tapped_ = false;  // a tap here not answered yet, for what is announced
  optimize::Mark mark_ = optimize::Mark::None;
};

}  // namespace urnw
