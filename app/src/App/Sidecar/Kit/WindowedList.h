// A list that can outgrow memory: a thread, a mailbox, a log. Its controller in the
// sdk holds a window of rows and says how it changed (Core/ListWindow.h); this
// draws the rows in view, and
//
// - asks for the next older or newer rows as few are left before that edge, once
//   for each answer (ListEdges);
// - keeps the row being read in its place when rows come and go around it;
// - follows the newest row only while the person is at it, and tells the
//   controller when that changes, so it drops no row being read;
// - shows a row's outline at an edge with more to come, and where it failed the
//   sentence and Retry, which nothing presses by itself.
//
// A page's own parts stand over the rows and scroll with them (ShowHead). Rows of
// one group are one card, with the group's title over it (RowId). The names are the
// Linux app's (sidecar/WindowedList.hpp).
//
// Only the rows in view have elements, and one element draws one row after
// another. A row's key names it; its `version` changes when it is to be drawn
// again.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "Sidecar/Core/KeyedViews.h"
#include "Sidecar/Core/ListWindow.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::kit {

// Where a row stands.
struct RowPlace {
  // of the rows held
  size_t index = 0;
  size_t count = 0;
  // on the card of its group
  Place onCard = Place::Only;
  // over that card, on its first row; "" for none
  hstring title;

  bool operator==(const RowPlace&) const = default;
};

// A row's element, used again for other rows.
class WindowRow {
 public:
  virtual ~WindowRow() = default;
  virtual FrameworkElement root() const = 0;
  virtual void Show(const RowPlace& at) = 0;
  // Takes the keyboard's focus; false for a row with nothing to focus.
  virtual bool Focus() { return false; }
  // The row as a screen reader lists it. Without one it says the row's number twice.
  // A row that grows says what it is until it is whole, so that nothing is read out
  // for each word.
  virtual hstring Name() const = 0;
};

// The part of its group's card a row stands on, and over the first the group's
// title: the root of a WindowRow that draws `row` itself.
class CardRow {
 public:
  explicit CardRow(const FrameworkElement& row);
  FrameworkElement root() const { return root_; }
  void Show(const RowPlace& at);
  // Focuses the first control of the row.
  bool Focus() const;

 private:
  winrt::Microsoft::UI::Xaml::Controls::StackPanel root_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock title_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Border card_;
};

// Kit rows on the cards of their groups, drawn row by row.
std::function<std::shared_ptr<WindowRow>()> KitWindowRows(std::function<Row(size_t index)> rowAt);

class WindowedList : public std::enable_shared_from_this<WindowedList> {
 public:
  struct Callbacks {
    std::function<std::shared_ptr<WindowRow>()> makeRow;
    // safe to call again while one is under way, as the sdk's are
    std::function<void()> loadOlder;
    std::function<void()> loadNewer;
    // the person came to the newest row, or left it
    std::function<void(bool atNewest)> atNewest;
    // the rows in the person's view, each time they change: for read marks
    std::function<void(const std::vector<std::string>& keys)> inSight;
    // the end of the last row held came into view, or left it: a row can be taller than
    // the view
    std::function<void(bool atEnd)> atEnd;
  };

  // `name` says what the list is to a screen reader, and `failedLine` what it says
  // where rows at an edge could not be read.
  static std::shared_ptr<WindowedList> Make(NewestAt newestAt, Callbacks callbacks, const hstring& name,
                                            const hstring& failedLine);

  FrameworkElement root() const { return list_; }

  struct RowId {
    std::string key;
    // changes when the row is to be drawn again: the address ListWindow holds it
    // at, or a streamed row's own
    uint64_t version = 0;
    // a run of rows of one group is a card, and `title` its words, "" for none
    std::string group;
    hstring title;
  };
  // The state of one edge, as the sdk's SidecarListWindow says it.
  struct Edge {
    bool hasMore = false;
    bool failed = false;

