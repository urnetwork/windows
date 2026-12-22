// The rows and texts of a windowed list, as the sdk's controller gives them: a
// snapshot says what changed since the version held, as splices and appended
// text (plan/VC-BASE.md), and this applies them. The controller keeps the window,
// its order and its bounds. Also when the person has come near enough to an edge
// to ask for more, and whether the list stands at its newest row.
//
// A row that no edit names stays the same object, so its element, its focus and
// its place stay too.
//
// Pure and header-only: tools/sidecar-core-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace urnw::sidecar {

// One change to the rows drawn: `removed` rows go at `start`, then `added` rows
// come in there.
struct ListSplice {
  size_t start = 0;
  size_t removed = 0;
  size_t added = 0;

  bool operator==(const ListSplice&) const = default;
};

template <class Row>
class ListWindow {
 public:
  using RowPtr = std::shared_ptr<const Row>;

  const std::vector<RowPtr>& rows() const { return rows_; }

  // Applies a snapshot's List and Rows, and says what the list control must do,
  // in order. `list` is the sdk's SidecarListWindow and `rows` its optional list
  // of rows.
  template <class List, class Rows>
  std::vector<ListSplice> Apply(const List& list, const Rows& rows) {
    std::vector<ListSplice> splices;
    if (list.reset && !rows_.empty()) {
      splices.push_back({0, rows_.size(), 0});
      rows_.clear();
    }
    if (!list.edits) return splices;
    const size_t rowCount = rows ? rows->size() : 0;
    size_t next = 0;
    for (const auto& edit : *list.edits) {
      // an edit out of range is the controller's fault, and must not become a
      // write out of range here
      const size_t start = std::min(Count(edit.start), rows_.size());
      const size_t removed = std::min(Count(edit.removed), rows_.size() - start);
      const size_t added = std::min(Count(edit.added), rowCount - next);
      std::vector<RowPtr> incoming;
      incoming.reserve(added);
      for (size_t i = 0; i < added; ++i) {
        incoming.push_back(std::make_shared<const Row>((*rows)[next + i]));
      }
      const auto at = rows_.begin() + static_cast<std::ptrdiff_t>(start);
      rows_.insert(rows_.erase(at, at + static_cast<std::ptrdiff_t>(removed)),
                   std::make_move_iterator(incoming.begin()),
                   std::make_move_iterator(incoming.end()));
      next += added;
      splices.push_back({start, removed, added});
    }
    return splices;
  }

 private:
  template <class Number>
  static size_t Count(Number number) {
    return number < 0 ? 0 : static_cast<size_t>(number);
  }

  std::vector<RowPtr> rows_;
};

// The streamed texts of the rows held, by row key.
class ListTexts {
 public:
  const std::string& TextOf(const std::string& key) const {
    static const std::string kNone;
    const auto found = texts_.find(key);
    return found == texts_.end() ? kNone : found->second;
  }

  // Applies a snapshot's Texts, the sdk's optional list of text edits. `reset` is
  // its List's. A piece that is appended copies nothing already held.
  template <class Edits>
  void Apply(bool reset, const Edits& edits) {
    if (reset) texts_.clear();
    if (!edits) return;
    for (const auto& edit : *edits) {
      if (edit.drop) {
        texts_.erase(edit.key);
      } else if (edit.append) {
        texts_[edit.key] += edit.text;
      } else {
        texts_[edit.key] = edit.text;
      }
    }
  }

 private:
  std::unordered_map<std::string, std::string> texts_;
};

// Where the newest rows are: a conversation ends with them, a mailbox starts
// with them.
enum class NewestAt { Start, End };

struct ListWindowSettings {
  // more are asked for once this many rows or fewer are left before an edge
  int edgeRowCount = 0;
};

inline ListWindowSettings DefaultListWindowSettings() { return {.edgeRowCount = 10}; }

// What the list shows now.
struct ListViewport {
  int firstVisibleIndex = 0;
  int lastVisibleIndex = -1;
  // of the rows held
  int rowCount = 0;
  std::string firstKey;
  std::string lastKey;
  bool hasOlder = false;
  bool hasNewer = false;
};

struct ListAsk {
  bool older = false;
  bool newer = false;

  bool operator==(const ListAsk&) const = default;
};

class ListEdges {
 public:
  ListEdges(NewestAt newestAt, const ListWindowSettings& settings)
      : newestAt_(newestAt), settings_(settings) {}

  // The list was scrolled, or its rows changed. Each edge is asked for once
  // while its outermost row stays the same, so a scroll that reports every pixel
  // calls the sdk once, and rows that came and leave the edge near ask again.
  ListAsk OnViewport(const ListViewport& view) {
    if (view.rowCount == 0 || view.lastVisibleIndex < view.firstVisibleIndex) return {};
    const bool nearStart = view.firstVisibleIndex <= settings_.edgeRowCount;
    const bool nearEnd = view.rowCount - 1 - view.lastVisibleIndex <= settings_.edgeRowCount;
    const bool newestAtEnd = newestAt_ == NewestAt::End;
    ListAsk ask;
    if (Due(nearStart, newestAtEnd ? view.hasOlder : view.hasNewer, view.firstKey, askedStart_)) {
      (newestAtEnd ? ask.older : ask.newer) = true;
    }
    if (Due(nearEnd, newestAtEnd ? view.hasNewer : view.hasOlder, view.lastKey, askedEnd_)) {
      (newestAtEnd ? ask.newer : ask.older) = true;
    }
    return ask;
  }

  // Whether the newest row there is stands in view: the one place from which the
  // list follows what arrives.
  bool AtNewest(const ListViewport& view) const {
    if (view.hasNewer || view.rowCount == 0) return false;
    return newestAt_ == NewestAt::End ? view.rowCount - 1 <= view.lastVisibleIndex
                                      : view.firstVisibleIndex == 0;
  }

 private:
  static bool Due(bool atEdge, bool more, const std::string& edgeKey, std::string& asked) {
    if (!atEdge) asked.clear();
    if (!atEdge || !more || asked == edgeKey) return false;
    asked = edgeKey;
    return true;
  }

  const NewestAt newestAt_;
  const ListWindowSettings settings_;
  // the edge's outermost row when it was last asked for, "" when it was not
  std::string askedStart_;
  std::string askedEnd_;
};

}  // namespace urnw::sidecar
