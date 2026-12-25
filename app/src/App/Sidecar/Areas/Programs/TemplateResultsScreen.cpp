// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/TemplateResultsScreen.h"

#include <cmath>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/AgentParts.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/ReviewParts.h"
#include "Sidecar/Areas/Programs/DiffParts.h"
#include "Sidecar/Areas/Programs/ProgramParts.h"
#include "Sidecar/Areas/Programs/TemplateSamples.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarTemplateResultsViewController;
using Snapshot = urnet::SidecarTemplateResultsSnapshot;
using Check = urnet::SidecarTemplateCheckRow;
using Finding = urnet::SidecarTemplateFinding;

// the sheets: what one draft changes, by its kind, and the skill that was written
std::string RuleKeyOf(const std::string& draftKind) { return draftKind + "-rule"; }
constexpr char kSkill[] = "skill";

constexpr double kMillisPerMinute = 60'000;

// "38%" of 0.38
hstring PartText(double part) { return ShareText(std::llround(part * 100)); }
// "+14"
std::wstring PointsIn(int64_t points) {
  return InSentence(Signed(points < 0 ? L'\x2212' : L'+', hstring{CountIn(std::abs(points))}));
}
hstring FromTo(const hstring& from, const wchar_t* between, const hstring& to) {
  return LeftToRight(std::wstring{from} + between + std::wstring{to});
}

// "Helps: +14 points", or how far it may help or hurt where nothing was found.
hstring VerdictWords(const urnet::SidecarTemplateEffect& effect) {
  if (effect.verdict == urnet::SidecarTemplateHelps) {
    return Say("templates_verdict_points", std::wstring{Loc("templates_helps")}, PointsIn(effect.gain_points));
  }
  if (effect.verdict == urnet::SidecarTemplateHurts) {
    return Say("templates_verdict_points", std::wstring{Loc("templates_hurts")}, PointsIn(effect.gain_points));
  }
  if (effect.verdict == urnet::SidecarTemplateCostsMore) return Loc("templates_costs");
  // no points: its text wasn't judged
  if (effect.verdict == urnet::SidecarTemplateRarelyOpened) return Loc("templates_rarely_opened");
  return Say("templates_verdict_none", CountIn(effect.up_to_points));
}
// The verdict, or why there is none: a library may need no skill, or its draft was dropped.
hstring ReportWords(const urnet::SidecarTemplateReport& report) {
  if (report.effect) return VerdictWords(*report.effect);
  if (report.teach_state_id == urnet::SidecarTemplateTeachNotNeeded) return Loc("templates_teach_not_needed");
  return Loc("templates_draft_dropped");
}

hstring DraftTitle(const std::string& kind) {
  if (kind == urnet::SidecarTemplateDraftAgents) return Loc("templates_agents");
  if (kind == urnet::SidecarTemplateDraftDescription) return Loc("templates_draft_description");
  return Loc("templates_repo_draft");
}

// "Opened in 31 of 36 runs", with the runs that nothing is known of beside it and in no rate.
hstring OpenedWords(const std::optional<urnet::SidecarTemplateOpenings>& openings) {
  if (!openings) return {};
  hstring rate;
  hstring notKnown;
  if (0 < openings->known_count) {
    rate = Say("templates_opened", CountIn(openings->opened_count), CountIn(openings->known_count));
  }
  if (0 < openings->not_known_count) {
    notKnown = SayCount("templates_opened_not_known", openings->not_known_count, CountIn(openings->not_known_count));
  }
  return FactsLine({rate, notKnown});
}

// Those that say something, each on a line of its own.
hstring LinesOf(const std::vector<hstring>& lines) {
  std::wstring all;
  for (const hstring& line : lines) {
    if (line.empty()) continue;
    if (!all.empty()) all += L"\n";
    all += line;
  }
  return hstring{all};
}

hstring CheckName(const Check& check) { return FactsLine({NameText(check.tool), NameText(check.language)}); }

// The sdk has no address for a pull request, so its row opens nothing.
kit::Row PullRow(std::string at, const urnet::SidecarTemplatePull& pull, const hstring& what) {
  return {.key = std::move(at), .title = NameText(pull.name), .whole = true, .supporting = FactsLine({what, PullWords(pull.ci)})};
}

class ResultsScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  ResultsScreen(const ScreenContext& context, bool reporting)
      : ControllerScreen(context, reporting ? Loc("templates_evaluation") : Loc("templates_checks")),
        reporting_(reporting),
        sheet_([this](const std::string&) { return SheetNow(); }, [this](const std::string&) { OpenSheet({}); }) {}

  void OpenController() {
    Open([id = route().argument, reporting = reporting_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return reporting ? sidecar.openTemplateReportViewController(api, id) : sidecar.openTemplateChecksViewController(api, id);
    });
  }
  // What one draft changes, or the skill that was written; "" for none.
  void OpenSheet(const std::string& sheet) {
    open_ = sheet;
    DrawSheet();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    const std::wstring failed{Loc("load_failed")};
    std::vector<kit::Item> items{ReadItem(
        snapshot, {.empty = std::wstring{reporting_ ? Loc("templates_no_report") : Loc("templates_no_checks_yet")},
                   .failed = failed,
                   .unavailable = {},
                   .notAllowed = std::wstring{Loc("models_not_allowed")}})};
    if (snapshot && HasContent(*snapshot)) {
      AddSaid(items, "problem", ReviewProblemWords(snapshot->problem), kit::Tone::Danger);
      if (snapshot->checks) AddChecks(items, *snapshot->checks);
      if (snapshot->report) AddReport(items, *snapshot->report);
    }
    Show(std::move(items));
    DrawSheet();
  }

 private:
  // ---- the checks ----

  void AddChecks(std::vector<kit::Item>& items, const urnet::SidecarTemplateChecks& checks) {
    kit::Group pulls;
    if (checks.open) pulls.rows.push_back(PullRow("open", *checks.open, {}));
    if (checks.changes) pulls.rows.push_back(PullRow("changes", *checks.changes, Loc("templates_check_changes")));
    if (!pulls.rows.empty()) items.push_back({.key = "pulls", .part = std::move(pulls)});
    kit::Group group;
    // what was found stands under the check that found it
    kit::Sections found;
    for (const Check& check : ValuesOf(checks.rows)) {
      group.rows.push_back(RowOf(check));
      kit::SectionRows rows{.key = "findings:" + check.key,
                            .title = CheckName(check),
                            .urgent = check.state != urnet::SidecarTemplateCheckPassing};
      for (const Finding& finding : ValuesOf(check.findings)) rows.rows.push_back(RowOf(finding));
      if (rows.rows.empty()) continue;
      found.totalCount += static_cast<int64_t>(rows.rows.size());
      found.groups.push_back(std::move(rows));
    }
    if (!group.rows.empty()) items.push_back({.key = "checks", .part = std::move(group)});
    if (!found.groups.empty()) items.push_back({.key = "findings", .part = std::move(found)});
    if (checks.fast) AddFastTests(items, *checks.fast);
  }
  kit::Row RowOf(const Check& check) {
    std::vector<hstring> facts;
    if (check.has_counts) {
      facts.push_back(Say("templates_fixed_left", CountIn(check.fixed_count), CountIn(check.left_count)));
      if (check.nano_usd_per_fix != 0) {
        facts.push_back(hstring{std::wstring{Loc("templates_per_fix")} + L" " + PriceIn(check.nano_usd_per_fix)});
      }
      if (check.millis_per_fix != 0) facts.push_back(TookText(check.millis_per_fix));
    }
    if (check.reported_count != 0) {
      facts.push_back(Say("templates_record", CountIn(check.acted_on_count), CountIn(check.reported_count),
                          CountIn(check.not_useful_count)));
    }
    if (check.holds) facts.push_back(Loc("templates_holds"));
    const hstring word = TemplateCheckWord(check.state);
    kit::End end = kit::End::Value(word);
    if (shown_->sending_key == check.key) {
      end = kit::End::Busy(word);
    } else if (check.can_resume) {
      end = kit::End::Act({.label = Loc("templates_resume"),
                           .run = [this, version = shown_->checks_version, key = check.key] {
                             Act([=](const Controller& c) { c.resume(version, key); });
                           }});
      facts.insert(facts.begin(), word);
    } else if (check.state == urnet::SidecarTemplateCheckPassing) {
      end = kit::End::Status(kit::Dot::Good, word);
    } else if (check.state == urnet::SidecarTemplateCheckFindings) {
      end = kit::End::Status(kit::Dot::Caution, word);
    }
    return {.key = "check:" + check.key,
            .title = CheckName(check),
            .whole = true,
            .supporting = FactsLine(facts),
            .end = std::move(end)};
  }
  // The rule, then all that the check said of it, then where it is and what would fix it.
  kit::Row RowOf(const Finding& finding) {
    const hstring useless = Loc("templates_not_useful");
    const hstring place = FactsLine({PathText(finding.place), NameText(finding.fix)});
    const hstring message = NameText(finding.message);
    kit::End end;
    if (shown_->sending_key == finding.key) {
      end = kit::End::Busy(useless);
    } else if (finding.not_useful) {
      end = kit::End::Value(useless);
    } else if (finding.can_mark) {
      end = kit::End::Act({.label = useless, .run = [this, version = shown_->checks_version, key = finding.key] {
                             Act([=](const Controller& c) { c.mark(version, key); });
                           }});
    }
    std::wstring under{finding.rule.empty() ? hstring{} : message};
    if (!under.empty() && !place.empty()) under += L"\n";
    under += place;
    return {.key = "finding:" + finding.key,
            .title = finding.rule.empty() ? message : NameText(finding.rule),
            .whole = true,
            .supporting = hstring{under},
            .end = std::move(end)};
  }
  void AddFastTests(std::vector<kit::Item>& items, const urnet::SidecarTemplateFastTests& fast) {
    kit::Group group{{{.key = "fast",
                       .title = Say("templates_nine_in_ten", InSentence(TookText(fast.p90_millis))),
                       .whole = true,
                       .supporting = Say("templates_fast_budget", InSentence(TookText(fast.budget_millis))),
                       .end = fast.within_budget ? kit::End::Status(kit::Dot::Good, Loc("templates_within"))
                                                 : kit::End::Status(kit::Dot::Caution, Loc("templates_over"))}}};
    for (const auto& slow : ValuesOf(fast.slowest)) {
      group.rows.push_back({.key = "test:" + slow.test,
                            .title = NameText(slow.test),
                            .whole = true,
                            .end = kit::End::Value(TookText(slow.millis))});
    }
    items.push_back({.key = "fast-title", .part = kit::SectionTitle{Loc("templates_fast_tests")}});
    items.push_back({.key = "fast", .part = std::move(group)});
  }

  // ---- the report ----

  // The verdict first and in words, then with and without the rule or the skill, then how
  // it was measured.
  void AddReport(std::vector<kit::Item>& items, const urnet::SidecarTemplateReport& report) {
    const bool ofSkill = !report.skill.empty();
    // where no skill was written, its path is no file
    const bool unwritten = !report.effect && !report.library.empty();
    kit::Group verdict{{{.key = "verdict",
                         .title = ReportWords(report),
                         .whole = true,
                         .supporting = unwritten ? NameText(report.library) : PathText(report.path)}}};
    if (report.effect && report.effect->clearer_description) {
      verdict.rows.push_back({.key = "clearer", .title = Loc("templates_opened_clearer"), .whole = true});
    }
    if (report.removal) {
      verdict.rows.push_back(
          PullRow("removal", *report.removal, Loc(ofSkill ? "templates_removes_skill" : "templates_removes_rule")));
    }
    if (report.effect && !report.library.empty()) AddTaught(verdict, report);
    items.push_back({.key = "verdict", .part = std::move(verdict)});
    kit::Group scores;
    for (const auto& score : ValuesOf(report.scores)) {
      const size_t at = scores.rows.size();
      hstring wording = NameText(score.text);
      // the first runs are always the ones without; a skill's text is a whole file, so the
      // others are told apart by their place: the skill as it stands, then its rewordings
      if (at == 0) {
        wording = Loc(ofSkill ? "templates_without_skill" : "templates_without_rule");
      } else if (ofSkill) {
        wording = Loc(at == 1 ? "templates_with_skill" : "templates_skill_reworded");
      }
      const hstring opened = at == 1 && report.always_read ? Loc("templates_always_read") : OpenedWords(score.openings);
      scores.rows.push_back(RowOf(score, wording, opened, "score-" + std::to_string(at)));
    }
    if (!scores.rows.empty()) {
      items.push_back({.key = "scores-title",
                       .part = kit::SectionTitle{Loc(ofSkill ? "templates_skill_wordings" : "templates_wordings")}});
      items.push_back({.key = "scores", .part = std::move(scores)});
    }
    for (const auto& draft : ValuesOf(report.drafts)) AddDraft(items, draft);
    if (0 < report.dropped_draft_count) {
      items.push_back({.key = "dropped", .part = kit::Note{Loc("templates_draft_dropped")}});
    }
    AddMeasured(items, report);
  }
  // The skill that was written for a library, which opens whole, and the pull request that
  // adds it.
  void AddTaught(kit::Group& group, const urnet::SidecarTemplateReport& report) {
    const hstring split = Say("templates_teach_split", CountIn(static_cast<int64_t>(ValuesOf(report.drafted_from).size())),
                              CountIn(static_cast<int64_t>(ValuesOf(report.tasks).size())));
    kit::Row skill{.key = kSkill,
                   .title = NameText(report.skill),
                   .whole = true,
                   .supporting = LinesOf({NameText(report.library), split})};
    if (report.skill_lines) {
      skill.end = kit::End::Go();
      skill.press = [this] { OpenSheet(kSkill); };
    }
    group.rows.push_back(std::move(skill));
    if (report.addition) {
      group.rows.push_back(PullRow("addition", *report.addition,
                                   FactsLine({Loc("templates_adds_skill"), Loc("templates_draft_pull")})));
    }
  }
  static kit::Row RowOf(const urnet::SidecarTemplateScore& score, const hstring& wording, const hstring& opened,
                        std::string at) {
    // the rule's own words are a sentence or more, and stand whole under the figure
    std::vector<hstring> under{
        wording,
        FactsLine({Say("templates_pass_all", InSentence(PartText(score.pass_all))),
                   score.has_per_pass
                       ? hstring{std::wstring{Loc("templates_per_pass")} + L" " + PriceIn(score.nano_usd_per_pass)}
                       : hstring{},
                   score.has_per_pass ? WaitText(std::llround(score.minutes_per_pass * kMillisPerMinute)) : hstring{}}),
        opened};
    // the model chose those runs: it stands under the rate and is no verdict
    if (score.openings && score.openings->has_gain) {
      under.push_back(Say("templates_opened_gain", PointsIn(score.openings->gain_points)));
      under.push_back(Loc("templates_opened_gain_note"));
    }
    return {.key = std::move(at), .title = PartText(score.pass), .supporting = LinesOf(under)};
  }
  void AddDraft(std::vector<kit::Item>& items, const urnet::SidecarTemplateDraft& draft) {
    const std::string rule = RuleKeyOf(draft.kind_id);
    kit::Group group{{{.key = rule + "-verdict",
                       .title = VerdictWords(draft.effect.value_or(urnet::SidecarTemplateEffect{})),
                       .whole = true,
                       .supporting = NameText(draft.model)}}};
    if (draft.before && draft.after) {
      const hstring before = OpenedWords(draft.before->openings);
      const hstring after = OpenedWords(draft.after->openings);
      group.rows.push_back({.key = rule + "-rate",
                            .title = Loc("templates_pass_rate"),
                            .supporting = before.empty() || after.empty()
                                              ? LinesOf({before, after})
                                              : FromTo(hstring{InSentence(before)}, L" \x2192 ", hstring{InSentence(after)}),
                            .end = kit::End::Value(FromTo(PartText(draft.before->pass), L" \x2192 ", PartText(draft.after->pass)))});
    }
    group.rows.push_back({.key = rule,
                          .title = Loc("templates_changed_rule"),
                          .end = kit::End::Go(),
                          .press = [this, rule] { OpenSheet(rule); }});
    if (draft.pull) group.rows.push_back(PullRow(rule + "-pull", *draft.pull, {}));
    items.push_back({.key = rule + "-title", .part = kit::SectionTitle{DraftTitle(draft.kind_id)}});
    items.push_back({.key = rule, .part = std::move(group)});
  }
  static void AddMeasured(std::vector<kit::Item>& items, const urnet::SidecarTemplateReport& report) {
    kit::Group group;
    const auto fact = [&group](const char* at, const hstring& title, const hstring& text) {
      group.rows.push_back({.key = at, .title = title, .end = kit::End::Value(text)});
    };
    // none where nothing was compared
    if (report.effect) {
      const urnet::SidecarTemplateEffect& effect = *report.effect;
      fact("interval", Loc("templates_interval"), FromTo(PartText(effect.low), L" \x2013 ", PartText(effect.high)));
      fact("margin", Loc("templates_margin"), PartText(effect.margin));
      fact("minimum", Loc("templates_minimum"), ShareText(effect.minimum_points));
      fact("spread", Loc("templates_spread"), PartText(effect.wording_spread));
    }
    fact("runs", Loc("templates_runs"), hstring{CountIn(report.total_run_count)});
    group.rows.push_back({.key = "model",
                          .title = Loc("bot_run_models_title"),
                          .supporting = NameText(report.cli),
                          .end = kit::End::Value(NameText(report.model))});
    group.rows.push_back({.key = "tasks", .title = Loc("templates_tasks"), .supporting = NamesText(report.tasks)});
    if (!report.sha256.empty()) {
      group.rows.push_back({.key = "digest",
                            .title = winrt::to_hstring(report.sha256),
                            .code = true,
                            .whole = true,
                            .supporting = Loc("programs_file_digest")});
    }
    items.push_back({.key = "measured-title", .part = kit::SectionTitle{Loc("templates_how_measured")}});
    items.push_back({.key = "measured", .part = std::move(group)});
  }

  // ---- what a draft changes, and the skill that was written ----

  const urnet::SidecarTemplateDraft* DraftNow() const {
    if (open_.empty() || !shown_ || !shown_->report) return nullptr;
    for (const auto& draft : ValuesOf(shown_->report->drafts)) {
      if (open_ == RuleKeyOf(draft.kind_id)) return &draft;
    }
    return nullptr;
  }
  bool ShowsSkill() const { return open_ == kSkill && shown_ && shown_->report && shown_->report->skill_lines; }
  void DrawSheet() { sheet_.Show(root(), context(), ShowsSkill() || DraftNow() ? open_ : std::string()); }
  SheetParts SheetNow() const {
    if (ShowsSkill()) {
      const urnet::SidecarTemplateReport& report = *shown_->report;
      return LinesSheet(NameText(report.skill), ValuesOf(report.skill_lines), NamesText(report.drafted_from),
                        NamesText(report.tasks));
    }
    const urnet::SidecarTemplateDraft& draft = *DraftNow();
    return LinesSheet(Loc("templates_changed_rule"), ValuesOf(draft.lines), NamesText(draft.drafted_from),
                      NamesText(draft.measured_on));
  }
  // The lines, and the tasks that they were drafted from and measured on.
  static SheetParts LinesSheet(const hstring& title, const std::vector<urnet::SidecarDiffLine>& lines,
                               const hstring& draftedFrom, const hstring& measuredOn) {
    SheetParts parts{.title = title};
    parts.items.push_back(DiffItem("lines", lines));
    parts.items.push_back({.key = "tasks",
                           .part = kit::Facts{{{Loc("templates_drafted"), draftedFrom},
                                               {Loc("templates_measured"), measuredOn}}}});
    return parts;
  }

  const bool reporting_;
  std::optional<Snapshot> shown_;
  // the sheet that is open, "" for none
  std::string open_;
  // last, so it closes while what it draws still stands
  OneSheet sheet_;
};

}  // namespace

