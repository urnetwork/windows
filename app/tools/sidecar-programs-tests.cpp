// Executable spec for the rules of the Bot's programs (App/Sidecar/Areas/Programs/
// ProgramRules.h).
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-programs-tests.cpp -o /tmp/t && /tmp/t
//
// SPDX-License-Identifier: MPL-2.0

#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#define small char
#define interface struct

#include "Sidecar/Areas/Programs/ProgramRules.h"

namespace {

using namespace urnw::sidecar::bot;

int gFailures = 0;
int gChecks = 0;

void Check(bool condition, const std::string& what) {
  ++gChecks;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

void RouteCases() {
  Check(PlanRouteOf({"program", "p1", "r1"}) == PlanRoute{"p1", "", "r1"}, "a program's plan has the program and its run");
  Check(PlanRouteOf({"program", "p1"}) == PlanRoute{"p1", "", ""}, "a program without a run is no agent's");
  Check(PlanRouteOf({"a1", "r1"}) == PlanRoute{"", "a1", "r1"}, "a run's plan has its agent and the run");
  Check(PlanRouteOf({"a1"}) == PlanRoute{} && PlanRouteOf({}) == PlanRoute{}, "less than that names no plan");
}

void GraphCases() {
  Check(GraphColumns(152 * 3, 1) == 3, "as many boxes as fit");
  Check(GraphColumns(152 * 3 - 1, 1) == 2, "and none that doesn't");
  Check(GraphColumns(152 * 4, 2) == 2, "large text takes twice the room");
  Check(GraphColumns(152 * 4, 0.5) == 4, "small text doesn't make a box smaller");
  Check(GraphColumns(0, 1) == 1, "one at least");
  const auto down = ArrowAt({10, 0}, {10, 40}, 6);
  Check(down[0].x == 7 && down[0].y == 34 && down[1].x == 13 && down[1].y == 34, "an arrow opens back along its line");
  const auto across = ArrowAt({40, 5}, {0, 5}, 6);
  Check(across[0].x == 6 && across[1].x == 6 && across[0].y + across[1].y == 10, "also where it points to the start");
  const auto none = ArrowAt({3, 3}, {3, 3}, 6);
  Check(none[0].x == 3 && none[0].y == 3 && none[1].x == 3, "a line of no length has no arrow, and no number that is none");
}

void CellCases() {
  Check(CellsIn(48 * 7 + 47) == 7, "each cell is wide enough to press");
  Check(CellsIn(10) == 1, "one cell at least");
  using Ranges = std::vector<std::pair<int64_t, int64_t>>;
  Check(CellRanges({60, 60, 40}) == Ranges{{1, 60}, {61, 120}, {121, 160}}, "a cell says the items it is of");
  Check(CellRanges({}).empty(), "no cells have no items");
}

struct Line {
  std::string kind;
  std::string text;
  int64_t count = 0;
};

void DiffCases() {
  const auto blocks = DiffBlocksOf<Line>({{"same", "a"}, {"removed", "b"}, {"removed", ""}, {"added", "c"}, {"fold", "", 12},
                                          {"fold", "", 3}, {"same", "d"}},
                                         "added", "removed", "fold");
  Check(blocks.size() == 6, "lines of a kind that follow are one text");
  Check(blocks[0].text == "  a" && blocks[5].text == "  d", "a line that stays has no sign and stands in line with the others");
  Check(blocks[1].text == "\xE2\x88\x92 b\n\xE2\x88\x92 ", "each line taken out has its sign, an empty one too");
  Check(blocks[2].text == "+ c", "and each put in");
  Check(blocks[3].count == 12 && blocks[4].count == 3 && blocks[3].text.empty(), "a fold says its number and is no line");
  Check(DiffBlocksOf<Line>({}, "added", "removed", "fold").empty(), "nothing changed is nothing drawn");
}

void RefusedCases() {
  using Names = RunRefusedLine::Names;
  for (const char* reason : {"input", "nothing", "profile", "profile_here", "model", "disclosure", "tools", "import", "due",
                             "place", "place_of_skill", "tier", "changed", "unsure", "failed"}) {
    Check(RunRefusedLineOf(reason).key == std::string("programs_run_refused_") + reason,
          std::string("a run that didn't start says why: ") + reason);
  }
  Check(RunRefusedLineOf("a_newer_one").key == std::string("programs_run_refused_failed") &&
            RunRefusedLineOf("a_newer_one").names == Names::None,
        "a reason that this app doesn't know is a run that didn't start");
  Check(RunRefusedLineOf("model").names == Names::AgentModel && RunRefusedLineOf("tools").names == Names::AgentModel &&
            RunRefusedLineOf("tier").names == Names::Place && RunRefusedLineOf("input").names == Names::Input,
        "a sentence has the names that stand in it");
  for (const char* way : {"model", "models", "disclosure", "enclave", "import"}) {
    const char* key = RunWayKey(way);
    Check(key && key == std::string("programs_run_way_") + way, std::string("a way out has its button: ") + way);
  }
  Check(!RunWayKey("") && !RunWayKey("inputs") && !RunWayKey("due") && !RunWayKey("place") && !RunWayKey("a_newer_one"),
        "a field of the form is no button");
}

void DayCases() {
  using namespace std::chrono;
  Check(DayOf("2027-02-28") == year_month_day{2027y / February / 28d}, "a day as the sdk writes it");
  Check(!DayOf("2027-02-29") && !DayOf("2027-13-01") && !DayOf("0"), "a day there never is, is none");
  Check(!DayOf("") && !DayOf("2027/02/28") && !DayOf("2027-2-28 ") && !DayOf("2027-02-2x"), "nor is another text");
  Check(DateText(2027y / February / 3d) == "2027-02-03", "written as the sdk reads it");
}

void ArchiveCases() {
  const auto state = [](bool forGoal, bool terms, bool proposal, bool contents, bool sent = false, bool done = false) {
    return ArchiveState{forGoal, terms, proposal, contents, sent, done};
  };
  const ArchiveState whole = state(false, false, false, true);
  Check(ArchiveStepOf({}) == ArchiveStep::Choices, "it opens on the choices");
  Check(ArchiveStepOf(whole) == ArchiveStep::Choices, "the whole program's contents stand under its choices");
  Check(!HasStepBack(whole), "and Back leaves the page");
  const ArchiveState sent = state(false, false, false, true, true);
  Check(ArchiveStepOf(sent) == ArchiveStep::Contents, "nothing is chosen once it was sent");
  Check(!HasStepBack(sent), "and Back leaves it to go on");
  Check(!HasStepBack(state(true, false, false, false)), "Back leaves the choices of a smaller one too");
  Check(ArchiveStepOf(state(true, true, false, false)) == ArchiveStep::Editor, "the model is reviewed before it is asked");
  Check(ArchiveStepOf(state(true, true, true, false)) == ArchiveStep::Proposal, "then what it wrote");
  const ArchiveState last = state(true, true, true, true);
  Check(ArchiveStepOf(last) == ArchiveStep::Contents && HasStepBack(last), "and last what leaves, with a way back");
  Check(!HasStepBack(state(true, true, true, true, true, true)), "nothing goes back from a file that is written");

  Check(LinkForOf("team") == LinkFor::Team, "a link for the team says so");
  Check(LinkForOf("anyone") == LinkFor::AnyAccount, "and one for any account");
  Check(PicksAudience(true, false, 2), "the person picks whom a link is for");
  Check(!PicksAudience(true, false, 1) && !PicksAudience(true, false, 0), "not where the network leaves one or none");
  Check(!PicksAudience(true, true, 2) && !PicksAudience(false, false, 2), "nor once it was sent, nor for a file");
  for (const char* const other : {"", "Team", "anyone ", "friends"}) {
    Check(LinkForOf(other) == LinkFor::Unsaid, "any other word claims nothing about who can read it");
  }
}

void NoticeCases() {
  NoticeLine line;
  Check(line.Next().empty(), "nothing ended, nothing is told");
  line.Take({"a", "b"});
  Check(line.Next() == "a", "the first end is told first");
  line.Asked("a", true);
  Check(line.Next().empty(), "the next one waits: Windows shows one at a time");
  // the snapshot was on its way as the first was told
  line.Take({"a", "b", "c"});
  Check(line.Next().empty(), "a snapshot doesn't shorten that wait");
  line.Rested();
  Check(line.Next() == "b", "none is told twice");
  line.Asked("b", false);
  Check(line.Next().empty(), "one that Windows refused isn't asked for at once");
  line.Rested();
  Check(line.Next() == "b", "but it is asked for again");
  line.Asked("b", true);
  line.Rested();
  line.Take({"c"});
  Check(line.Next() == "c", "the last one follows");
  line.Asked("c", true);
  line.Rested();
  line.Take({});
  line.Take({"c"});
  Check(line.Next() == "c", "an end that the sdk gives anew is told anew");
}

// The weekly digest (Areas/Bot/LeftOpenNotice.h), as Windows takes it or not.
void WeeklyCases() {
  NoticeLine line;
  bool permitted = true;
  bool takes = true;
  std::vector<std::string> shown;
  std::vector<std::string> told;
  const auto tell = [&] {
    return TellNext(
        line, permitted,
        [&](const std::string& key) {
          shown.push_back(key);
          return takes;
        },
        [&](const std::string& key) { told.push_back(key); });
  };
  Check(!tell() && shown.empty(), "no digest, nothing is shown");
  line.Take({"week"});
  permitted = false;
  Check(!tell() && shown.empty() && told.empty(), "with the notifications off it is neither shown nor told");
  permitted = true;
  takes = false;
  Check(tell() && shown.size() == 1 && told.empty(), "one that Windows refused is not told");
  Check(!tell() && shown.size() == 1, "and not asked for again at once");
  line.Rested();
  takes = true;
  Check(tell() && shown.size() == 2 && told == std::vector<std::string>{"week"}, "it is told once Windows took it");
  line.Rested();
  // the snapshot was on its way as it was told
  line.Take({"week"});
  Check(!tell() && shown.size() == 2 && told.size() == 1, "and shown and told once");
  line.Take({"next week"});
  Check(tell() && told.back() == "next week", "the next week's follows");
}

}  // namespace

int main() {
  RouteCases();
  GraphCases();
  CellCases();
  DiffCases();
  RefusedCases();
  DayCases();
  ArchiveCases();
  NoticeCases();
  WeeklyCases();
  std::cout << "sidecar programs: " << gChecks << " checks, " << gFailures << " failed\n";
  return gFailures == 0 ? 0 : 1;
}
