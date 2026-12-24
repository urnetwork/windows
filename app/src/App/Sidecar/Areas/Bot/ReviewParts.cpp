// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/ReviewParts.h"

#include <utility>

#include "Sidecar/Areas/Bot/AgentParts.h"
#include "Sidecar/Areas/Settings/DisclosureText.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

hstring AskTitle(const std::string& kind) {
  if (kind == urnet::SidecarReviewAskReviewer) return Loc("delivery_review_title");
  if (kind == urnet::SidecarReviewAskDrafts) return Loc("templates_drafts");
  if (kind == urnet::SidecarReviewAskEditor) return Loc("programs_propose");
  if (kind == urnet::SidecarReviewAskFinish) return Loc("programs_allow_finish");
  if (kind == urnet::SidecarReviewAskMentor) return Loc("amp_mentor");
  if (kind == urnet::SidecarReviewAskImport) return Loc("skills_reach");
  // whose machine it runs on
  if (kind == urnet::SidecarReviewAskProvider) return Loc("bot_agent_runs_on");
  if (kind == urnet::SidecarReviewAskLicence) return Loc("skills_terms");
  return Loc("bot_run_models_title");
}

// What nobody can do yet is no fault of what was entered.
void AddProblem(std::vector<kit::Item>& items, const ReviewProblem& problem) {
  AddSaid(items, "problem", ReviewProblemWords(problem),
          problem.id == urnet::SidecarReviewProblemNotYet ? kit::Tone::Neutral : kit::Tone::Danger);
}

}  // namespace

hstring ReviewProblemWords(const ReviewProblem& stopped) {
  const std::string& problem = stopped.id;
  if (problem.empty()) return {};
  if (problem == urnet::SidecarReviewProblemRefused) return Loc("review_refused");
  if (problem == urnet::SidecarReviewProblemExpired) return Loc("review_expired");
  if (problem == urnet::SidecarReviewProblemOffline) return Loc("load_failed");
  if (problem == urnet::SidecarReviewProblemUnavailable) return Loc("sidecar_state_unavailable");
  if (problem == urnet::SidecarReviewProblemNotYet) return Loc("not_available_yet");
  if (problem == urnet::SidecarReviewProblemNotAllowed) return Loc("models_not_allowed");
  const hstring storage = StorageWords(problem, stopped.deviceName);
  return storage.empty() ? Loc("connected_apps_unconfirmed") : storage;
}

urnet::SidecarReview ReviewOf(const std::optional<urnet::SidecarReview>& review, const std::string& installState) {
  urnet::SidecarReview now = review.value_or(urnet::SidecarReview{});
  if (installState == urnet::SidecarInstallNotYet) now.problem = urnet::SidecarReviewProblemNotYet;
  return now;
}

void AddReviewAsks(std::vector<kit::Item>& items, const urnet::SidecarReview& review, const ReviewActs& acts) {
  for (const auto& ask : ValuesOf(review.asks)) {
    const std::string at = "ask-" + ask.key;
    items.push_back({.key = at + "-title",
                     .part = kit::SectionTitle{FactsLine({AskTitle(ask.kind), NamesText(ask.agents)})}});
    if (ask.disclosure) {
      std::vector<kit::Item> text;
      AddDisclosure(text, *ask.disclosure);
      for (kit::Item& item : text) {
        item.key = at + "-" + item.key;
        items.push_back(std::move(item));
      }
    }
    if (ask.unread) continue;
    items.push_back({.key = at + "-accept",
                     .part = kit::Group{{{.key = at,
                                          .title = Loc("programs_accept"),
                                          .end = kit::End::Switch(ask.accepted,
                                                                  [accept = acts.accept, version = review.version,
                                                                   key = ask.key](bool on) { accept(version, key, on); }),
                                          .enabled = !review.acting}}}});
  }
  if (review.texts_unread) {
    items.push_back(MessageItem("asks-unread", Loc("review_text_unread"), kit::Action{.label = Loc("retry"), .run = acts.retry}));
  }
}

void AddReviewPending(std::vector<kit::Item>& items, const std::optional<urnet::SidecarReview>& review) {
  if (!review || review->stage != urnet::SidecarReviewStagePending) return;
  items.push_back({.key = "pending",
                   .part = kit::Attention{.title = Loc("bot_run_approval_title"), .text = Loc("bot_run_request_elsewhere")}});
}

void AddReviewState(std::vector<kit::Item>& items, const std::optional<urnet::SidecarReview>& review) {
  AddReviewPending(items, review);
  if (review) AddProblem(items, *review);
}

void ReviewBody::Show(std::vector<kit::Item> items, const ReviewProblem& problem, const std::string& asked) {
  column_->Show(std::move(items));
  if (read_ && asked.empty()) {
    read_->Rest();
  } else if (read_) {
    read_->Ask(asked);
  }
  std::vector<kit::Item> said;
  AddProblem(said, problem);
  problem_->Show(std::move(said));
  body_.SetFoot(problem.id.empty() ? kit::FrameworkElement{nullptr} : problem_->root());
}

kit::Action ReviewButton(const std::optional<urnet::SidecarReview>& review, const hstring& act, const ReviewActs& acts,
                         bool danger) {
  if (!review || review->stage == urnet::SidecarReviewStagePending || review->stage == urnet::SidecarReviewStageDone ||
      review->problem == urnet::SidecarReviewProblemNotYet) {
    return {};
  }
  const bool busy = review->reviewing || review->acting;
  if (review->stage != urnet::SidecarReviewStageReview) {
    return {.label = Loc("bot_thr_review"), .run = acts.review, .enabled = review->can_review || busy, .busy = busy};
  }
  return {.label = act,
          .run = [act = acts.act, version = review->version] { act(version); },
          .danger = danger,
          .enabled = review->can_act || busy,
          .busy = busy};
}

bool IsReviewed(const std::optional<urnet::SidecarReview>& review) {
  return review && review->stage == urnet::SidecarReviewStageReview;
}

bool IsReviewing(const std::optional<urnet::SidecarReview>& review) { return review && review->reviewing; }

kit::Item ReviewOutline() { return {.key = "outline", .part = kit::Read{.skeletonRowCount = 4}}; }

}  // namespace urnw::sidecar::bot
