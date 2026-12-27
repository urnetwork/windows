// Whether the end of what a person is asked to approve was on their screen once (decision
// 1155): an agent could put the harmful part where nobody looked. Until then the yes is
// off, and the no never is.
//
// No WinRT: app/tools/sidecar-core-tests.cpp runs it on Linux.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace urnw::sidecar {

class EndSeen {
 public:
  // What is asked now. True for another request than before, which starts again: nothing
  // of it counts as seen until it is drawn.
  bool Ask(std::string_view request) {
    if (request_ == request) return false;
    request_ = std::string(request);
    drawn_ = seen_ = false;
    return true;
  }
  // Nothing is asked any more, as in a sheet's next step.
  void Rest() {
    request_.reset();
    drawn_ = seen_ = false;
  }
  // Its text stands on the screen, and no longer the one before it.
  void Drawn() { drawn_ = request_.has_value(); }

  // Whether some of a text this long lies under the edge, scrolled this far and with this
  // much of it in view.
  bool GoesOn(double offset, double inView, double length) const {
    // a screen's scale leaves parts of a pixel
    return drawn_ && 0 < inView && offset + inView + 1 < length;
  }
  // True where the request's end, this far down, came into view with this for the first
  // time. What "More below" covers is not in view.
  bool Look(double offset, double inView, double end) {
    if (!drawn_ || seen_ || inView <= 0 || end <= 0 || offset + inView + 1 < end) return false;
    seen_ = true;
    return true;
  }

  bool asks() const { return request_.has_value(); }
  // Whether the person can agree. It stays so for this request, however small the window.
  bool seen() const { return seen_; }

 private:
  std::optional<std::string> request_;
  bool drawn_ = false;
  bool seen_ = false;
};

// The same of a list of which only some rows are held, such as all that a review does: more
// come as the person nears the last one, and the first ones go then. So a long list never
// holds its first and its last row together.
class ListEndSeen {
 public:
  // What was read, by the version of the reading. `past` says that it isn't so any more:
  // nothing of it counts then, and it is read again. True for what was read since, which
  // is looked at from its first row.
  bool Show(int64_t version, bool past) {
    if (past) {
      past_ = version;
      seen_ = false;
      return false;
    }
    if (!past_ || *past_ == version) return false;
    past_.reset();
    return true;
  }
  // True where the end came into view with this for the first time. `whole` is false for
  // the rows of a search, and while others are read in their place. `goesOn` says that more
  // rows come after the last one held, and `atEnd` that the end of that one is in view.
  bool Look(bool whole, size_t count, bool goesOn, bool atEnd) {
    if (seen_ || past_ || !whole || goesOn || (0 < count && !atEnd)) return false;
    seen_ = true;
    return true;
  }
  bool seen() const { return seen_; }

 private:
  std::optional<int64_t> past_;
  bool seen_ = false;
};

// A text on the screen, from its top to its bottom.
struct TextSpan {
  double top = 0;
  double bottom = 0;
};

// Where the view ends so that no line in it is cut: at `cut`, or up to `most` higher.
// `lineAt(i, at)` is the top of the line of the i-th text that `at` goes through, or `at`
// where it goes through none.
template <class LineAt>
double WholeLines(double cut, double most, const std::vector<TextSpan>& texts, LineAt lineAt) {
  double first = cut;
  double end = cut;
  // the end of one text's line can cut another's beside it: a few rounds settle that
  for (int round = 0; round < 8; ++round) {
    double next = end;
    for (size_t i = 0; i < texts.size(); ++i) {
      if (end <= texts[i].top + 1 || texts[i].bottom <= end + 1) continue;
      next = std::min(next, lineAt(i, end));
    }
    if (end <= next) return end;
    if (next < cut - most) break;
    end = next;
    if (round == 0) first = end;
  }
  // two texts whose lines never end together, or a line as high as the view: one of them
  // is cut, and most of the view stays
  return first;
}

// Where the words stand that belong right over the buttons, as what a yes lets a teammate do.
// They never scroll there, so large text in a small window would cut them and leave the
// request no room. They are the end of the request then, and what agrees waits for them too.
class SaidPlace {
 public:
  bool inText() const { return inText_; }
  // Another request: over the buttons, until its words were laid out.
  void Reset() { inText_ = false; }
  // The page and the words over its buttons as they were laid out. True where they go to the
  // other place, to be drawn again.
  bool Look(double width, double height, double said) {
    if (width <= 0 || height <= 0) return false;
    if (inText_) {
      // with more room than it was too little in they are tried over the buttons again
      if (width <= width_ && height <= height_) return false;
      inText_ = false;
      return true;
    }
    if (said <= height * kShare) return false;
    inText_ = true;
    width_ = width;
    height_ = height;
    return true;
  }

 private:
  static constexpr double kShare = 0.5;

  bool inText_ = false;
  // the page's as they went into the text
  double width_ = 0;
  double height_ = 0;
};

}  // namespace urnw::sidecar
