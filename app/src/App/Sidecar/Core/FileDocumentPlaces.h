// Where things of a file stand that is more than plain text (DESIGN-UI.md T43 to T46): the
// pieces of a row's text by its marks, what the person typed in a row, a sheet's columns and
// rows on the screen, a stroke as the sdk takes it, and a picture that was turned.
//
// Portable, and tested by tools/sidecar-file-tests.cpp. Places in a text are counted in
// UTF-16, as the sdk counts them.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace urnw::sidecar {

// ---- a row's text --------------------------------------------------------------

// A piece of a text that looks the same from its start to its end.
struct FileRun {
  size_t start = 0;
  size_t end = 0;
  bool bold = false;
  bool italic = false;
  bool strike = false;
  bool underline = false;
  bool code = false;
  bool picture = false;
  bool kept = false;
  // the mark that is a link or a picture, by its place among them; -1 for none
  int target = -1;

  bool operator==(const FileRun&) const = default;
};

// The pieces of a text of `size`, in order and without a gap. A mark that is out of range is
// cut to it.
template <class Mark>
std::vector<FileRun> FileRunsOf(size_t size, const std::vector<Mark>& marks) {
  const auto within = [most = static_cast<int64_t>(size)](int64_t at) {
    return static_cast<size_t>(std::clamp<int64_t>(at, 0, most));
  };
  std::vector<size_t> edges{0, size};
  for (const Mark& mark : marks) {
    if (mark.end <= mark.start) continue;
    edges.push_back(within(mark.start));
    edges.push_back(within(mark.end));
  }
  std::ranges::sort(edges);
  edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
  std::vector<FileRun> runs;
  for (size_t i = 0; i + 1 < edges.size(); ++i) {
    FileRun run{.start = edges[i], .end = edges[i + 1]};
    for (size_t at = 0; at < marks.size(); ++at) {
      const Mark& mark = marks[at];
      if (mark.end <= mark.start || run.start < within(mark.start) || within(mark.end) < run.end) continue;
      const std::string_view kind = mark.kind_id;
      if (kind == "bold") run.bold = true;
      if (kind == "italic") run.italic = true;
      if (kind == "strike") run.strike = true;
      if (kind == "underline") run.underline = true;
      if (kind == "code") run.code = true;
      if (kind == "picture") run.picture = true;
      if (kind == "kept") run.kept = true;
      if ((kind == "link" || kind == "picture") && !mark.target.empty()) run.target = static_cast<int>(at);
    }
    runs.push_back(run);
  }
  return runs;
}

// The letter that stands for a picture or for what isn't shown, and what a text box shows
// for it: the box takes the letter itself for a thing of its own.
inline constexpr wchar_t kFileObject = 0xFFFC;
inline constexpr wchar_t kFileObjectShown = 0x25A3;

// A row's text as the rich text box writes it, and what was typed there as the file has it.
// Both are as long as each other: a line that goes on in the same row is one letter in each.
inline std::wstring FileRowToBox(std::wstring_view text) {
  std::wstring box(text);
  for (wchar_t& c : box) {
    if (c == 0x2028) c = L'\v';
    if (c == kFileObject) c = kFileObjectShown;
  }
  return box;
}
inline std::wstring FileRowFromBox(std::wstring_view typed) {
  std::wstring text(typed);
  for (wchar_t& c : text) {
    if (c == L'\v') c = 0x2028;
    if (c == L'\r') c = L'\n';
  }
  return text;
}
// Copied text with one letter for each line's end.
inline std::wstring FileOneLineEnd(std::wstring_view text) {
  std::wstring made;
  made.reserve(text.size());
  for (size_t at = 0; at < text.size(); ++at) {
    if (text[at] == L'\r') {
      made += L'\n';
      if (at + 1 < text.size() && text[at + 1] == L'\n') ++at;
    } else {
      made += text[at];
    }
  }
  return made;
}

// What a row's text is on the clipboard: its own lines end as any do, and what stands for a
// picture is no letter.
inline std::wstring FileRowCopied(std::wstring_view text) {
  std::wstring made;
  made.reserve(text.size());
  for (const wchar_t c : text) {
    if (c == 0x2028) {
      made += L"\r\n";
    } else if (c != kFileObject) {
      made += c;
    }
  }
  return made;
}

struct FileRowEdit {
  size_t start = 0;
  size_t end = 0;
  std::wstring text;

  bool operator==(const FileRowEdit&) const = default;
};
// What makes `after` of `before`: the range of `before` that went, and what came in its
// place. None where they are the same. The two halves of a character stay together.
inline std::optional<FileRowEdit> FileRowEditOf(std::wstring_view before, std::wstring_view after) {
  if (before == after) return std::nullopt;
  const auto isHigh = [](wchar_t c) { return 0xD800 <= c && c <= 0xDBFF; };
  const auto isLow = [](wchar_t c) { return 0xDC00 <= c && c <= 0xDFFF; };
  const size_t most = std::min(before.size(), after.size());
  size_t start = 0;
  while (start < most && before[start] == after[start]) ++start;
  if (0 < start && isHigh(before[start - 1])) --start;
  size_t same = 0;
  while (same < most - start && before[before.size() - 1 - same] == after[after.size() - 1 - same]) ++same;
  if (0 < same && isLow(before[before.size() - same])) --same;
  return FileRowEdit{start, before.size() - same, std::wstring(after.substr(start, after.size() - same - start))};
}