void AddTemplateResults(Areas& areas) {
  for (const bool reporting : {false, true}) {
    areas.AddScreen(reporting ? "T53" : "T52", [reporting](const ScreenContext& context) {
      auto screen = std::make_shared<ResultsScreen>(context, reporting);
      screen->OpenController();
      return screen;
    });
  }
  const auto add = [&areas](const char* name, Snapshot sample, bool reporting, const std::string& sheet = {}) {
    AddBotPreview(areas, name, {}, [sample = std::move(sample), reporting, sheet](const ScreenContext& context) {
      auto screen = std::make_shared<ResultsScreen>(context, reporting);
      screen->ShowSample(sample);
      if (!sheet.empty()) screen->OpenSheet(sheet);
      return screen;
    });
  };
  add("programs.checks", SampleTemplateChecks(), false);
  add("programs.checks-none", SampleNoChecks(), false);
  add("programs.report", SampleTemplateReport(), true);
  add("programs.report-rule", SampleTemplateReport(), true, RuleKeyOf(urnet::SidecarTemplateDraftRepository));
  add("programs.report-skill", SampleSkillReport(), true);
  add("programs.report-library", SampleLibraryReport(urnet::SidecarTemplateTeachMeasured), true);
  add("programs.report-library-skill", SampleLibraryReport(urnet::SidecarTemplateTeachMeasured), true, kSkill);
  add("programs.report-library-not-needed", SampleLibraryReport(urnet::SidecarTemplateTeachNotNeeded), true);
  add("programs.report-library-dropped", SampleLibraryReport(urnet::SidecarTemplateTeachDropped), true);
}

}  // namespace urnw::sidecar::bot
