// What the screens of the Bot's programs work out for themselves, apart from how they
// draw it: what a route names, how many boxes or cells fit in a width, where a line's
// arrow lies, which step of an export shows, a change's lines, a day as the sdk writes it,
// and which program's end is told next.
//
// Pure and header-only: tools/sidecar-programs-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace urnw::sidecar::bot {

// ---- routes ------------------------------------------------------------------

// The first of an argument's ids where it names a program, and no agent.
inline constexpr std::string_view kProgramRoute = "program";

// Whose plan T25 shows: the run a program shows, or a run by its agent on this device.
struct PlanRoute {
  std::string programId;
  std::string agentId;
  std::string runId;

  bool operator==(const PlanRoute&) const = default;
};
// Of the ids in a route's argument.
inline PlanRoute PlanRouteOf(const std::vector<std::string>& ids) {
  if (ids.size() < 2) return {};
  if (ids[0] != kProgramRoute) return {.programId = {}, .agentId = ids[0], .runId = ids[1]};
  return {.programId = ids[1], .agentId = {}, .runId = ids.size() < 3 ? std::string() : ids[2]};
}

// ---- a run that didn't start --------------------------------------------------

// Its sentence in the catalogue, and which of the refusal's names stand in it.
struct RunRefusedLine {
  enum class Names { None, Agent, AgentModel, Input, Place };
  const char* key = nullptr;
  Names names = Names::None;
};
// By the sdk's reason; one that this app doesn't know is a run that didn't start.
inline RunRefusedLine RunRefusedLineOf(std::string_view reasonId) {
  using Names = RunRefusedLine::Names;
  struct Line {
    std::string_view reason;
    RunRefusedLine words;
  };
  static constexpr Line kLines[]{
      {"input", {"programs_run_refused_input", Names::Input}},
      {"nothing", {"programs_run_refused_nothing"}},
      {"profile", {"programs_run_refused_profile", Names::Agent}},
      {"profile_here", {"programs_run_refused_profile_here", Names::Agent}},
      {"model", {"programs_run_refused_model", Names::AgentModel}},
      {"disclosure", {"programs_run_refused_disclosure"}},
      {"tools", {"programs_run_refused_tools", Names::AgentModel}},
      {"import", {"programs_run_refused_import"}},
      {"due", {"programs_run_refused_due"}},
      {"place", {"programs_run_refused_place", Names::Place}},
      {"place_of_skill", {"programs_run_refused_place_of_skill", Names::Place}},
      {"tier", {"programs_run_refused_tier", Names::Place}},
      {"changed", {"programs_run_refused_changed"}},
      {"unsure", {"programs_run_refused_unsure"}},
  };
  for (const Line& line : kLines) {
    if (line.reason == reasonId) return line.words;
  }
  return {"programs_run_refused_failed"};
}
// The button of its way out, null where that is a field of the form or there is none.
inline const char* RunWayKey(std::string_view wayId) {
  if (wayId == "model") return "programs_run_way_model";
  if (wayId == "models") return "programs_run_way_models";
  if (wayId == "disclosure") return "programs_run_way_disclosure";
  if (wayId == "enclave") return "programs_run_way_enclave";
  if (wayId == "import") return "programs_run_way_import";
  return nullptr;
}

// ---- the drawing of a program's agents ---------------------------------------

// The least width of an agent's box with the gap beside it, at the usual text size.
inline constexpr double kGraphCell = 152;

// How many agents stand side by side in `width`: at least one.
inline int64_t GraphColumns(double width, double textScale) {
  return std::max<int64_t>(1, static_cast<int64_t>(width / (kGraphCell * std::max(textScale, 1.0))));
}

struct GraphPoint {
  double x = 0;
  double y = 0;
};

// The two ends of an arrow's strokes at `to`, for a line that comes from `from`. Both are
// `to` where the line has no length.
inline std::array<GraphPoint, 2> ArrowAt(GraphPoint from, GraphPoint to, double size) {
  const double length = std::hypot(to.x - from.x, to.y - from.y);
  if (length <= 0) return {to, to};
  const double x = (to.x - from.x) / length * size;
  const double y = (to.y - from.y) / length * size;
  // back along the line, and half as far to each side
  return {GraphPoint{to.x - x - y / 2, to.y - y + x / 2}, GraphPoint{to.x - x + y / 2, to.y - y - x / 2}};
}

// ---- the items of a step -----------------------------------------------------

// Each cell of the strip is wide enough to press.
inline constexpr double kCellWidth = 48;

inline int64_t CellsIn(double width) { return std::max<int64_t>(1, static_cast<int64_t>(width / kCellWidth)); }

// The numbers of the first and the last item of each cell, from 1.
inline std::vector<std::pair<int64_t, int64_t>> CellRanges(const std::vector<int64_t>& counts) {
  std::vector<std::pair<int64_t, int64_t>> ranges;
  int64_t before = 0;
  for (const int64_t count : counts) {
    ranges.emplace_back(before + 1, before + count);
    before += count;
  }
  return ranges;
}

// ---- a change ----------------------------------------------------------------

