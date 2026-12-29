// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/TemplateParts.h"

#include <optional>
#include <utility>

#include "Sidecar/Areas/Bot/AgentParts.h"
#include "Sidecar/Areas/Programs/DiffParts.h"
#include "Sidecar/Areas/Programs/ProgramParts.h"
#include "Sidecar/Areas/Programs/TimeParts.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Plan = urnet::SidecarTemplatePlan;

hstring ExactText(int64_t nanoUsd) { return kit::MoneyText(nanoUsd, kit::MoneyForm::Exact); }

hstring MissingPinsWords(const Plan& plan) {
  const hstring pins = NamesText(plan.missing_pins);
  return pins.empty() ? hstring{} : hstring{std::wstring{Loc("templates_missing_pins")} + L": " + std::wstring{pins}};
}

hstring BlockedWords(const Plan& plan) {
  if (plan.blocked == urnet::SidecarTemplateProposalOnly) return Loc("templates_proposal_only");
  if (plan.blocked == urnet::SidecarTemplateNoChecks) return Loc("templates_no_checks");
  if (plan.blocked == urnet::SidecarTemplateMissingPins) return MissingPinsWords(plan);
  if (plan.blocked == urnet::SidecarTemplateNoRunner) return Loc("templates_no_runner");
  if (plan.blocked == urnet::SidecarTemplateNoModel) return Loc("templates_no_model");
  if (plan.blocked == urnet::SidecarTemplateTeachNotUsed) return Loc("templates_teach_not_used");
  if (plan.blocked == urnet::SidecarTemplateTeachHasSkill) return Loc("templates_teach_has_skill");
  if (plan.blocked == urnet::SidecarTemplateTeachTooFew && plan.teach) {
    return Paragraphs({Say("templates_teach_few", CountIn(plan.teach->measured_on_count), CountIn(plan.teach->needed_count)),
                       Say("templates_teach_add", InSentence(PathText(plan.teach->own_tasks_path)))});
  }
  return Loc("templates_unavailable");
}

hstring FileActionWords(const std::string& action) {
  if (action == urnet::SidecarTemplateFileNew) return Loc("templates_new");
  if (action == urnet::SidecarTemplateFileMerge) return Loc("templates_merged");
  if (action == urnet::SidecarTemplateFileBeside) return Loc("templates_beside");
  if (action == urnet::SidecarTemplateFileKept) return Loc("templates_kept");
  if (action == urnet::SidecarTemplateFileBaseline) return Loc("templates_baseline");
  return Loc("update");
}

void AddWhat(std::vector<kit::Item>& items, const Plan& plan) {
  kit::Group group{{{.key = "repository",
                     .title = plan.repository_name.empty() ? PathText(plan.repository) : NameText(plan.repository_name),
                     .whole = true,
                     .supporting = winrt::to_hstring(plan.base)}}};
  if (!plan.previous.empty()) {
    const std::string next = plan.template_ ? plan.template_->version : std::string();
    group.rows.push_back(
        {.key = "versions",
         .title = Loc("update"),
         .end = kit::End::Value(LeftToRight(std::wstring{NameText(plan.previous)} + L" \x2192 " + std::wstring{NameText(next)}))});
  }
  const hstring unsupported = NamesText(plan.unsupported);
  group.rows.push_back(
      {.key = "languages",
       .title = Loc("templates_languages"),
       .supporting = FactsLine(
           {NamesText(plan.languages),
            unsupported.empty() ? hstring{}
                                : hstring{std::wstring{Loc("templates_unsupported")} + L": " + std::wstring{unsupported}},
            MissingPinsWords(plan)})});
  items.push_back({.key = "what", .part = std::move(group)});
}

