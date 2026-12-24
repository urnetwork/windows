// Executable spec for the kit's rules (App/Sidecar/Kit/KitRules.h) against the
// vectors every app runs: Android's kit-vectors.json, copied to tests/testdata.
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-kit-tests.cpp -o /tmp/t
//   /tmp/t ../../tests/testdata/kit-vectors.json
//
// SPDX-License-Identifier: MPL-2.0

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#define small char
#define interface struct

#include "Sidecar/Kit/KitRules.h"

namespace {

using namespace urnw::sidecar::kit;
using Json = nlohmann::json;

int gFailures = 0;
int gChecks = 0;

void Check(bool condition, const std::string& what) {
  ++gChecks;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

bool Near(double a, double b) { return std::abs(a - b) < 1e-4; }

const std::map<Tier, std::string> kTiers = {
    {Tier::Empty, "empty"}, {Tier::Small, "small"}, {Tier::Medium, "medium"}, {Tier::Large, "large"}};
const std::map<Place, std::string> kPlaces = {
    {Place::Only, "only"}, {Place::First, "first"}, {Place::Middle, "middle"}, {Place::Last, "last"}};
const std::map<std::string, Block> kBlocks = {
    {"title", Block::Title}, {"card", Block::Card}, {"note", Block::Note}, {"other", Block::Other}};
const std::map<Gap, std::string> kGaps = {
    {Gap::None, "none"}, {Gap::Tight, "tight"}, {Gap::Block, "block"}, {Gap::Section, "section"}};
const std::map<ProgressForm, std::string> kForms = {{ProgressForm::Indefinite, "indefinite"},
                                                   {ProgressForm::Segments, "segments"},
                                                   {ProgressForm::Filled, "filled"}};
const std::map<std::string, MoneyForm> kMoney = {
    {"balance", MoneyForm::Balance}, {"price", MoneyForm::Price}, {"exact", MoneyForm::Exact}};

std::string Text(const Json& value) { return value.is_null() ? std::string() : value.get<std::string>(); }

// en-US, which the vectors are written in; the app's formatter is the system's.
std::string EnglishMoney(const Money& money) {
  const bool negative = money.nanoUsd < 0;
  const auto nano = static_cast<unsigned long long>(negative ? -money.nanoUsd : money.nanoUsd);
  std::string whole = std::to_string(nano / 1'000'000'000ull);
  for (int i = static_cast<int>(whole.size()) - 3; 0 < i; i -= 3) whole.insert(static_cast<size_t>(i), ",");
  char fraction[32];
  std::snprintf(fraction, sizeof(fraction), "%09llu", nano % 1'000'000'000ull);
  return money.bound + std::string(negative ? "-$" : "$") + whole + "." +
         std::string(fraction).substr(0, static_cast<size_t>(money.fractionDigits));
}

void CheckProgress(const Progress& progress, const Json& row, const char* failedKey) {
  const std::string why = Text(row.at("why"));
  Check(kForms.at(progress.form) == Text(row.at("form")), "progress form: " + why);
  const std::optional<double> share = progress.Share();
  Check(row.at("share").is_null() ? !share : share && Near(*share, row.at("share").get<double>()),
        "progress share: " + why);
  if (row.contains(failedKey)) {
    const std::optional<double> failed = progress.FailedShare();
    Check(failed && Near(*failed, row.at(failedKey).get<double>()), "progress failed: " + why);
  }
}

void Run(const Json& vectors) {
  for (const Json& row : vectors.at("tiers")) {
    Check(kTiers.at(TierFor(row.at("count").get<int64_t>())) == Text(row.at("tier")), "tier " + row.dump());
  }
  for (const Json& row : vectors.at("open_groups")) {
    std::vector<GroupInfo> groups;
    for (const Json& group : row.at("groups")) {
      groups.push_back({Text(group.at("key")), group.at("count").get<int64_t>(),
                        group.value("urgent", false), group.value("selected", false)});
    }
    const Tier tier = TierFor(row.at("total").get<int64_t>());
    const bool wide = row.at("wide").get<bool>();
    const std::string why = Text(row.at("why"));
    Check(GroupsFold(tier, wide) == row.at("folds").get<bool>(), "folds: " + why);
    Check(OpenGroups(groups, tier, wide, row.at("chosen").get<std::map<std::string, bool>>()) ==
              row.at("open").get<std::vector<std::string>>(),
          "open groups: " + why);
  }
  for (const Json& row : vectors.at("place")) {
    Check(kPlaces.at(PlaceOf(row.at("index").get<int>(), row.at("count").get<int>())) == Text(row.at("place")),
          "place " + row.dump());
  }
  {
    // each run of one group is a card of its own
    const std::vector<std::string> groups{"today", "today", "today", "week", "2026", "2026"};
    const std::vector<Place> want{Place::First, Place::Middle, Place::Last, Place::Only, Place::First, Place::Last};
    for (size_t i = 0; i < groups.size(); ++i) {
      Check(PlaceOnCard(i, groups.size(), [&](size_t at) { return groups[at]; }) == want[i],
            "place on a card at " + std::to_string(i));
    }
  }
  for (const Json& row : vectors.at("gap")) {
    std::optional<Block> previous;
    if (!row.at("previous").is_null()) previous = kBlocks.at(Text(row.at("previous")));
    Check(kGaps.at(GapAbove(previous, kBlocks.at(Text(row.at("next"))))) == Text(row.at("gap")),
          "gap " + row.dump());
  }
  for (const Json& row : vectors.at("split")) {
    const Split split = SplitFor(row.at("start").get<double>(), row.at("end").get<double>(),
                                 row.at("gap").get<double>(), row.at("width").get<double>());
    Check((split == Split::Beside ? "beside" : "under") == Text(row.at("split")),
          "split: " + Text(row.at("why")));
  }
  for (const Json& row : vectors.at("title_lines")) {
    Check(TitleLines(row.at("font_scale").get<double>()) == row.at("lines").get<int>(),
          "title lines " + row.dump());
  }
  Check(WithLineFeeds("a\rb\r\nc\n\r") == "a\nb\nc\n\n" && WithLineFeeds("").empty(), "every line's end is one \\n");
  Check(BadgeTextSize(1, true) == 12 && BadgeTextSize(2, true) == 24 && BadgeTextSize(2, false) == 12,
        "a tab's count grows beside the title, not on the icon");
  {
    // a list's row, the button at its end, what stands under it and the chip there
    using Key = StopKey;
    Check(NextStop(0, 4, Key::TowardsEnd) == 1 && NextStop(2, 4, Key::TowardsEnd) == 3 &&
              !NextStop(3, 4, Key::TowardsEnd) && !NextStop(0, 1, Key::TowardsEnd),
          "an arrow goes along a row's stops to the last");
    Check(NextStop(3, 4, Key::TowardsStart) == 2 && NextStop(1, 4, Key::TowardsStart) == 0 &&
              !NextStop(0, 4, Key::TowardsStart),
          "an arrow goes back to the row");
    Check(NextStop(3, 4, Key::Leave) == 0 && NextStop(1, 4, Key::Leave) == 0 && !NextStop(0, 4, Key::Leave),
          "Escape goes to the row from any stop, and from the row it is the page's");
  }
  for (const Json& row : vectors.at("choice")) {
    Check(ChoiceFits(row.at("widths").get<std::vector<double>>(), row.at("width").get<double>()) ==
              row.at("fits").get<bool>(),
          "choice " + row.dump());
  }
  for (const Json& row : vectors.at("actions")) {
    Check(ActionsShown(row.at("count").get<int>()) == row.at("shown").get<int>(), "actions " + row.dump());
  }
  Check(ActionsShown(2, false, true) == 1 && ActionsShown(1, false, true) == 1 && ActionsShown(0, false, true) == 0,
        "a folded bar shows its first action");
  Check(ActionsShown(2, true, true) == 2 && ActionsShown(2, true, false) == 2 && ActionsShown(2, false, false) == 2,
        "answers of equal weight never fold");
  for (const Json& row : vectors.at("progress_steps")) {
    std::vector<Part> parts;
    for (const Json& part : row.at("parts")) {
      parts.push_back({part.at(0).get<double>(), part.at(1).get<double>()});
    }
    CheckProgress(ProgressOfSteps(parts), row, "failed");
  }
  for (const Json& row : vectors.at("progress_count")) {
    CheckProgress(ProgressOfCount(row.at("done").get<int64_t>(), row.at("failed").get<int64_t>(),
                                  row.at("total").get<int64_t>()),
                  row, "failed_share");
  }
  for (const Json& row : vectors.at("strip")) {
    const std::vector<double> shares = StripShares(row.at("counts").get<std::vector<int64_t>>());
    const auto want = row.at("shares").get<std::vector<double>>();
    bool same = shares.size() == want.size();
    for (size_t i = 0; same && i < want.size(); ++i) same = Near(shares[i], want[i]);
    Check(same, "strip: " + Text(row.at("why")));
  }
  for (const Json& row : vectors.at("facts")) {
    std::vector<std::string> facts;
    for (const Json& fact : row.at("facts")) facts.push_back(Text(fact));
    Check(JoinFacts(facts) == Text(row.at("text")), "facts " + row.dump());
  }
  for (const Json& row : vectors.at("money")) {
    const std::string text =
        EnglishMoney(MoneyFor(row.at("nano_usd").get<int64_t>(), kMoney.at(Text(row.at("form")))));
    Check(text == Text(row.at("text")), "money " + row.dump() + " reads " + text);
  }
}

// What the vectors, written in en-US, can't say: the digits of other languages.
void RunDigits() {
  constexpr char32_t arabic = U'\u0660';
  constexpr char32_t persian = U'\u06F0';
  Check(InDigits("1,204 of 9", U'0') == "1,204 of 9", "Latin digits stay");
  Check(InDigits("10", arabic) == "\u0661\u0660", "Arabic-Indic digits");
  Check(InDigits("9/12", persian) == "\u06F9/\u06F1\u06F2", "Persian digits, and what is no digit stays");
  Check(InDigits("7", U'\u0966') == "\u096D", "digits of three bytes");
  Check(InDigits("\u0661 1", arabic) == "\u0661 \u0661", "a number that has them already stays");
  Check(InDigits("", arabic).empty(), "no text has no digits");
  Check(JoinFacts({"a", "", "b"}, arabic) == "a\u060C b", "an Arabic comma beside Arabic-Indic digits");
  Check(JoinFacts({"a", "b"}, persian) == "a\u060C b", "an Arabic comma beside Persian digits");
  Check(JoinFacts({"a", "b"}, U'0') == "a \u00B7 b", "Arabic with Latin digits keeps the dot");
  Check(JoinFacts({"a", "b"}, U'\u0966') == "a \u00B7 b", "other digits keep the dot");
  Check(Directed(L"\x2068\x0639\x2069 is offline", false).front() == L'\x200E', "a name first, from the left");
  Check(Directed(L"Offline", false) == L"Offline", "no mark where the sentence begins it");
  Check(Directed(L"\x2068" L"12 GB\x2069", true).front() == L'\x200F', "a size first, from the right");
  Check(Directed(L"AWS", true) == L"\x200F" L"AWS", "a Latin name first, from the right");
  Check(Directed(L"", true).empty(), "no sentence needs no mark");
  Check(MarkedDollars("US$ 12.40") == "US$\u200E 12.40", "the dollars' mark");
  Check(MarkedDollars("< 0.01 US$") == "< 0.01 US$\u200E", "the mark where the sign comes last");
  Check(MarkedDollars("$12.40") == "$12.40", "no mark without the letters");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cout << "usage: sidecar-kit-tests <kit-vectors.json>\n";
    return 2;
  }
  std::ifstream file(argv[1]);
  if (!file) {
    std::cout << "no vectors at " << argv[1] << "\n";
    return 2;
  }
  Run(Json::parse(file));
  RunDigits();
  std::cout << "sidecar kit: " << gChecks << " checks, " << gFailures << " failed\n";
  return gFailures == 0 ? 0 : 1;
}