// ---- lines that are drawn ------------------------------------------------------

// The next place in a row's text before or after `at`: never within one letter.
inline size_t FileStepBack(std::wstring_view text, size_t at) {
  if (at == 0) return 0;
  --at;
  return 0 < at && (text[at] & 0xFC00) == 0xDC00 && (text[at - 1] & 0xFC00) == 0xD800 ? at - 1 : at;
}
inline size_t FileStepOn(std::wstring_view text, size_t at) {
  if (text.size() <= at) return text.size();
  return at + 1 < text.size() && (text[at] & 0xFC00) == 0xD800 && (text[at + 1] & 0xFC00) == 0xDC00 ? at + 2 : at + 1;
}
// The same by whole words, with the spaces behind them.
inline bool IsFileSpace(wchar_t c) { return c == L' ' || c == L'\t' || c == 0xA0 || c == 0x2028; }
inline size_t FileWordBack(std::wstring_view text, size_t at) {
  while (0 < at && IsFileSpace(text[at - 1])) --at;
  while (0 < at && !IsFileSpace(text[at - 1])) --at;
  return at;
}
inline size_t FileWordOn(std::wstring_view text, size_t at) {
  while (at < text.size() && !IsFileSpace(text[at])) ++at;
  while (at < text.size() && IsFileSpace(text[at])) ++at;
  return at;
}
// The word that `at` stands in or beside, from its start to its end; both `at` for none.
inline std::pair<size_t, size_t> FileWordAt(std::wstring_view text, size_t at) {
  at = std::min(at, text.size());
  size_t start = at;
  size_t end = at;
  while (0 < start && !IsFileSpace(text[start - 1])) --start;
  while (end < text.size() && !IsFileSpace(text[end])) ++end;
  return {start, end};
}

// Where the first `letters` letters of a UTF-8 text end: never within one.
inline size_t FileOffsetOf(std::string_view text, size_t letters) {
  size_t at = 0;
  while (at < text.size() && letters != 0) {
    ++at;
    while (at < text.size() && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80) ++at;
    --letters;
  }
  return at;
}

struct FilePoint {
  double x = 0;
  double y = 0;

  bool operator==(const FilePoint&) const = default;
};

// "12,30 14,31;8,2 9,2": a place after the other, and ";" between two strokes. In whole
// numbers, or with hundredths, which every language writes with a dot here.
inline std::string FilePointsText(const std::vector<std::vector<FilePoint>>& strokes, bool hundredths) {
  const auto number = [hundredths](double value) {
    int64_t parts = std::llround(value * (hundredths ? 100 : 1));
    std::string text = parts < 0 ? "-" : "";
    parts = std::abs(parts);
    if (!hundredths) return text + std::to_string(parts);
    text += std::to_string(parts / 100);
    if (const int64_t rest = parts % 100; rest != 0) {
      text += rest < 10 ? ".0" : ".";
      text += std::to_string(rest % 10 == 0 ? rest / 10 : rest);
    }
    return text;
  };
  std::string text;
  for (const auto& stroke : strokes) {
    if (stroke.empty()) continue;
    if (!text.empty()) text += ';';
    for (size_t at = 0; at < stroke.size(); ++at) {
      if (at != 0) text += ' ';
      text += number(stroke[at].x) + "," + number(stroke[at].y);
    }
  }
  return text;
}

// From the left top to the right bottom, whichever corner came first, and within `width` by
// `height`.
struct FileArea {
  double left = 0;
  double top = 0;
  double right = 0;
  double bottom = 0;

  double width() const { return right - left; }
  double height() const { return bottom - top; }
  bool operator==(const FileArea&) const = default;
};
inline FileArea FileAreaOf(FilePoint one, FilePoint other, double width, double height) {
  const auto within = [](double at, double most) { return std::clamp(at, 0.0, std::max(0.0, most)); };
  return {within(std::min(one.x, other.x), width), within(std::min(one.y, other.y), height),
          within(std::max(one.x, other.x), width), within(std::max(one.y, other.y), height)};
}
// The same area moved, without leaving the page.
inline FileArea FileAreaMoved(const FileArea& area, double x, double y, double width, double height) {
  const double left = std::clamp(area.left + x, 0.0, std::max(0.0, width - area.width()));
  const double top = std::clamp(area.top + y, 0.0, std::max(0.0, height - area.height()));
  return {left, top, left + area.width(), top + area.height()};
}

// How the file's own picture is laid to be drawn as it was turned and cut: x' = a x + c y + e
// and y' = b x + d y + f.
struct FileTurn {
  double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;

