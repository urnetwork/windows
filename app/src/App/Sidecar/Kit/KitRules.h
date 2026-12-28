// How the kit lays things out, apart from how it draws them: plain functions of
// plain values. They answer only from a count, a width or a text scale; what a
// screen shows and allows, its controller in the sdk decides. Every app gives the
// same answers for the same inputs, held to one file of vectors, Android's
// kit-vectors.json (tests/testdata has the copy). Change a rule there first.
//
// Pure and header-only: tools/sidecar-kit-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace urnw::sidecar::kit {

// ---- measures ----------------------------------------------------------------
// The kit's sizes that code lays out with (DESIGNSTYLE "Type, spacing and shape",
// the pointer's column); the rest are Kit.xaml's. A screen writes none of its own.

// space: these and nothing between; an outline's own width comes off a padding
inline constexpr double kHairline = 1;
inline constexpr double kSpaceXs = 4;
inline constexpr double kSpaceS = 8;
inline constexpr double kSpaceM = 12;
inline constexpr double kSpaceL = 16;
inline constexpr double kSpaceXl = 24;
inline constexpr double kSpaceXxl = 32;
// radii, beside full
inline constexpr double kRadiusInner = 8;
inline constexpr double kRadiusCard = 12;
// the least heights: a row, a button, any other control
inline constexpr double kRowHeight = 48;
inline constexpr double kControlHeight = 36;
inline constexpr double kPointerTarget = 32;
// the 2 between the segments of a progress bar
inline constexpr double kSegmentGap = 2;
// a state's dot; a button's glyph; the ring that turns in a button's place
inline constexpr double kDotSize = 8;
inline constexpr double kGlyphSize = 16;
inline constexpr double kRingSize = 16;
// the Detail and Body styles' sizes, where code sets a glyph or counts lines
inline constexpr double kDetailSize = 12;
inline constexpr double kBodyLine = 20;
// over and under a field in a frame: 8 less the frame's edge and its own 1
inline constexpr double kFieldInset = 7;
// the most a column of words takes, and a note that stands over a page
inline constexpr double kReadableWidth = 640;
inline constexpr double kToldWidth = 480;
// a dialog, and one with a form or a list
inline constexpr double kQuestionWidth = 440;
inline constexpr double kSheetWidth = 560;

struct RuleSettings {
  // the most a list shows whole on every device (DESIGN-UI "Size-adaptive display")
  int smallCount = 0;
  // the most it shows grouped; past it, a summary with filters, search and pages
  int mediumCount = 0;
  // the most steps a progress bar draws apart (DESIGN-UI "Program progress")
  size_t segmentCount = 0;
  // a count on a tab, at the usual text scale
  double badgeTextSize = 0;
  // the text scale from which a title may take a second line
  double largeTextScale = 0;
  // the most of a row's width its end may take before a text that does not fit
  // beside it goes under it
  double endShare = 0;
  // the actions in view on a row or a card; the rest go in its menu
  int actionCount = 0;
  // the least of a strip a state with anything in it takes
  double stripShare = 0;
};

inline RuleSettings DefaultRuleSettings() {
  return {.smallCount = 12,
          .mediumCount = 100,
          .segmentCount = 12,
          .badgeTextSize = 11,
          .largeTextScale = 1.3,
          .endShare = 0.4,
          .actionCount = 2,
          .stripShare = 0.02};
}

// ---- size tiers --------------------------------------------------------------

enum class Tier { Empty, Small, Medium, Large };

// The tier of a list of `count` things: what the person may see, across pages,
// before a search or a filter.
inline Tier TierFor(int64_t count, const RuleSettings& settings = DefaultRuleSettings()) {
  if (count <= 0) return Tier::Empty;
  if (count <= settings.smallCount) return Tier::Small;
  if (count <= settings.mediumCount) return Tier::Medium;
  return Tier::Large;
}

struct GroupInfo {
  // stays while the group's rows change
  std::string key;
  int64_t count = 0;
  // something in it waits on the person or failed
  bool urgent = false;
  // it holds the row whose detail is open
  bool selected = false;
};

// Whether a group's name opens and closes it: only in a compact pane, and only
// past the small tier.
inline bool GroupsFold(Tier tier, bool wide) {
  return !wide && (tier == Tier::Medium || tier == Tier::Large);
}

