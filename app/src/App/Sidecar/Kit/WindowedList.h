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

// A row's element, used again for other rows.
class WindowRow {
 public:
  virtual ~WindowRow() = default;
  virtual FrameworkElement root() const = 0;
  // Draws the row now at `index` of the window, of `count` held.
  virtual void Show(size_t index, size_t count) = 0;
};

// Kit rows on one card, drawn row by row.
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
  };
  // The state of one edge, as the sdk's SidecarListWindow says it.
  struct Edge {
    bool hasMore = false;
    bool failed = false;

    bool operator==(const Edge&) const = default;
  };
  // The rows held now, in order.
  void Show(const std::vector<RowId>& rows, Edge older, Edge newer);

  // Takes the person to the newest row held, and follows from there.
  void GoToNewest();
  void GoTo(const std::string& key);

 private:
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
  void DrawEdges();
  FrameworkElement MakeEdge(const Edge& edge, const std::function<void()>& load) const;
  // The view moved, by the person or by its rows.
  void OnMoved(bool byPerson);
  void Follow();
  double DistanceToNewest() const;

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
  // each row's version as it is drawn, in the order of items_
  KeyedViews<uint64_t> rows_;
  // the elements by the container they stand in; XAML uses a container again, so
  // there are as many as fit the view and a little more
  std::unordered_map<void*, std::shared_ptr<WindowRow>> views_;
  Edge older_;
  Edge newer_;
  bool edgesDrawn_ = false;
  bool atNewest_ = true;
};

}  // namespace urnw::sidecar::kit
