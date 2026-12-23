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
  for (const Json& row : vectors.at("choice")) {
    Check(ChoiceFits(row.at("widths").get<std::vector<double>>(), row.at("width").get<double>()) ==
              row.at("fits").get<bool>(),
          "choice " + row.dump());
  }
  for (const Json& row : vectors.at("actions")) {
    Check(ActionsShown(row.at("count").get<int>()) == row.at("shown").get<int>(), "actions " + row.dump());
  }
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
  std::cout << "sidecar kit: " << gChecks << " checks, " << gFailures << " failed\n";
  return gFailures == 0 ? 0 : 1;
}
