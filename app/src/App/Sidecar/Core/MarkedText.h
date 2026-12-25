// The words of a line that were searched for, wherever the language puts them in it.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace urnw::sidecar {

struct MarkedRun {
  std::wstring text;
  bool marked = false;

  bool operator==(const MarkedRun&) const = default;
};

// `line` in pieces. `marks` are pairs of a start and an end in `words`, in UTF-16, and
// `words` stand in the line as they are; one that is out of range is passed over.
inline std::vector<MarkedRun> MarkedRuns(std::wstring_view line, std::wstring_view words,
                                         const std::vector<int64_t>& marks) {
  std::vector<MarkedRun> runs;
  size_t at = 0;
  const auto add = [&](size_t end, bool marked) {
    if (at < end) runs.push_back({std::wstring(line.substr(at, end - at)), marked});
    at = std::max(at, end);
  };
  // the name before them can hold the same words
  const size_t start = words.empty() ? std::wstring_view::npos : line.rfind(words);
  if (start != std::wstring_view::npos) {
    for (size_t i = 0; i + 1 < marks.size(); i += 2) {
      const int64_t from = marks[i];
      const int64_t to = marks[i + 1];
      if (from < 0 || to <= from || static_cast<int64_t>(words.size()) < to) continue;
      if (start + static_cast<size_t>(from) < at) continue;
      add(start + static_cast<size_t>(from), false);
      add(start + static_cast<size_t>(to), true);
    }
  }
  add(line.size(), false);
  return runs;
}

}  // namespace urnw::sidecar