  FilePoint Of(FilePoint at) const { return {a * at.x + c * at.y + e, b * at.x + d * at.y + f}; }
};
// `turns` to the right of a picture of `width` by `height`, then `left` and `top` of it cut.
inline FileTurn FileTurnOf(int64_t turns, double width, double height, double left, double top) {
  switch (((turns % 4) + 4) % 4) {
    case 1:
      return {0, 1, -1, 0, height - left, -top};
    case 2:
      return {-1, 0, 0, -1, width - left, height - top};
    case 3:
      return {0, -1, 1, 0, -left, width - top};
    default:
      return {1, 0, 0, 1, -left, -top};
  }
}

// ---- a sheet on the screen -----------------------------------------------------

struct FileGridSpan {
  int64_t from = 0;
  // behind the last
  int64_t until = 0;

  bool operator==(const FileGridSpan&) const = default;
};

// The columns of a sheet, from its first to its last. One that is hidden has no width.
class FileGridColumns {
 public:
  void Take(const std::vector<double>& widths) {
    starts_.assign(1, 0);
    for (const double width : widths) starts_.push_back(starts_.back() + std::max(0.0, width));
  }
  int64_t count() const { return static_cast<int64_t>(starts_.size()) - 1; }
  double Start(int64_t column) const { return starts_[static_cast<size_t>(std::clamp<int64_t>(column, 0, count()))]; }
  double Width(int64_t column, int64_t span = 1) const { return Start(column + span) - Start(column); }
  double total() const { return starts_.back(); }
  // The column at a place, the last one for what is behind it.
  int64_t At(double x) const {
    const auto after = std::ranges::upper_bound(starts_, x);
    return std::clamp<int64_t>(after - starts_.begin() - 1, 0, std::max<int64_t>(0, count() - 1));
  }
  // Those that a view of `width` from `x` shows a part of.
  FileGridSpan InSight(double x, double width) const {
    if (count() == 0) return {};
    return {At(x), At(x + std::max(0.0, width)) + 1};
  }

 private:
  std::vector<double> starts_{0};
};

// The rows of a sheet, all as high as each other. One that is hidden has no height, which is
// known once it was read.
class FileGridRows {
 public:
  void Take(int64_t count, double height) {
    count_ = count;
    height_ = height;
  }
  // `hidden` of those from `from` to before `until`, in order.
  void Hide(int64_t from, int64_t until, const std::vector<int64_t>& hidden) {
    const auto first = std::ranges::lower_bound(hidden_, from);
    const auto last = std::ranges::lower_bound(hidden_, until);
    hidden_.insert(hidden_.erase(first, last), hidden.begin(), hidden.end());
  }
  void Forget() { hidden_.clear(); }

  int64_t count() const { return count_; }
  double height() const { return height_; }
  bool IsHidden(int64_t row) const { return std::ranges::binary_search(hidden_, row); }
  double Start(int64_t row) const { return static_cast<double>(row - HiddenBefore(row)) * height_; }
  double Height(int64_t row, int64_t span = 1) const { return Start(row + span) - Start(row); }
  double total() const { return Start(count_); }
  int64_t At(double y) const {
    if (height_ <= 0 || count_ == 0) return 0;
    // the last row that begins at the place or over it, and is drawn
    int64_t low = 0;
    int64_t high = count_;
    while (low + 1 < high) {
      const int64_t middle = low + (high - low) / 2;
      if (Start(middle) <= y) {
        low = middle;
      } else {
        high = middle;
      }
    }
    while (0 < low && IsHidden(low)) --low;
    return low;
  }
  FileGridSpan InSight(double y, double height) const {
    if (count_ == 0) return {};
    return {At(y), std::min(count_, At(y + std::max(0.0, height)) + 1)};
  }

 private:
  int64_t HiddenBefore(int64_t row) const {
    return static_cast<int64_t>(std::ranges::lower_bound(hidden_, row) - hidden_.begin());
  }

  int64_t count_ = 0;
  double height_ = 0;
  std::vector<int64_t> hidden_;
};

// How many letters wide a column is, on the screen: not too narrow for a finger, and not so
// wide that nothing else is in sight.
inline double FileColumnWidth(double letters, double letterWidth, double viewWidth) {
  constexpr double kSides = 16;
  constexpr double kLeast = 48;
  return std::clamp(letters * letterWidth + kSides, kLeast, std::max(kLeast, viewWidth * 0.6));
}

// The cells from one that was chosen first to the last one that was reached.
struct FileCells {
  int64_t row = 0;
  int64_t column = 0;
  int64_t rows = 1;
  int64_t columns = 1;

  bool Has(int64_t atRow, int64_t atColumn) const {
    return row <= atRow && atRow < row + rows && column <= atColumn && atColumn < column + columns;
  }
  bool operator==(const FileCells&) const = default;
};
inline FileCells FileCellsOf(int64_t row, int64_t column, int64_t otherRow, int64_t otherColumn) {
  return {std::min(row, otherRow), std::min(column, otherColumn), std::abs(row - otherRow) + 1,
          std::abs(column - otherColumn) + 1};
}

}  // namespace urnw::sidecar
