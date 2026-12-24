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

// of the two drafts, whose changed rule is open
constexpr char kAgentsRule[] = "agents-rule";
constexpr char kRepositoryRule[] = "repository-rule";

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
  return Say("templates_verdict_none", CountIn(effect.up_to_points));
}

hstring CheckName(const Check& check) { return FactsLine({NameText(check.tool), NameText(check.language)}); }

// The sdk has no address for a pull request, so its row opens nothing.
kit::Row PullRow(const char* at, const urnet::SidecarTemplatePull& pull, const hstring& what) {
  return {.key = at, .title = NameText(pull.name), .whole = true, .supporting = FactsLine({what, PullWords(pull.ci)})};
}

class ResultsScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  ResultsScreen(const ScreenContext& context, bool reporting)
      : ControllerScreen(context, reporting ? Loc("templates_evaluation") : Loc("templates_checks")),
        reporting_(reporting),
        sheet_([this](const std::string& sheet) { return RuleSheet(sheet); }, [this](const std::string&) { OpenRule({}); }) {}

  void OpenController() {
    Open([id = route().argument, reporting = reporting_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return reporting ? sidecar.openTemplateReportViewController(api, id) : sidecar.openTemplateChecksViewController(api, id);
    });
  }
  // What one draft changes in the rule, "" for none.
  void OpenRule(const std::string& rule) {
    open_ = rule;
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

  // The verdict first and in words, then with and without the rule, then how it was
  // measured.
  void AddReport(std::vector<kit::Item>& items, const urnet::SidecarTemplateReport& report) {
    const urnet::SidecarTemplateEffect effect = report.effect.value_or(urnet::SidecarTemplateEffect{});
    kit::Group verdict{
        {{.key = "verdict", .title = VerdictWords(effect), .whole = true, .supporting = PathText(report.path)}}};
    if (report.removal) verdict.rows.push_back(PullRow("removal", *report.removal, Loc("templates_removes_rule")));
    items.push_back({.key = "verdict", .part = std::move(verdict)});
    kit::Group scores;
    for (const auto& score : ValuesOf(report.scores)) {
      const bool without = scores.rows.empty();
      scores.rows.push_back(RowOf(score, without ? Loc("templates_without_rule") : NameText(score.text),
                                  "score-" + std::to_string(scores.rows.size())));
    }
    if (!scores.rows.empty()) {
      items.push_back({.key = "scores-title", .part = kit::SectionTitle{Loc("templates_wordings")}});
      items.push_back({.key = "scores", .part = std::move(scores)});
    }
    for (const auto& draft : ValuesOf(report.drafts)) AddDraft(items, draft);
    AddMeasured(items, report, effect);
  }
  static kit::Row RowOf(const urnet::SidecarTemplateScore& score, const hstring& wording, std::string at) {
    // the rule's own words are a sentence or more, and stand whole under the figure
    std::wstring under{wording};
    under += L"\n";
    under += FactsLine({Say("templates_pass_all", InSentence(PartText(score.pass_all))),
                        score.has_per_pass
                            ? hstring{std::wstring{Loc("templates_per_pass")} + L" " + PriceIn(score.nano_usd_per_pass)}
                            : hstring{},
                        score.has_per_pass ? WaitText(std::llround(score.minutes_per_pass * kMillisPerMinute)) : hstring{}});
    return {.key = std::move(at), .title = PartText(score.pass), .supporting = hstring{under}};
  }
  void AddDraft(std::vector<kit::Item>& items, const urnet::SidecarTemplateDraft& draft) {
    const std::string rule = draft.for_agents ? kAgentsRule : kRepositoryRule;
    kit::Group group{{{.key = rule + "-verdict",
                       .title = VerdictWords(draft.effect.value_or(urnet::SidecarTemplateEffect{})),
                       .whole = true,
                       .supporting = NameText(draft.model)}}};
    if (draft.before && draft.after) {
      group.rows.push_back({.key = rule + "-rate",
                            .title = Loc("templates_pass_rate"),
                            .end = kit::End::Value(FromTo(PartText(draft.before->pass), L" \x2192 ", PartText(draft.after->pass)))});
    }
    group.rows.push_back({.key = rule,
                          .title = Loc("templates_changed_rule"),
                          .end = kit::End::Go(),
                          .press = [this, rule] { OpenRule(rule); }});
    if (draft.pull) group.rows.push_back(PullRow(draft.for_agents ? "agents-pull" : "repository-pull", *draft.pull, {}));
    items.push_back({.key = rule + "-title",
                     .part = kit::SectionTitle{draft.for_agents ? Loc("templates_agents") : Loc("templates_repo_draft")}});
    items.push_back({.key = rule, .part = std::move(group)});
  }
  static void AddMeasured(std::vector<kit::Item>& items, const urnet::SidecarTemplateReport& report,
                          const urnet::SidecarTemplateEffect& effect) {
    kit::Group group;
    const auto fact = [&group](const char* at, const hstring& title, const hstring& text) {
      group.rows.push_back({.key = at, .title = title, .end = kit::End::Value(text)});
    };
    fact("interval", Loc("templates_interval"), FromTo(PartText(effect.low), L" \x2013 ", PartText(effect.high)));
    fact("margin", Loc("templates_margin"), PartText(effect.margin));
    fact("minimum", Loc("templates_minimum"), ShareText(effect.minimum_points));
    fact("spread", Loc("templates_spread"), PartText(effect.wording_spread));
    fact("runs", Loc("templates_runs"), hstring{CountIn(report.total_run_count)});
    group.rows.push_back({.key = "model",
                          .title = Loc("bot_run_models_title"),
                          .supporting = NameText(report.cli),
                          .end = kit::End::Value(NameText(report.model))});
    group.rows.push_back({.key = "tasks", .title = Loc("templates_tasks"), .supporting = NamesText(report.tasks)});
    group.rows.push_back({.key = "digest",
                          .title = winrt::to_hstring(report.sha256),
                          .code = true,
                          .whole = true,
                          .supporting = Loc("programs_file_digest")});
    items.push_back({.key = "measured-title", .part = kit::SectionTitle{Loc("templates_how_measured")}});
    items.push_back({.key = "measured", .part = std::move(group)});
  }

  // ---- what a draft changes ----

  const urnet::SidecarTemplateDraft* DraftNow() const {
    if (open_.empty() || !shown_ || !shown_->report) return nullptr;
    for (const auto& draft : ValuesOf(shown_->report->drafts)) {
      if (open_ == (draft.for_agents ? kAgentsRule : kRepositoryRule)) return &draft;
    }
    return nullptr;
  }
  void DrawSheet() { sheet_.Show(root(), context(), DraftNow() ? open_ : std::string()); }
  SheetParts RuleSheet(const std::string&) {
    const urnet::SidecarTemplateDraft& draft = *DraftNow();
    SheetParts parts{.title = Loc("templates_changed_rule")};
    parts.items.push_back(DiffItem("lines", ValuesOf(draft.lines)));
    parts.items.push_back(
        {.key = "tasks",
         .part = kit::Facts{{{Loc("templates_drafted"), NamesText(draft.drafted_from)},
                             {Loc("templates_measured"), NamesText(draft.measured_on)}}}});
    return parts;
  }

  const bool reporting_;
  std::optional<Snapshot> shown_;
  // the draft whose changed rule is open, "" for none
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
  const auto add = [&areas](const char* name, Snapshot sample, bool reporting, const std::string& rule = {}) {
    AddBotPreview(areas, name, {}, [sample = std::move(sample), reporting, rule](const ScreenContext& context) {
      auto screen = std::make_shared<ResultsScreen>(context, reporting);
      screen->ShowSample(sample);
      if (!rule.empty()) screen->OpenRule(rule);
      return screen;
    });
  };
  add("programs.checks", SampleTemplateChecks(), false);
  add("programs.checks-none", SampleNoChecks(), false);
  add("programs.report", SampleTemplateReport(), true);
  add("programs.report-rule", SampleTemplateReport(), true, kRepositoryRule);
}

}  // namespace urnw::sidecar::bot