// The keys of the groups whose rows show, in order; the others show their name
// and count. A compact pane opens the urgent groups of a longer list, or its
// first where none is, and always the group with the open row. What the person
// opened or closed (`chosen`) wins over all but that.
inline std::vector<std::string> OpenGroups(const std::vector<GroupInfo>& groups, Tier tier, bool wide,
                                           const std::map<std::string, bool>& chosen = {}) {
  const GroupInfo* first = nullptr;
  for (const GroupInfo& group : groups) {
    if (group.count <= 0) continue;
    if (!first || (group.urgent && !first->urgent)) first = &group;
  }
  std::vector<std::string> open;
  for (const GroupInfo& group : groups) {
    if (group.count <= 0) continue;
    bool shows = group.selected || !GroupsFold(tier, wide);
    if (!shows) {
      const auto choice = chosen.find(group.key);
      shows = choice != chosen.end() ? choice->second : (group.urgent || &group == first);
    }
    if (shows) open.push_back(group.key);
  }
  return open;
}

// The share of a strip each count takes, in order, summing to 1. One failure
// among thousands still shows; an empty state takes none.
inline std::vector<double> StripShares(const std::vector<int64_t>& counts,
                                       const RuleSettings& settings = DefaultRuleSettings()) {
  double total = 0;
  for (const int64_t count : counts) total += static_cast<double>(std::max<int64_t>(count, 0));
  std::vector<double> shares(counts.size(), 0);
  if (total <= 0) return shares;
  double sum = 0;
  for (size_t i = 0; i < counts.size(); ++i) {
    if (0 < counts[i]) shares[i] = std::max(static_cast<double>(counts[i]) / total, settings.stripShare);
    sum += shares[i];
  }
  for (double& share : shares) share /= sum;
  return shares;
}

// ---- layout ------------------------------------------------------------------

// Where a row lies on its card: which corners are the card's, and whether a
// hairline parts it from the row above.
enum class Place { Only, First, Middle, Last };

inline Place PlaceOf(int index, int count) {
  if (count <= 1) return Place::Only;
  if (index <= 0) return Place::First;
  return count - 1 <= index ? Place::Last : Place::Middle;
}

// The place of the row at `index` on its card, where a run of rows of one group is
// a card. `groupOf` names the group of the row at an index.
template <class GroupOf>
Place PlaceOnCard(size_t index, size_t count, GroupOf groupOf) {
  const bool first = index == 0 || groupOf(index - 1) != groupOf(index);
  const bool last = count <= index + 1 || groupOf(index + 1) != groupOf(index);
  if (first && last) return Place::Only;
  if (first) return Place::First;
  return last ? Place::Last : Place::Middle;
}

enum class Block { Title, Card, Note, Other };
enum class Gap { None, Tight, Block, Section };

// The space above `next`: a section stands apart, its title and a note keep to
// their card.
inline Gap GapAbove(std::optional<Block> previous, Block next) {
  if (!previous) return Gap::None;
  if (next == Block::Title) return Gap::Section;
  if (*previous == Block::Title || next == Block::Note) return Gap::Tight;
  return Gap::Block;
}

enum class Split { Beside, Under };

// How a row lays out its two sides, measured unwrapped: beside each other while
// both fit, or while the end is short enough that the start wraps beside it.
inline Split SplitFor(double start, double end, double gap, double width,
                      const RuleSettings& settings = DefaultRuleSettings()) {
  return start + gap + end <= width || end <= width * settings.endShare ? Split::Beside : Split::Under;
}

// Where a key goes among the stops of a list's row: its own press, then the button at its
// end, then what stands under it. Tab passes the list as one stop, so they are reached
// from here. None: the key isn't the row's.
enum class StopKey { TowardsEnd, TowardsStart, Leave };
inline std::optional<size_t> NextStop(size_t at, size_t count, StopKey key) {
  if (key == StopKey::TowardsEnd) return at + 1 < count ? std::optional<size_t>{at + 1} : std::nullopt;
  if (at == 0) return std::nullopt;
  return key == StopKey::TowardsStart ? at - 1 : 0;
}

inline int TitleLines(double textScale, const RuleSettings& settings = DefaultRuleSettings()) {
  return settings.largeTextScale <= textScale ? 2 : 1;
}

