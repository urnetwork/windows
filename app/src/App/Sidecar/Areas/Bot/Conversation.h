// The shape of a run (T1), which a session joined from another device takes too (T9):
// what names it, its thread, what waits on the person, and under that what is typed.
// What waits scrolls by itself and takes at most half of the window, so what is typed
// and what it answers stay in view.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/RunCards.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::bot {

class Conversation : private Lives {
 public:
  // `page` is the page it stands in, whose size decides. `resized` runs when that
  // changed, and once at the start.
  Conversation(const kit::FrameworkElement& page, const kit::FrameworkElement& thread,
               const kit::FrameworkElement& composer, std::function<void()> resized);

  kit::FrameworkElement root() const { return root_; }
  // Over the thread, in this order.
  void AddOver(const kit::FrameworkElement& element) { over_.Children().Append(element); }
  // What heads the run under those, such as its deadline. In a low window it stands over
  // the field, and where something waits there, both it and what is over the thread stand
  // under that.
  void ShowLead(std::vector<kit::Item> items);
  void ShowWaiting(const std::vector<WaitingCard>& cards);
  // The lines between what waits and what is typed. Both take a share of the page and
  // scroll in it, so what is typed stays in sight in a low window or with large text.
  void ShowFoot(std::vector<kit::Item> items);
  void ShowComposer(bool shows);

  // The window is too low for the head, the deadline and what is typed together, by the
  // person's text size too.
  bool low() const { return low_; }
  // Not that low, and still without room for a card and its actions over the thread.
  bool isShort() const { return short_; }
  double width() const { return width_; }

 private:
  void Resize();
  void Place();
  void Fit();
  // Whether the parts that scroll outside a card go on under their edge.
  void ShowCuts();

  const kit::FrameworkElement page_;
  const std::function<void()> resized_;
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  // what stands over the thread: over_ and the lead, each where Place puts it
  winrt::Microsoft::UI::Xaml::Controls::Border topSide_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel over_;
  winrt::Microsoft::UI::Xaml::Controls::Border overTop_;
  winrt::Microsoft::UI::Xaml::Controls::Border leadOver_;
  const std::shared_ptr<kit::Column> lead_ = kit::Column::MakeHead();
  bool hasLead_ = false;
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer waiting_;
  // each of the two with the fade over its lower edge
  winrt::Microsoft::UI::Xaml::Controls::Grid waitingSide_;
  winrt::Microsoft::UI::Xaml::Controls::Border waitingCut_;
  winrt::Microsoft::UI::Xaml::Controls::Grid footSide_;
  winrt::Microsoft::UI::Xaml::Controls::Border footCut_;
  winrt::Microsoft::UI::Xaml::Controls::Border leadWaiting_;
  winrt::Microsoft::UI::Xaml::Controls::Border overWaiting_;
  WaitingCards cards_;
  bool hasCards_ = false;
  bool hasMoreCards_ = false;
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer footView_;
  const std::shared_ptr<kit::Column> foot_ = kit::Column::MakeHead();
  bool hasFoot_ = false;
  const kit::FrameworkElement composer_;
  double width_ = 0;
  bool low_ = false;
  bool short_ = false;
};

// The one sheet a screen shows of those it has. What is wanted is the snapshot's to
// say, or the person's, and it is said again with each change.
class OneSheet {
 public:
  using Make = std::function<SheetParts(const std::string& sheet)>;
  // `left` runs when the person closed `sheet`, or when it could not be shown.
  OneSheet(Make make, std::function<void(const std::string& sheet)> left)
      : make_(std::move(make)), left_(std::move(left)) {}

  // Opens the one that is wanted, draws the one that is open, and closes one that no
  // longer is. "" for none.
  void Show(const kit::FrameworkElement& over, const ScreenContext& context, const std::string& wanted);

 private:
  const Make make_;
  const std::function<void(const std::string& sheet)> left_;
  std::string open_;
  // the one the person closed last, while the snapshot that says so is still to come
  std::string closed_;
  SheetSlot slot_;
};

// Words that came of an act, with a button that takes them away. A screen reader says
// them when they come.
kit::Item NoticeItem(std::string key, const hstring& text, kit::Tone tone, std::function<void()> dismiss);

// One line of the person's own words, cut at its end.
kit::Item LineItem(std::string key, const hstring& text);

}  // namespace urnw::sidecar::bot
