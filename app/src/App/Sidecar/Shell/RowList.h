// A controller's windowed list (the sdk's SidecarListWindow with its rows) in the
// kit's list, drawn as the kit's rows on the cards of their groups:
//
//   RowList<urnet::SidecarStoragePairingRow> devices_{
//       Loc("storage_pair_title"),
//       {.row = [this](const auto& device) { return RowOf(device); },
//        .group = [](const auto& device) { return device.group_id; },
//        .title = [](const auto& device) { return GroupTitle(device); }},
//       {.loadOlder = ..., .loadNewer = ...}};
//   devices_.Show(snapshot.list, snapshot.rows);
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
#include <utility>
#include <vector>

#include "Sidecar/Core/ListWindow.h"
#include "Sidecar/Kit/WindowedList.h"

namespace urnw::sidecar {

template <class RowT>
class RowList {
 public:
  struct Draws {
    std::function<kit::Row(const RowT&)> row;
    // rows of the screen's own in the place of the kit's, each drawn with At
    std::function<std::shared_ptr<kit::WindowRow>()> makeRow;
    // what a run of rows has in common, for a list with a card for each, and the
    // words over that card
    std::function<std::string(const RowT&)> group;
    std::function<kit::hstring(const RowT&)> title;
  };
  struct Asks {
    std::function<void()> loadOlder;
    std::function<void()> loadNewer;
    std::function<void(bool atNewest)> atNewest;
    std::function<void(const std::vector<std::string>& keys)> inSight;
    std::function<void(bool atEnd)> atEnd;
  };

  // `failedLine` stands where rows at an edge couldn't be read.
  RowList(const kit::hstring& name, const kit::hstring& failedLine, Draws draws, Asks asks,
          NewestAt newestAt = NewestAt::Start)
      : draws_(std::move(draws)),
        list_(kit::WindowedList::Make(newestAt,
                                      {.makeRow = draws_.makeRow ? draws_.makeRow
                                                                 : kit::KitWindowRows([this](size_t index) {
                                                                     return RowAt(index);
                                                                   }),
                                       .loadOlder = std::move(asks.loadOlder),
                                       .loadNewer = std::move(asks.loadNewer),
                                       .atNewest = std::move(asks.atNewest),
                                       .inSight = std::move(asks.inSight),
                                       .atEnd = std::move(asks.atEnd)},
                                      name, failedLine)) {}

  RowList(const RowList&) = delete;
  RowList& operator=(const RowList&) = delete;

  kit::FrameworkElement root() const { return list_->root(); }
  kit::WindowedList& view() { return *list_; }

  // A section of a few rows after the list's last, under `title`: it is there once
  // nothing older is left to load. Set it before Show.
  void SetTail(const kit::hstring& title, std::vector<kit::Row> rows) {
    tailTitle_ = title;
    tail_ = std::move(rows);
    ++tailVersion_;
  }

  // A snapshot's list and the rows that come with it.
  template <class List, class Rows>
  void Show(const std::optional<List>& list, const std::optional<Rows>& rows) {
    if (!list) return;
    window_.Apply(*list, rows);
    std::vector<kit::WindowedList::RowId> ids;
    ids.reserve(window_.rows().size());
    for (const auto& row : window_.rows()) {
      ids.push_back({.key = row->key,
                     .version = reinterpret_cast<uintptr_t>(row.get()),
                     .group = draws_.group ? draws_.group(*row) : std::string(),
                     .title = draws_.title ? draws_.title(*row) : kit::hstring{}});
    }
    if (!(list->has_older || list->older == "loading" || list->older == "failed")) {
      for (const auto& row : tail_) {
        ids.push_back({.key = row.key, .version = tailVersion_, .group = "tail", .title = tailTitle_});
      }
    }
    list_->Show(ids, {.hasMore = list->has_older || list->older == "loading", .failed = list->older == "failed"},
                {.hasMore = list->has_newer || list->newer == "loading", .failed = list->newer == "failed"});
  }
  void ShowHead(std::vector<kit::Item> items) {
    list_->ShowHead(std::move(items));
    list_->MarkInHead(marked_);
  }
  // Marks the row whose page is open beside the list, of the head's or its own.
  void Mark(const std::string& rowKey) {
    if (marked_ == rowKey) return;
    marked_ = rowKey;
    list_->MarkInHead(marked_);
    list_->RedrawRows();
  }
  // What the rows show beside their own values changed, such as which is acted on.
  void Redraw() { list_->RedrawRows(); }

  const RowT& At(size_t index) const { return *window_.rows()[index]; }
  // The row held under `key`, or null.
  const RowT* Find(const std::string& key) const {
    for (const auto& row : window_.rows()) {
      if (row->key == key) return row.get();
    }
    return nullptr;
  }
  size_t count() const { return window_.rows().size(); }

 private:
  kit::Row RowAt(size_t index) const {
    if (window_.rows().size() <= index) return tail_[index - window_.rows().size()];
    kit::Row row = draws_.row(At(index));
    if (!marked_.empty() && row.key == marked_) row.selected = true;
    return row;
  }

  const Draws draws_;
  std::string marked_;
  ListWindow<RowT> window_;
  kit::hstring tailTitle_;
  std::vector<kit::Row> tail_;
  uintptr_t tailVersion_ = 0;
  const std::shared_ptr<kit::WindowedList> list_;
};

}  // namespace urnw::sidecar