// The size of a tab's count. Beside the tab's title it grows with the text; on its
// icon it would cover it, and the tab's name says the count too.
inline double BadgeTextSize(double textScale, bool besideTitle, const RuleSettings& settings = DefaultRuleSettings()) {
  return settings.badgeTextSize * (besideTitle && 1 < textScale ? textScale : 1);
}

// `text` with every line's end as \n.
inline std::string WithLineFeeds(std::string text) {
  size_t to = 0;
  for (size_t from = 0; from < text.size(); ++from) {
    const bool pair = text[from] == '\r' && from + 1 < text.size() && text[from + 1] == '\n';
    if (pair) continue;
    text[to++] = text[from] == '\r' ? '\n' : text[from];
  }
  text.resize(to);
  return text;
}

// Whether a choice of these widths fits one row of equal segments; else it is a
// list of rows.
inline bool ChoiceFits(const std::vector<double>& optionWidths, double width) {
  if (optionWidths.empty()) return false;
  const double widest = *std::max_element(optionWidths.begin(), optionWidths.end());
  return widest * static_cast<double>(optionWidths.size()) <= width;
}

// How many actions show, in their order; the rest are in the menu after them.
inline int ActionsShown(int count, const RuleSettings& settings = DefaultRuleSettings()) {
  return std::min(count, settings.actionCount);
}
// The same where a bar may fold to its first action. Answers of equal weight never do:
// one of them alone would be pushed on the person.
inline int ActionsShown(int count, bool equal, bool folded) {
  return folded && !equal ? std::min(count, 1) : ActionsShown(count);
}

// ---- progress ----------------------------------------------------------------

// One step's part of a bar: how much of it is filled, and how much of that
// failed, both 0 to 1.
struct Part {
  double filled = 0;
  double failed = 0;
};

enum class ProgressForm {
  // stripes that never move: the end is not known
  Indefinite,
  // one segment for each step
  Segments,
  // one bar
  Filled,
};

struct Progress {
  ProgressForm form = ProgressForm::Indefinite;
  std::vector<Part> parts;

  // The filled share of the whole bar, for a screen reader.
  std::optional<double> Share() const { return Mean(&Part::filled); }
  std::optional<double> FailedShare() const { return Mean(&Part::failed); }

 private:
  std::optional<double> Mean(double Part::*side) const {
    if (parts.empty()) return std::nullopt;
    double sum = 0;
    for (const Part& part : parts) sum += part.*side;
    return sum / static_cast<double>(parts.size());
  }
};

inline Part CleanPart(const Part& part) {
  const double filled = std::isfinite(part.filled) ? std::clamp(part.filled, 0.0, 1.0) : 0;
  const double failed = std::isfinite(part.failed) ? std::clamp(part.failed, 0.0, filled) : 0;
  return {filled, failed};
}

inline Progress MakeProgress(ProgressForm form, std::vector<Part> parts) {
  Progress progress;
  progress.form = form;
  for (Part& part : parts) part = CleanPart(part);
  progress.parts = std::move(parts);
  return progress;
}

// The bar of a plan, each step counting as one.
inline Progress ProgressOfSteps(const std::vector<Part>& steps,
                                const RuleSettings& settings = DefaultRuleSettings()) {
  if (steps.empty()) return {};
  const Progress apart = MakeProgress(ProgressForm::Segments, steps);
  if (steps.size() <= settings.segmentCount) return apart;
  return MakeProgress(ProgressForm::Filled, {{*apart.Share(), *apart.FailedShare()}});
}

// The bar of a count, finished work being the done and the failed.
inline Progress ProgressOfCount(int64_t done, int64_t failed, int64_t total) {
  if (total <= 0) return {};
  const double all = static_cast<double>(total);
  return MakeProgress(ProgressForm::Filled, {{static_cast<double>(done + failed) / all,
                                              static_cast<double>(failed) / all}});
}

// ---- words -------------------------------------------------------------------

