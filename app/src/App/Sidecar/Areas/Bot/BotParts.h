// Small parts the Bot's run screens share: their look, a text that is being written, a
// few quiet lines, and what a review found.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Bot/ThreadRows.h"
#include "Sidecar/Kit/CodeText.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

// The kit's own, and with it a column's.
constexpr double kReadableWidth = kit::kReadableWidth;
constexpr double kEdge = kit::kSpaceL;
constexpr double kTight = kit::kSpaceS;
// under this a window leaves no room for more than what is read
constexpr double kLowHeight = 480;
// and under this none for a card over the thread whose actions stand under it
constexpr double kShortHeight = 640;

// The arrow that says there is more below, and goes there.
winrt::Microsoft::UI::Xaml::Controls::Button MakeDownButton(const hstring& name);

// `pixels` by the words that fit in them: half as many where text is twice as large.
double RoomFor(double pixels);
// How high that many lines of what is read stand at the person's text size.
double LinesHigh(int lines);

// Merges Bot.xaml into the app's resources, once.
void LoadLook();

void SetShown(const winrt::Microsoft::UI::Xaml::UIElement& element, bool shown);
// Sets `text` where it is another one: the same again would drop a selection. An empty
// one takes no room.
void SetWords(const winrt::Microsoft::UI::Xaml::Controls::TextBlock& block, const hstring& text);

// What the person typed, kept for the next controller: one is opened anew when the
// daemon comes back. Written on the UI thread and read on the worker.
class KeptText {
 public:
  void Set(const std::string& text) {
    std::scoped_lock lock(lock_);
    text_ = text;
  }
  std::string Get() const {
    std::scoped_lock lock(lock_);
    return text_;
  }

 private:
  mutable std::mutex lock_;
  std::string text_;
};

// Nobody can take a message there: what the page reads failed, or isn't for this person.
bool TakesNoMessage(const std::optional<urnet::SidecarReadState>& read);

// Its handlers do nothing once it is gone: an element may tell of a click a turn later.
class Lives {
 protected:
  template <class Handler>
  auto Living(Handler handler) const {
    return [alive = std::weak_ptr<bool>(alive_), handler = std::move(handler)](const auto&... args) {
      if (alive.lock()) handler(args...);
    };
  }

 private:
  const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

// The one button at a page's foot, which where the window is low stands as words in
// the page's bar: its foot would take a row of the few there are.
class PageAct : private Lives {
 public:
  explicit PageAct(kit::Page& page);
  // An action without a label is none.
  void Show(kit::Action action);

 private:
  void Place();

  kit::Page& page_;
  kit::Action action_;
  bool low_ = false;
};

// A text while it is being written: what comes is added to its last block, and only
// that one is measured again (GrowingBlocks). It can't be selected: a selection in a
// text that changes would not hold.
class GrowingText {
 public:
  kit::FrameworkElement root() const { return lines_; }
  void Show(const wchar_t* styleKey, const std::string& key, const ListText& text);
  void Clear();

 private:
  winrt::Microsoft::UI::Xaml::Controls::StackPanel lines_;
  std::wstring styleKey_;
  GrowingBlocks blocks_;
};

// One of a few lines that are drawn whole.
struct QuietLine {
  hstring text;
  kit::Tone tone = kit::Tone::Neutral;
  // what someone else wrote, which the person may copy
  bool selects = false;
  // a command or a file's lines
  bool code = false;
};
class QuietLines {
 public:
  QuietLines();
  kit::FrameworkElement root() const { return lines_; }
  void Show(const std::vector<QuietLine>& lines);
  // All of them, as a screen reader reads them.
  hstring Name() const;

 private:
  winrt::Microsoft::UI::Xaml::Controls::StackPanel lines_;
  // of those that are code, null for the others
  std::vector<std::shared_ptr<kit::CodeText>> codes_;
  std::vector<QuietLine> shown_;
};

// Why a reviewer refused something: each finding first, then what was checked and what
// the finding rests on. All of it wraps: the person decides by it.
template <class Reasons>
void AddFindings(std::vector<kit::Item>& items, const std::string& key, const Reasons& reasons) {
  int number = 0;
  for (const auto& reason : reasons) {
    const std::string at = key + "-reason-" + std::to_string(++number);
    if (!reason.finding.empty()) items.push_back({.key = at, .part = kit::Words{NameText(reason.finding)}});
    kit::Facts rests;
    if (!reason.criterion.empty()) {
      rests.facts.push_back({Loc("delivery_review_criterion"), NameText(reason.criterion)});
    }
    if (!reason.evidence.empty()) rests.facts.push_back({Loc("delivery_review_evidence"), NameText(reason.evidence)});
    items.push_back({.key = at + "-rests", .part = std::move(rests)});
  }
}

// A route's argument for a thing that takes more than one id to name: a run by its
// agent and itself, something it left open by those and its own key.
inline std::string ArgumentOf(std::initializer_list<std::string> ids) {
  std::string argument;
  for (const std::string& id : ids) argument += id + "\n";
  argument.pop_back();
  return argument;
}
// The ids of one, in their order; none for "".
inline std::vector<std::string> IdsOf(const std::string& argument) {
  std::vector<std::string> ids;
  for (size_t at = 0; at < argument.size();) {
    const size_t end = std::min(argument.find('\n', at), argument.size());
    ids.push_back(argument.substr(at, end - at));
    at = end + 1;
  }
  return ids;
}

// "3 failed", and "" for none.
inline hstring CountOf(std::string_view key, int64_t count) {
  return count <= 0 ? hstring{} : SayCount(key, count, CountIn(count));
}

// What is left open, as a number or by what it waits for, and whether this device keeps
// unsaved work. "" where there is nothing to check and nobody knows whether something
// else is left.
hstring LeftOpenWords(const urnet::SidecarLeftOpenSnapshot& open, bool byName);
// Nothing is open, and folders with unsaved work are left: their page is the one to open.
bool OnlyKeptWork(const urnet::SidecarLeftOpenSnapshot& open);

}  // namespace urnw::sidecar::bot
