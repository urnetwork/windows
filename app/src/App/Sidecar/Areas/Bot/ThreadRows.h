// What a run's thread draws again for a snapshot, however long the thread is. The
// sdk's controller says what changed since the version held (Core/ListWindow.h); a
// word that streams in comes as one text edit, and here it leads to one row, and in
// that row to its last block of text:
//
//   const ThreadRows<Row>::Change change = rows.Apply(list, rows, texts);
//   if (change.rows) list.Show(every row);
//   for (size_t index : change.grown) list.RedrawRow(rows.rows()[index]->key);
//
// Also how the few lines of a folded text are found, and the room over a row.
//
// Pure and header-only: tools/sidecar-bot-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Sidecar/Core/ListWindow.h"

namespace urnw::sidecar::bot {

template <class Row>
class ThreadRows {
 public:
  struct Change {
    // rows came, went or changed, or an edge did: the list is given all of them, and
    // draws those that are new to it
    bool rows = false;
    // the rows held before whose text alone changed, by their place now
    std::vector<size_t> grown;
  };

  // `list`, `rows` and `texts` are a snapshot's, each absent where it says nothing.
  template <class List, class Rows, class Texts>
  Change Apply(const std::optional<List>& list, const Rows& rows, const Texts& texts) {
    Change change;
    if (!list) return change;
    const std::vector<ListSplice> splices = window_.Apply(*list, rows);
    texts_.Apply(list->reset, texts);
    const Edges edges{list->has_older, list->has_newer, list->older, list->newer};
    change.rows = !shown_ || !splices.empty() || !(edges == edges_);
    shown_ = true;
    edges_ = edges;
    if (!texts) return change;
    for (const auto& edit : *texts) {
      if (edit.drop) continue;
      const std::optional<size_t> index = IndexOf(edit.key);
      // a row that has just come is drawn with its text
      if (index && !IsNew(splices, *index)) change.grown.push_back(*index);
    }
    return change;
  }

  const std::vector<typename ListWindow<Row>::RowPtr>& rows() const { return window_.rows(); }
  const ListText& TextOf(const std::string& key) const { return texts_.TextOf(key); }

 private:
  struct Edges {
    bool hasOlder = false;
    bool hasNewer = false;
    std::string older;
    std::string newer;

    bool operator==(const Edges&) const = default;
  };

  // From the end: what is written now is there.
  std::optional<size_t> IndexOf(const std::string& key) const {
    const auto& held = window_.rows();
    for (size_t i = held.size(); 0 < i; --i) {
      if (held[i - 1]->key == key) return i - 1;
    }
    return std::nullopt;
  }

  // The splices come in the order of the rows, so each one's place is where its rows
  // stand in the end.
  static bool IsNew(const std::vector<ListSplice>& splices, size_t index) {
    for (const ListSplice& splice : splices) {
      if (splice.start <= index && index < splice.start + splice.added) return true;
    }
    return false;
  }

  ListWindow<Row> window_;
  ListTexts texts_;
  Edges edges_;
  bool shown_ = false;
};

// A text that is being written, in the blocks it is drawn in: one block is measured
// again for a new word, so a long answer costs no more than a short one. A block ends
// at a line's end, which is the break between two blocks, so the text reads as one.
class GrowingBlocks {
 public:
  struct Step {
    // what was drawn goes first
    bool anew = false;
    // the first goes on in the last block drawn, and each other one starts a block
    std::vector<std::string_view> blocks;
  };

  // `key` is the row's: one view draws one row after another. The blocks are good for
  // as long as `now` is.
  Step Next(const std::string& key, const ListText& now) {
    const TextGrowth::Step grown = growth_.Next(key, now);
    Step step;
    step.anew = grown.anew;
    if (grown.anew) lastByteCount_ = 0;
    std::string_view rest = grown.added;
    size_t from = 0;
    while (from < rest.size()) {
      const size_t line = rest.find('\n', from);
      if (line == std::string_view::npos) break;
      from = line + 1;
      if (lastByteCount_ + line < kBlockByteCount) continue;
      step.blocks.push_back(rest.substr(0, line));
      rest.remove_prefix(line + 1);
      lastByteCount_ = 0;
      from = 0;
    }
    step.blocks.push_back(rest);
    lastByteCount_ += rest.size();
    return step;
  }

  // the least a block has before a line's end closes it
  static constexpr size_t kBlockByteCount = 1'500;

 private:
  TextGrowth growth_;
  size_t lastByteCount_ = 0;
};

// The text without the space and the empty lines at its end.
inline std::string_view TrimmedEnd(std::string_view text) {
  const size_t last = text.find_last_not_of(" \t\r\n");
  return last == std::string_view::npos ? std::string_view{} : text.substr(0, last + 1);
}

// The first or the last `lineCount` lines of `text`, or none where that is all of it.
inline std::optional<std::string_view> FoldedLines(std::string_view text, int lineCount, bool fromEnd) {
  const std::string_view whole = TrimmedEnd(text);
  // where the line that was found last ends or starts
  size_t at = fromEnd ? whole.size() : 0;
  for (int i = 0; i < lineCount; ++i) {
    size_t line = std::string_view::npos;
    if (!fromEnd) {
      line = whole.find('\n', i == 0 ? 0 : at + 1);
    } else if (0 < at) {
      line = whole.rfind('\n', at - 1);
    }
    if (line == std::string_view::npos) return std::nullopt;
    at = line;
  }
  return fromEnd ? whole.substr(at + 1) : whole.substr(0, at);
}

// The room over a row: none where a text goes on from the row before, little over a
// line that belongs to what is above it, and more over the next thing.
struct RowGaps {
  double line = 0;
  double thing = 0;
};
inline RowGaps DefaultRowGaps() { return {.line = 8, .thing = 12}; }

template <class Row>
double GapOver(const Row& row, bool first, const RowGaps& gaps = DefaultRowGaps()) {
  if (first || row.continues) return 0;
  return row.status || row.line ? gaps.line : gaps.thing;
}

}  // namespace urnw::sidecar::bot