// The library, the tasks that its skill is written from and measured on, what that costs,
// and what it would propose.
void AddTeach(std::vector<kit::Item>& items, const Plan& plan) {
  if (!plan.teach) return;
  const urnet::SidecarTemplateTeachPlan& teach = *plan.teach;
  std::wstring tasks{Say("templates_teach_tasks", CountIn(teach.mined_count), CountIn(teach.own_count))};
  tasks += L"\n";
  tasks += Say("templates_teach_split", CountIn(teach.drafted_from_count), CountIn(teach.measured_on_count));
  kit::Group group{
      {{.key = "library", .title = NameText(teach.library), .whole = true, .supporting = hstring{tasks}}}};
  // files among them that no count holds, with every plan: a blocked one too
  std::wstring unread;
  for (const std::string& name : ValuesOf(teach.unread_tasks)) {
    unread += NameText(name);
    unread += L"\n";
  }
  if (!unread.empty()) {
    unread += Loc("templates_teach_unread_how");
    group.rows.push_back(
        {.key = "unread", .title = Loc("templates_teach_unread"), .whole = true, .supporting = hstring{unread}});
  }
  // where it can't teach, nothing runs and nothing is spent
  if (0 < teach.run_count) {
    group.rows.push_back(
        {.key = "teach-cost",
         .title = Say("templates_teach_cost", InSentence(ExactText(teach.cost_nano_usd)), CountIn(teach.run_count)),
         .whole = true,
         .supporting = teach.asks_over_nano_usd <= 0
                           ? hstring{}
                           : Say("templates_teach_asks", InSentence(ExactText(teach.asks_over_nano_usd)))});
    std::wstring paths;
    for (const std::string& path : ValuesOf(teach.skill_paths)) {
      if (!paths.empty()) paths += L"\n";
      paths += PathText(path);
    }
    group.rows.push_back(
        {.key = "proposal", .title = Loc("templates_teach_proposal"), .whole = true, .supporting = hstring{paths}});
  }
  items.push_back({.key = "teach-title", .part = kit::SectionTitle{Loc("templates_teach")}});
  items.push_back({.key = "teach", .part = std::move(group)});
}

void AddChecks(std::vector<kit::Item>& items, const Plan& plan, const PlanActs& acts) {
  if (ValuesOf(plan.checks).empty()) return;
  kit::Group group;
  for (const auto& check : ValuesOf(plan.checks)) {
    const std::string key = KeyOf(check);
    group.rows.push_back({.key = key,
                          .title = NameText(check.tool),
                          .whole = true,
                          .supporting = FactsLine({NameText(check.language), NameText(check.licence),
                                                   check.holds ? Loc("templates_holds") : hstring{}, DurationText(check.seconds)}),
                          .end = kit::End::Go(NameText(check.version)),
                          .press = [open = acts.openCheck, key] { open(key); }});
  }
  items.push_back({.key = "checks-title", .part = kit::SectionTitle{Loc("templates_checks")}});
  items.push_back({.key = "checks", .part = std::move(group)});
}

// What an update changes in the template itself comes first.
void AddFiles(std::vector<kit::Item>& items, const Plan& plan, const PlanActs& acts) {
  kit::Sections sections;
  const auto files = [&](const char* at, const hstring& title, const auto& list, bool urgent) {
    kit::SectionRows rows{.key = at, .title = title, .urgent = urgent};
    for (const auto& file : ValuesOf(list)) {
      rows.rows.push_back({.key = std::string(at) + ":" + file.key,
                           .title = PathText(file.path),
                           .whole = true,
                           .end = kit::End::Go(FileActionWords(file.action)),
                           .press = [open = acts.openFile, key = file.key] { open(key); }});
    }
    if (rows.rows.empty()) return;
    sections.totalCount += static_cast<int64_t>(rows.rows.size());
    sections.groups.push_back(std::move(rows));
  };
  files("changes", Loc("templates_changed"), plan.changes, true);
  files("files", Loc("templates_new_files"), plan.files, false);
  if (!sections.groups.empty()) items.push_back({.key = "all-files", .part = std::move(sections)});
}

