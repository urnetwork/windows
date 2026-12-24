// What an agent asks for, as text that scrolls over the buttons which decide it (decisions
// 1155 and 1156). Where it goes on under the edge, "More below" stands over its last lines
// and goes to its end, and what agrees stays off until the end of the request was in view.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Core/EndSeen.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar {

class ReadThrough {
 public:
  // What the text stands on, whose fill "More below" has.
  enum class On { Page, Card, Sheet };

  // `text` holds what is asked. `seen` runs when its end came into view: the buttons are
  // drawn again then.
  ReadThrough(const winrt::Microsoft::UI::Xaml::Controls::ScrollViewer& text, std::function<void()> seen,
              On on = On::Page);
  ReadThrough(const ReadThrough&) = delete;
  ReadThrough& operator=(const ReadThrough&) = delete;

  // The text with its edge, to stand where the text would.
  kit::FrameworkElement root() const { return root_; }
  // Once the text is drawn: which request it is, by all that it says, but not by what the
  // person sets on it. Another than before starts at its top.
  void Ask(const std::string& request);
  // Nothing is asked: the text scrolls as any other, with no edge.
  void Rest();
  // The first part that is no longer what is asked, such as ids for support; null for
  // none, and the request goes to the end of the text.
  void EndsBefore(std::function<kit::FrameworkElement()> part) { rest_ = std::move(part); }
  // Or the last part of it, such as the recommended answer that others follow.
  void EndsWith(std::function<kit::FrameworkElement()> part) { last_ = std::move(part); }
  // Turns off what agrees to the request, while it isn't due.
  void Hold(std::vector<kit::Action>& actions) const;
  void Hold(std::vector<kit::Row>& rows) const;

 private:
  // How far down the request goes.
  double End() const;
  // How far down it is in sight: "More below" is as high as it has to be to cut no line.
  double Edge() const;
  // False where "More below" just came up and has to be laid out first.
  bool Look();
  // Once the layout is done: where the texts stand, and then the edge.
  void Lay();

  // A text, from the top of all that scrolls.
  struct Text {
    winrt::Microsoft::UI::Xaml::Controls::TextBlock block{nullptr};
    TextSpan at;
  };

  const winrt::Microsoft::UI::Xaml::Controls::ScrollViewer text_;
  const std::function<void()> seen_;
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  winrt::Microsoft::UI::Xaml::Controls::Button more_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock words_;
  std::function<kit::FrameworkElement()> rest_;
  std::function<kit::FrameworkElement()> last_;
  EndSeen end_;
  std::vector<Text> texts_;
  bool asked_ = false;  // and not drawn yet
  winrt::Microsoft::UI::Xaml::FrameworkElement::LayoutUpdated_revoker drawn_;
  const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

}  // namespace urnw::sidecar
