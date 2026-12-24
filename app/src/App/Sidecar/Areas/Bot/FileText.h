// The text of a file that is edited (DESIGN-UI.md T44), beside what a text box holds of
// it. The box writes the end of each line as one '\r', whatever the file has: "\n",
// "\r\n" or both. So a place in the one is not the same place in the other, and an edit
// goes back as the range of the file's own text that it changed. Every other line keeps
// the end it had.
//
// Portable, and tested by tools/sidecar-bot-tests.cpp. Places are counted in UTF-16, as
// the sdk counts them.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace urnw::sidecar::bot {

class FileText {
 public:
  // `text` in place of what is from `start` to `end`, of the file's own text.
  struct Edit {
    size_t start = 0;
    size_t end = 0;
    std::wstring text;
    bool operator==(const Edit&) const = default;
  };

  void Take(std::wstring_view file) {
    box_.clear();
    pairs_.clear();
    box_.reserve(file.size());
    lineEnd_ = L"\n";
    bool has = false;
    for (size_t at = 0; at < file.size(); ++at) {
      const bool isPair = file[at] == L'\r' && at + 1 < file.size() && file[at + 1] == L'\n';
      const bool isEnd = isPair || file[at] == L'\r' || file[at] == L'\n';
      if (isEnd && !std::exchange(has, true)) lineEnd_ = isPair ? L"\r\n" : std::wstring(1, file[at]);
      if (isPair) pairs_.push_back(box_.size());
      box_ += isEnd ? L'\r' : file[at];
      if (isPair) ++at;
    }
  }

  // What the text box shows.
  const std::wstring& box() const { return box_; }

  // A place of the box in the file, and back.
  size_t ToFile(size_t at) const {
    return at + static_cast<size_t>(std::ranges::lower_bound(pairs_, at) - pairs_.begin());
  }
  size_t ToBox(size_t at) const {
    // how many pairs of the file end by `at`
    size_t low = 0;
    size_t high = pairs_.size();
    while (low < high) {
      const size_t middle = (low + high) / 2;
      if (pairs_[middle] + middle + 2 <= at) {
        low = middle + 1;
      } else {
        high = middle;
      }
    }
    const size_t box = at - low;
    // between the two halves of a pair: before it
    return low < pairs_.size() && pairs_[low] < box ? pairs_[low] : std::min(box, box_.size());
  }

  // The box shows `next` now: what the person changed, or none. The two halves of a
  // character stay together.
  std::optional<Edit> Type(std::wstring_view next) {
    if (next == box_) return std::nullopt;
    const size_t most = std::min(box_.size(), next.size());
    size_t start = static_cast<size_t>(std::mismatch(box_.begin(), box_.begin() + static_cast<ptrdiff_t>(most),
                                                     next.begin()).first - box_.begin());
    if (0 < start && IsHigh(box_[start - 1])) --start;
    size_t same = 0;
    while (same < most - start && box_[box_.size() - 1 - same] == next[next.size() - 1 - same]) ++same;
    if (0 < same && IsLow(box_[box_.size() - same])) --same;
    const size_t end = box_.size() - same;
    const std::wstring_view typed = next.substr(start, next.size() - same - start);

    Edit edit{.start = ToFile(start), .end = ToFile(end), .text = {}};
    edit.text.reserve(typed.size());
    for (const wchar_t written : typed) {
      if (written == L'\r' || written == L'\n') {
        edit.text += lineEnd_;
      } else {
        edit.text += written;
      }
    }
    Move(start, end, typed);
    box_.assign(next);
    return edit;
  }

  // Where each line starts in the box, the empty last one with them.
  std::vector<size_t> LineStarts() const {
    std::vector<size_t> starts{0};
    for (size_t at = box_.find(L'\r'); at != std::wstring::npos; at = box_.find(L'\r', at + 1)) {
      starts.push_back(at + 1);
    }
    return starts;
  }

 private:
  // The pairs behind an edit of the box move with it, and new lines may bring more.
  void Move(size_t start, size_t end, std::wstring_view typed) {
    const auto first = std::ranges::lower_bound(pairs_, start);
    const auto last = std::ranges::lower_bound(pairs_, end);
    for (auto behind = last; behind != pairs_.end(); ++behind) *behind = *behind - (end - start) + typed.size();
    std::vector<size_t> added;
    for (size_t at = 0; at < typed.size() && lineEnd_.size() == 2; ++at) {
      if (typed[at] == L'\r' || typed[at] == L'\n') added.push_back(start + at);
    }
    pairs_.insert(pairs_.erase(first, last), added.begin(), added.end());
  }

  static bool IsHigh(wchar_t c) { return 0xD800 <= c && c <= 0xDBFF; }
  static bool IsLow(wchar_t c) { return 0xDC00 <= c && c <= 0xDFFF; }

  std::wstring box_;
  // where the box has one character for the file's two
  std::vector<size_t> pairs_;
  // what the file's first line ends with, which a new line gets
  std::wstring lineEnd_ = L"\n";
};

}  // namespace urnw::sidecar::bot