void AddInstructions(std::vector<kit::Item>& items, const Plan& plan, const PlanActs& acts) {
  items.push_back({.key = "instructions-title", .part = kit::SectionTitle{Loc("agent_prefs_instructions")}});
  items.push_back(
      {.key = "instructions",
       .part = kit::Group{{{.key = "instructions",
                            .title = Loc("templates_all_instructions"),
                            // characters that don't show are said, not hidden
                            .supporting = plan.hidden_count == 0 ? hstring{}
                                                                 : SayCount("programs_hidden_characters", plan.hidden_count,
                                                                            CountIn(plan.hidden_count)),
                            .end = kit::End::Go(),
                            .press = acts.openInstructions}}}});
}

void AddRuns(std::vector<kit::Item>& items, const Plan& plan, const std::string& change, bool open, const PlanActs& acts) {
  kit::Group group{{{.key = "runner",
                     .title = Loc("bot_agent_runs_on"),
                     .end = kit::End::Value(plan.runner_name.empty() ? Loc("none") : NameText(plan.runner_name))}}};
  if (plan.when) {
    group.rows.push_back(
        {.key = "when", .title = WhenWords(*plan.when), .whole = true, .supporting = winrt::to_hstring(plan.when->zone)});
  }
  group.rows.push_back(
      {.key = "model", .title = Loc("bot_run_models_title"), .end = kit::End::Value(NameText(plan.model))});
  if (HasDrafts(plan, change)) AddDraftRows(group, plan.draft_model, plan.draft_label, open, acts);
  group.rows.push_back({.key = "prefix",
                        .title = PathText(plan.prefix),
                        .code = true,
                        .whole = true,
                        .supporting = FactsLine({Loc("templates_branch"), Loc("programs_template")})});
  items.push_back({.key = "runs-title", .part = kit::SectionTitle{Loc("programs_how")}});
  items.push_back({.key = "runs", .part = std::move(group)});
}

void AddCosts(std::vector<kit::Item>& items, const Plan& plan, bool open, const PlanActs& acts) {
  kit::Group group;
  const auto amount = [&group](const char* at, const hstring& title, int64_t nanoUsd) {
    group.rows.push_back({.key = at, .title = title, .whole = true, .end = kit::End::Value(ExactText(nanoUsd))});
  };
  amount("run", Loc("programs_run_budget"), plan.run_budget_nano_usd);
  amount("month", Loc("programs_month_budget"), plan.month_budget_nano_usd);
  if (plan.draft_nano_usd != 0) {
    amount("drafts-cost", FactsLine({Loc("templates_drafts"), Loc("templates_draft_cost")}), plan.draft_nano_usd);
  }
  if (plan.create_nano_usd != 0) amount("create", Loc("templates_create_enclave"), plan.create_nano_usd);
  for (const auto& agent : ValuesOf(plan.agents)) {
    kit::Row row{.key = "reviewer:" + agent.name,
                 .title = Loc("programs_reviewer"),
                 .supporting = FactsLine({NameText(agent.name), NameText(agent.model), NameText(agent.label),
                                          ReviewerPriceWords(agent)}),
                 .end = kit::End::Value(ReviewerWords(agent))};
    if (acts.reviewer) {
      row.end = kit::End::Go(ReviewerWords(agent));
      row.enabled = open;
      row.press = acts.reviewer;
    }
    group.rows.push_back(std::move(row));
  }
  items.push_back({.key = "costs-title", .part = kit::SectionTitle{Loc("programs_budget")}});
  items.push_back({.key = "costs", .part = std::move(group)});
}

}  // namespace

bool HasDrafts(const Plan& plan, const std::string& change) {
  return change == urnet::SidecarTemplateDrafts || !plan.draft_model.empty() ||
         (plan.template_ && plan.template_->can_draft);
}
bool HasDrafts(const urnet::SidecarTemplateForm& form) {
  return form.change == urnet::SidecarTemplateDrafts || !form.draft_model.empty() ||
         (form.template_ && form.template_->can_draft);
}