// The numbers of `text` in a language's own digits, `zero` being its nought.
inline std::string InDigits(std::string_view text, char32_t zero) {
  std::string own;
  own.reserve(text.size());
  for (const char c : text) {
    if (zero == U'0' || c < '0' || '9' < c) {
      own += c;
      continue;
    }
    const char32_t digit = zero + static_cast<char32_t>(c - '0');
    if (digit < 0x80) {
      own += static_cast<char>(digit);
    } else if (digit < 0x800) {
      own += {static_cast<char>(0xC0 | (digit >> 6)), static_cast<char>(0x80 | (digit & 0x3F))};
    } else if (digit < 0x10000) {
      own += {static_cast<char>(0xE0 | (digit >> 12)), static_cast<char>(0x80 | ((digit >> 6) & 0x3F)),
              static_cast<char>(0x80 | (digit & 0x3F))};
    } else {
      own += c;
    }
  }
  return own;
}

// What stands between two facts: a middle dot, and an Arabic comma where numbers have
// Arabic-Indic or Persian digits. Their nought is a small dot at the same height, so
// "2 running · 2 of 4" was read as 202 of 4 (CONSISTENCY.md, Kit decisions).
inline std::string_view FactsDivider(char32_t zero) {
  return zero == U'\u0660' || zero == U'\u06F0' ? "\xD8\x8C " : " \xC2\xB7 ";
}

// The facts of a row's one supporting line, the blank ones left out.
inline std::string JoinFacts(const std::vector<std::string>& facts, char32_t zero = U'0') {
  std::string line;
  for (const std::string& fact : facts) {
    if (fact.find_first_not_of(" \t\r\n") == std::string::npos) continue;
    if (!line.empty()) line += FactsDivider(zero);
    line += fact;
  }
  return line;
}

// "US$" in a line that reads from the right: U+200E after it, or it turns into "$US".
inline std::string MarkedDollars(std::string text) {
  constexpr std::string_view sign = "US$";
  if (const size_t at = text.find(sign); at != std::string::npos) text.insert(at + sign.size(), "\xE2\x80\x8E");
  return text;
}

// A sentence of the app, which reads in the app's direction whatever it begins with. A
// line on Windows takes its direction from its first letter, also from a letter that is
// isolated, so a size or a name at the start would turn the words around it.
inline std::wstring Directed(std::wstring sentence, bool fromRight) {
  if (!sentence.empty() && (fromRight || sentence.front() == L'\x2068')) {
    sentence.insert(sentence.begin(), fromRight ? L'\x200F' : L'\x200E');
  }
  return sentence;
}

// How exact an amount of money is.
enum class MoneyForm {
  // a balance or a sum: to the cent, and never a small amount as zero
  Balance,
  // a price or a running cost: to the cent, to four places under one
  Price,
  // what an approval or a receipt charges: every digit there is
  Exact,
};

// An amount rounded for its form. The currency formatter of the person's
// language writes `nanoUsd` with `fractionDigits`, after `bound`.
struct Money {
  int64_t nanoUsd = 0;
  int fractionDigits = 2;
  // "< " or "> " before an amount too small to show, else ""
  const char* bound = "";
};

inline Money MoneyFor(int64_t nanoUsd, MoneyForm form) {
  constexpr int kNanoDigits = 9;
  constexpr int64_t kCent = 10'000'000;
  const auto unitOf = [](int digits) {
    int64_t unit = 1;
    for (int i = digits; i < kNanoDigits; ++i) unit *= 10;
    return unit;
  };
  int digits = 2;
  if (form == MoneyForm::Exact) digits = kNanoDigits;
  if (form == MoneyForm::Price && nanoUsd != 0 && -kCent < nanoUsd && nanoUsd < kCent) digits = 4;
  const int64_t unit = unitOf(digits);
  // half away from zero, in whole nano-dollars
  int64_t units = nanoUsd / unit;
  const int64_t rest = nanoUsd % unit;
  if (unit <= 2 * (rest < 0 ? -rest : rest)) units += nanoUsd < 0 ? -1 : 1;
  Money money{units * unit, digits, ""};
  if (nanoUsd != 0 && units == 0) {
    money.nanoUsd = nanoUsd < 0 ? -unit : unit;
    money.bound = nanoUsd < 0 ? "> " : "< ";
  }
  // no zero past the cents
  while (2 < money.fractionDigits && money.nanoUsd % unitOf(money.fractionDigits - 1) == 0) {
    --money.fractionDigits;
  }
  return money;
}

}  // namespace urnw::sidecar::kit
