// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/ImportScreen.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/AgentParts.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/ReviewParts.h"
#include "Sidecar/Areas/Programs/LeavingSamples.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Pickers.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarProgramImportViewController;
using Snapshot = urnet::SidecarProgramImportSnapshot;
using Agent = urnet::SidecarProgramImportAgent;

// "Run $0.50 · Month $4". A kind with no limit is left out.
hstring BudgetWords(const urnet::SidecarProgramBudget& budget) {
  const auto limit = [](const hstring& kind, int64_t nanoUsd) {
    return nanoUsd == 0 ? hstring{} : kind + L" " + kit::MoneyText(nanoUsd, kit::MoneyForm::Exact);
  };
  const hstring limits = FactsLine({limit(Loc("bot_wait_holds_run"), budget.run_nano_usd),
                                    limit(Loc("programs_day"), budget.day_nano_usd),
                                    limit(Loc("programs_month"), budget.month_nano_usd)});
  return limits.empty() ? Loc("none") : limits;
}

class ImportScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit ImportScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("programs_import")),
        sheet_([this](const std::string& agent) { return ModelSheet(agent); }, [this](const std::string&) { Pick({}); }) {
    SetBody(body_.root());
  }

  void OpenController() {
    Open([path = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openProgramImportViewController(api, path);
    });
  }
  // The models one agent can have, "" for none.
  void Pick(const std::string& agent) {
    picking_ = agent;
    ShowSheet();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (shown_ && !left_ && (!shown_->pack_sha256.empty() || !shown_->program_id.empty())) {
      left_ = true;
      Leave();
      return;
    }
    const auto& review = shown_ ? shown_->review : kNone;
    std::vector<kit::Item> items;
    if (shown_ && shown_->import) {
      items.push_back({.key = "notice", .part = kit::Words{Loc("programs_import_notice")}});
      AddFile(items, *shown_->import);
      body_.Show(std::move(items), review ? ReviewProblem(*review) : ReviewProblem(), shown_->import->sha256);
      ShowFoot();
    } else {
      page().SetFoot({});
      if (!shown_) {
        items.push_back(PartReadItem("outline", std::optional<urnet::SidecarReadState>{}, {}));
      } else {
        items.push_back(review && !review->problem.empty() && !review->reviewing ? Unread(review->problem) : ReviewOutline());
      }
      body_.Show(std::move(items), {});
    }
    ShowSheet();
  }

 private:
  static inline const std::optional<urnet::SidecarReview> kNone;

  // Another wrote the file: the end of what it holds is read before it is added.
  void ShowFoot() {
    if (!shown_ || !shown_->import || left_) return;
    kit::Action act = ReviewButton(shown_->review, Loc("programs_add"), Acts());
    act.agrees = IsReviewed(shown_->review);
    std::vector<kit::Action> foot;
    if (!act.label.empty()) foot.push_back(std::move(act));
    body_.Hold(foot);
    page().SetFoot(std::move(foot));
  }

  // The program's own page takes this one's place, and so does the review of a skill or a
  // pack of them: the same bytes, by their digest.
  void Leave() {
    const ScreenContext go = context();
    const Route next = shown_->program_id.empty()
                           ? Route{"T56", ArgumentOf({"file", route().argument, shown_->pack_sha256})}
                           : Route{"T14", shown_->program_id};
    go.back();
    go.open(next);
  }
  kit::Item Unread(const std::string& problem) {
    if (problem == urnet::SidecarReviewProblemRefused) {
      return MessageItem("unread", Loc("programs_import_unreadable"),
                         kit::Action{.label = Loc("programs_import_file"), .run = [this] {
                                       PickFiles([go = context()](std::vector<PickedFile> files) {
                                         if (files.empty()) return;
                                         go.back();
                                         go.open({"T17", winrt::to_string(files.front().path)});
                                       });
                                     }});
    }
    return MessageItem("unread", ReviewProblemWords(problem),
                       kit::Action{.label = Loc("retry"), .run = [this] { Act([](const Controller& c) { c.review(); }); }});
  }
  ReviewActs Acts() {
    return {.review = [this] { Act([](const Controller& c) { c.review(); }); },
            .act = [this](int64_t version) { Act([version](const Controller& c) { c.add(version); }); }};
  }

  // ---- the file ----

  void AddFile(std::vector<kit::Item>& items, const urnet::SidecarProgramImport& file) {
    // all that is said here is the file's own word
    kit::Group group{{{.key = "name",
                       .title = NameText(file.name),
                       .whole = true,
                       .supporting = FactsLine({Loc("bot_run_untrusted_text"), NameText(file.description)})}}};
    if (!file.template_origin.empty()) {
      group.rows.push_back({.key = "origin",
                            .title = Loc("programs_template_name"),
                            .end = kit::End::Value(NameText(file.template_origin))});
    }
    // neither comes along: said here, not found out later
    if (file.has_schedule) {
      group.rows.push_back({.key = "schedule",
                            .title = Loc("programs_schedule"),
                            .supporting = NameText(file.trigger),
                            .end = kit::End::Value(Loc("off"))});
    }
    if (file.has_history) {
      group.rows.push_back({.key = "history",
                            .title = Loc("epoch_history"),
                            .supporting = file.history_byte_count == 0 ? hstring{} : SizeText(file.history_byte_count),
                            .end = kit::End::Value(Loc("programs_stays_in_file"))});
    }
    group.rows.push_back({.key = "digest",
                          .title = winrt::to_hstring(file.sha256),
                          .code = true,
                          .whole = true,
                          .supporting = Loc("programs_file_digest")});
    items.push_back({.key = "file", .part = std::move(group)});
    items.push_back({.key = "agents-title", .part = kit::SectionTitle{Loc("bot_agents_title")}});
    for (const Agent& agent : ValuesOf(file.agents)) {
      items.push_back({.key = "agent:" + agent.name, .part = RowsOf(agent)});
    }
  }

  // What the core says of it, the model it needs, what it may use, and what it may spend.
  kit::Group RowsOf(const Agent& agent) {
    const std::string at = "agent:" + agent.name;
    kit::Group group{{{.key = at,
                       .title = NameText(agent.name),
                       .whole = true,
                       .supporting = FactsLine({NameText(agent.role), NameText(agent.profile), NameText(agent.check_text)}),
                       .end = agent.needs_model ? kit::End{} : kit::End::Value(NameText(agent.model))}}};
    if (agent.needs_model) {
      const std::wstring model = InSentence(agent.model);
      group.rows.push_back(
          {.key = at + "-model",
           .title = Loc("programs_choose_model"),
           .supporting = agent.needs_plan ? Say("programs_model_on_plan", model) : Say("programs_model_refused", model),
           .end = kit::End::Go(NameText(agent.chosen_model)),
           .enabled = !(shown_->review && shown_->review->acting),
           .press = [this, name = agent.name] { Pick(name); }});
    }
    const hstring tools = NamesText(agent.tools);
    group.rows.push_back({.key = at + "-tools",
                          .title = Loc("programs_tools"),
                          .supporting = FactsLine({agent.profile_tools ? Loc("programs_profile_tools") : hstring{},
                                                   tools.empty() ? Loc("none") : tools})});
    if (const hstring dropped = NamesText(agent.dropped_tools); !dropped.empty()) {
      group.rows.push_back({.key = at + "-dropped", .title = Loc("programs_dropped_tools"), .supporting = dropped});
    }
    if (agent.budget) {
      const hstring before = agent.budget_lowered && agent.file_budget ? BudgetWords(*agent.file_budget) : hstring{};
      group.rows.push_back(
          {.key = at + "-budget",
           .title = Loc("programs_budget"),
           .supporting = FactsLine({BudgetWords(*agent.budget),
                                    before.empty() ? hstring{} : Say("programs_budget_lowered", InSentence(before))})});
    }
    return group;
  }

  // ---- the model of one agent ----

  const Agent* PickingFor(const std::string& name) const {
    if (name.empty() || !shown_ || !shown_->import) return nullptr;
    for (const Agent& agent : ValuesOf(shown_->import->agents)) {
      if (agent.name == name && agent.needs_model) return &agent;
    }
    return nullptr;
  }
  void ShowSheet() { sheet_.Show(root(), context(), PickingFor(picking_) ? picking_ : std::string()); }
  SheetParts ModelSheet(const std::string& name) {
    const Agent& agent = *PickingFor(name);
    SheetParts parts{.title = NameText(agent.name)};
    kit::Group group;
    for (const std::string& model : ValuesOf(shown_->import->models)) {
      group.rows.push_back({.key = "model:" + model,
                            .title = NameText(model),
                            .whole = true,
                            .end = kit::End::Choice(model == agent.chosen_model),
                            .press = [this, version = shown_->review ? shown_->review->version : 0, name, model] {
                              Act([=](const Controller& c) { c.setModel(version, name, model); });
                              Pick({});
                            }});
    }
    parts.items.push_back({.key = "models", .part = std::move(group)});
    return parts;
  }

  std::optional<Snapshot> shown_;
  bool left_ = false;
  // the agent whose model is being picked, "" for none
  std::string picking_;
  ReviewBody body_{[this] { ShowFoot(); }};
  // last, so it closes while what it draws still stands
  OneSheet sheet_;
};

}  // namespace

void PickImport(const ScreenContext& context) {
  PickFiles([open = context.open](std::vector<PickedFile> files) {
    if (!files.empty()) open({"T17", winrt::to_string(files.front().path)});
  });
}

void AddImport(Areas& areas) {
  areas.AddScreen("T17", [](const ScreenContext& context) {
    auto screen = std::make_shared<ImportScreen>(context);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, Snapshot sample, const std::string& picking = {}) {
    AddBotPreview(areas, name, {}, [sample = std::move(sample), picking](const ScreenContext& context) {
      auto screen = std::make_shared<ImportScreen>(context);
      screen->ShowSample(sample);
      if (!picking.empty()) screen->Pick(picking);
      return screen;
    });
  };
  add("programs.import", SampleImport());
  add("programs.import-model", SampleImport(), "reviewer");
  add("programs.import-unread", SampleUnreadImport());
}

}  // namespace urnw::sidecar::bot