void AddDraftRows(kit::Group& group, const std::string& model, const std::string& label, bool open, const PlanActs& acts) {
  if (acts.drafts) {
    group.rows.push_back({.key = "drafts",
                          .title = Loc("templates_drafts"),
                          .supporting = Loc("templates_draft_hint"),
                          .end = kit::End::Switch(!model.empty(), acts.drafts),
                          .enabled = open});
  } else if (model.empty()) {
    group.rows.push_back({.key = "draft-model",
                          .title = Loc("templates_drafts"),
                          .supporting = Loc("templates_teach_model"),
                          .end = kit::End::Go(),
                          .enabled = open,
                          .press = acts.draftModel});
  }
  if (model.empty()) return;
  group.rows.push_back({.key = "draft-model",
                        .title = NameText(model),
                        .whole = true,
                        .supporting = NameText(label),
                        .end = kit::End::Go(),
                        .enabled = open,
                        .press = acts.draftModel});
}

void AddTemplatePlan(std::vector<kit::Item>& items, const Plan& plan, const std::string& change,
                     const urnet::SidecarReview& review, const ReviewActs& asks, const PlanActs& acts) {
  AddReviewPending(items, review);
  const bool open = !review.acting && !review.reviewing;
  if (!plan.blocked.empty()) items.push_back(MessageItem("blocked", BlockedWords(plan)));
  AddWhat(items, plan);
  AddReviewAsks(items, review, asks);
  AddTeach(items, plan);
  if (change != urnet::SidecarTemplateDrafts) {
    AddChecks(items, plan, acts);
    AddFiles(items, plan, acts);
    AddInstructions(items, plan, acts);
  }
  AddRuns(items, plan, change, open, acts);
  AddCosts(items, plan, open, acts);
}

std::string KeyOf(const urnet::SidecarTemplateCheck& check) { return "check:" + check.language + ":" + check.tool; }

SheetParts CheckSheet(const urnet::SidecarTemplateCheck& check) {
  SheetParts parts{.title = NameText(check.tool)};
  // as it runs
  parts.items.push_back(CodeItem("command", check.command));
  if (!check.sha256.empty()) {
    parts.items.push_back({.key = "digest",
                           .part = kit::Group{{{.key = "digest",
                                                .title = winrt::to_hstring(check.sha256),
                                                .code = true,
                                                .whole = true,
                                                .supporting = Loc("programs_file_digest")}}}});
  }
  return parts;
}

SheetParts TemplateFileSheet(const urnet::SidecarTemplateFileText& file) {
  SheetParts parts{.title = file.file ? PathText(file.file->path) : hstring{}};
  if (file.loading) {
    parts.items.push_back({.key = "loading", .part = kit::Read{.skeletonRowCount = 4}});
    return parts;
  }
  parts.items.push_back(CountsItem("counts", file.added_count, file.removed_count));
  parts.items.push_back(DiffItem("lines", ValuesOf(file.lines)));
  return parts;
}

void AddTemplateReceipt(std::vector<kit::Item>& items, const urnet::SidecarTemplateReceipt& receipt) {
  if (receipt.waits) {
    items.push_back({.key = "waits",
                     .part = kit::Attention{.title = Loc("bot_run_approval_title"), .text = Loc("bot_run_approval_elsewhere")}});
  }
  kit::Group group;
  if (!receipt.waits) {
    group.rows.push_back({.key = "installed",
                          .title = Loc("templates_installed"),
                          .supporting = receipt.parked ? Loc("templates_parked") : hstring{}});
  }
  if (!receipt.branch.empty()) {
    group.rows.push_back({.key = "branch",
                          .title = PathText(receipt.branch),
                          .code = true,
                          .whole = true,
                          .supporting = FactsLine({Loc("templates_branch"),
                                                   receipt.draft ? Loc("templates_draft_pull") : hstring{}})});
  }
  group.rows.push_back({.key = "findings",
                        .title = Loc("templates_findings"),
                        .supporting = Loc("templates_baseline"),
                        .end = kit::End::Value(hstring{CountIn(receipt.finding_count)})});
  items.push_back({.key = "receipt", .part = std::move(group)});
}

}  // namespace urnw::sidecar::bot