// Lines of a change that follow one another and are of one kind, drawn as one text. A
// line put in or taken out begins with its sign, so the colour is never all that says it.
struct DiffBlock {
  std::string kind;
  std::string text;
  // of a fold: how many lines the same it stands for
  int64_t count = 0;
};
// `Line` is the sdk's SidecarDiffLine.
template <class Line>
std::vector<DiffBlock> DiffBlocksOf(const std::vector<Line>& lines, std::string_view added, std::string_view removed,
                                    std::string_view fold) {
  std::vector<DiffBlock> blocks;
  for (const Line& line : lines) {
    const bool folds = line.kind == fold;
    if (blocks.empty() || folds || blocks.back().kind != line.kind) {
      blocks.push_back({line.kind, {}, folds ? line.count : 0});
    } else {
      blocks.back().text += "\n";
    }
    if (folds) continue;
    // U+2212, as wide as the plus
    blocks.back().text += line.kind == added ? "+ " : line.kind == removed ? "\xE2\x88\x92 " : "  ";
    blocks.back().text += line.text;
  }
  return blocks;
}

// ---- a day -------------------------------------------------------------------

// YYYY-MM-DD, as the sdk writes the day of a schedule. None for anything else.
inline std::optional<std::chrono::year_month_day> DayOf(std::string_view text) {
  if (text.size() != 10 || text[4] != '-' || text[7] != '-') return {};
  int parts[3] = {};
  for (size_t i = 0, part = 0; i < text.size(); ++i) {
    if (i == 4 || i == 7) {
      ++part;
    } else if (text[i] < '0' || '9' < text[i]) {
      return {};
    } else {
      parts[part] = parts[part] * 10 + (text[i] - '0');
    }
  }
  const std::chrono::year_month_day day{std::chrono::year(parts[0]), std::chrono::month(static_cast<unsigned>(parts[1])),
                                        std::chrono::day(static_cast<unsigned>(parts[2]))};
  return day.ok() ? std::optional(day) : std::nullopt;
}
inline std::string DateText(const std::chrono::year_month_day& day) {
  return std::format("{:04}-{:02}-{:02}", static_cast<int>(day.year()), static_cast<unsigned>(day.month()),
                     static_cast<unsigned>(day.day()));
}

// ---- a program that leaves -----------------------------------------------------

// The steps of T15 and T16. The whole program is reviewed as the page opens, so what
// leaves stands under the choices and changes with them; a smaller one takes each step in
// turn.
enum class ArchiveStep { Choices, Editor, Proposal, Contents };

struct ArchiveState {
  bool forGoal = false;
  // what is there: the editor's terms, its proposal, and what would leave
  bool terms = false;
  bool proposal = false;
  bool contents = false;
  // the file or the share was asked for, or is done
  bool sent = false;
  bool done = false;
};

inline ArchiveStep ArchiveStepOf(const ArchiveState& state) {
  if (state.contents && (state.forGoal || state.sent)) return ArchiveStep::Contents;
  if (!state.forGoal) return ArchiveStep::Choices;
  if (state.proposal) return ArchiveStep::Proposal;
  return state.terms ? ArchiveStep::Editor : ArchiveStep::Choices;
}
// Whether the step is a page over the choices, whose Back goes to the step before.
inline bool HasStepBack(const ArchiveState& state) {
  return state.forGoal && !state.done && ArchiveStepOf(state) != ArchiveStep::Choices;
}

// Whom a link is for, by the sdk's SidecarShare* audience. The page says who can read
// what only for the two words it knows. For any other it says nothing, and makes no link.
enum class LinkFor { Unsaid, Team, AnyAccount };

inline LinkFor LinkForOf(std::string_view audience) {
  if (audience == "team") return LinkFor::Team;
  if (audience == "anyone") return LinkFor::AnyAccount;
  return LinkFor::Unsaid;
}

// Whether the person picks whom a link is for: of a share that isn't sent, where the
// network's own setting leaves more than one.
inline bool PicksAudience(bool shares, bool sent, size_t audiences) { return shares && !sent && 1 < audiences; }

// ---- the system's notifications ----------------------------------------------

// Which program's end is told next (ProgramNotices.h), by the keys of the sdk's notices.
// Windows shows one notification of an app at a time, and a newer one takes its place, so
// several ends go one after another. The sdk keeps each until it hears that it was told,
// and then still has it in a snapshot that was on its way.
class NoticeLine {
 public:
  // The notices of a snapshot, in its order.
  void Take(std::vector<std::string> keys) {
    keys_ = std::move(keys);
    std::erase_if(told_, [this](const std::string& key) { return std::ranges::find(keys_, key) == keys_.end(); });
  }
  // The one to show now, "" for none or while the last one has its time.
  std::string Next() const {
    if (rests_) return {};
    const auto next = std::ranges::find_if(keys_, [this](const std::string& key) { return !told_.contains(key); });
    return next == keys_.end() ? std::string() : *next;
  }
  // Windows was asked to show `key`. One that it refused is asked for again.
  void Asked(const std::string& key, bool shown) {
    if (shown) told_.insert(key);
    rests_ = true;
  }
  void Rested() { rests_ = false; }

 private:
  std::vector<std::string> keys_;
  std::set<std::string> told_;
  bool rests_ = false;
};

// Shows the next one by `show`, which says whether Windows took it, and only for one that it
// took is `told` called: the sdk then never gives it again. True where Windows was asked, and
// the line now rests. Where the person turned the app's notifications off, nothing is asked
// or told, and it stays for the page.
template <class Show, class Told>
bool TellNext(NoticeLine& line, bool permitted, const Show& show, const Told& told) {
  if (!permitted) return false;
  const std::string key = line.Next();
  if (key.empty()) return false;
  const bool shown = show(key);
  line.Asked(key, shown);
  if (shown) told(key);
  return true;
}

}  // namespace urnw::sidecar::bot