    bool operator==(const Edge&) const = default;
  };
  // The rows held now, in order.
  void Show(const std::vector<RowId>& rows, Edge older, Edge newer);
  // A page's own parts over the rows: a search, filters, what the read shows. A part
  // keeps its view while its key stays, as in a Column. The person is at the newest
  // row of a list that starts with it while any of these show.
  void ShowHead(std::vector<Item> items);
  // Rows that don't fill the view stand at its foot, beside the field under a
  // conversation, and not at its top.
  void StandAtFoot();
  // Draws the rows in view again: something they show that is in no version changed.
  void RedrawRows();
  // Draws one row again, where it is in view: its text grew. It costs the same
  // however many rows there are, and `version` did not change for it.
  void RedrawRow(const std::string& key);
  // Marks a row of the head, as Column::Mark.
  void MarkInHead(const std::string& rowKey);

  // Takes the person to the newest row held, and follows from there.
  void GoToNewest();
  // Takes the person to the row, at the top of the view, and follows the newest no more
  // unless that is in view with it.
  void GoTo(const std::string& key);
  // Lays the rows shown last out now, for who can't wait to be told whether their end is in
  // view.
  void LayOut();
  // Gives a row in view, or one of the head's, the keyboard's focus; false where it is
  // not.
  bool Focus(const std::string& key);

 private:
  // what a row's element drew last
  struct Drawn {
    uint64_t version = 0;
    Place onCard = Place::Only;
    hstring title;
  };

  WindowedList(NewestAt newestAt, Callbacks callbacks, const hstring& failedLine)
      : newestAt_(newestAt),
        callbacks_(std::move(callbacks)),
        failedLine_(failedLine),
        edges_(newestAt, DefaultListWindowSettings()) {}

  void Build(const hstring& name);
  void OnLoaded();
  void OnContainer(const winrt::Microsoft::UI::Xaml::Controls::ContainerContentChangingEventArgs& args);
  void DrawRow(const winrt::Microsoft::UI::Xaml::Controls::Primitives::SelectorItem& container,
               size_t index);
  void DrawAgain(size_t index);
  std::shared_ptr<WindowRow> ViewOf(size_t index) const;
  void DrawEdges();
  FrameworkElement MakeEdge(const Edge& edge, const std::function<void()>& load) const;
  // The view moved, by the person or by its rows.
  void OnMoved(bool byPerson);
  void Follow();
  double DistanceToNewest() const;
  double HeadHeight() const;
  void SetHeadGap();
  void LookInSight(const ListViewport& view);

  const NewestAt newestAt_;
  const Callbacks callbacks_;
  const hstring failedLine_;
  ListEdges edges_;

  winrt::Microsoft::UI::Xaml::Controls::ListView list_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ItemsStackPanel panel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer scroller_{nullptr};
  // one number for each row: a list tells its items apart by their value, and a
  // row is drawn from its index
  winrt::Windows::Foundation::Collections::IObservableVector<winrt::Windows::Foundation::IInspectable>
      items_{nullptr};
  int64_t itemCount_ = 0;
  // each row as it is drawn, in the order of items_
  KeyedViews<Drawn> rows_;
  std::string firstKey_;
  // the elements by the container they stand in; XAML uses a container again, so
  // there are as many as fit the view and a little more
  std::unordered_map<void*, std::shared_ptr<WindowRow>> views_;
  // over the rows: the page's parts, then the edge
  std::shared_ptr<Column> head_;
  winrt::Microsoft::UI::Xaml::Controls::Border headEdge_;
  winrt::Microsoft::UI::Xaml::Controls::Border footEdge_;
  // how far into the head the person had scrolled, at the newest row
  double headOffset_ = 0;
  std::vector<std::string> inSight_;
  Edge older_;
  Edge newer_;
  bool edgesDrawn_ = false;
  bool atFoot_ = false;
  bool atNewest_ = true;
  bool atEnd_ = false;
};

}  // namespace urnw::sidecar::kit
