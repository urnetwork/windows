// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/ReviewerScreen.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/AgentParts.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/ReviewParts.h"
#include "Sidecar/Areas/Bot/TierParts.h"
#include "Sidecar/Areas/Programs/LeavingSamples.h"
#include "Sidecar/Areas/Programs/ProgramRules.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarReviewerViewController;
using Snapshot = urnet::SidecarReviewerSnapshot;

// a run holds what two checks cost
constexpr int64_t kHeldChecks = 2;

class ReviewerScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  ReviewerScreen(const ScreenContext& context, std::shared_ptr<RunLink> link, std::shared_ptr<ReviewerLink> reviewers)
      : ControllerScreen(context, Loc("programs_reviewer")), link_(std::move(link)), reviewers_(std::move(reviewers)) {
    SetBody(body_.root());
  }

  void OpenController() {
    const std::string argument = route().argument;
    const std::vector<std::string> ids = argument.empty() ? std::vector<std::string>{} : IdsOf(argument);
    if (ids.size() == 2 && ids[0] == kTemplateReviewer) ask_ = ids[1];
    Open([argument, ids](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      if (ids.size() == 2 && ids[0] == kTemplateReviewer) return sidecar.openTemplateReviewerViewController(api, "");
      if (ids.size() == 2 && ids[0] == kProgramRoute) return sidecar.openProgramReviewerViewController(api, ids[1]);
      if (!argument.empty()) return sidecar.openAgentReviewerViewController(api, argument);
      return sidecar.openReviewerViewController(api);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (shown_ && !shown_->accepted_quote.empty() && !ask_.empty()) {
      // the template's plan takes it from here
      const std::string ask = std::exchange(ask_, {});
      const ScreenContext go = context();
      const auto reviewers = reviewers_;
      const std::string model = shown_->accepted_model;
      const std::string quote = shown_->accepted_quote;
      go.back();
      reviewers->Accept(ask, model, quote);
      return;
    }
    const std::wstring failed{Loc("load_failed")};
    std::vector<kit::Item> items{ReadItem(
        snapshot,
        {.empty = failed, .failed = failed, .unavailable = {}, .notAllowed = std::wstring{Loc("models_not_allowed")}})};
    if (!snapshot || (snapshot->read && !HasContent(*snapshot))) {
      page().SetFoot({});
      body_.Show(std::move(items), {});
      return;
    }
    const urnet::SidecarReview review = snapshot->review.value_or(urnet::SidecarReview{});
    AddReviewPending(items, review);
    AddChoice(items, *snapshot, review);
    items.push_back({.key = "scope", .part = kit::Note{Loc("delivery_review_scope")}});
    if (snapshot->terms) {
      AddTerms(items, *snapshot->terms);
      AddReviewAsks(items, review, Acts());
    }
    body_.Show(std::move(items), review);
    kit::Action act = snapshot->terms ? ReviewButton(snapshot->review, Loc("save"), Acts()) : kit::Action{};
    if (act.label.empty()) {
      page().SetFoot({});
    } else {
      // the choice in force stands again, and nothing was changed
      page().SetFoot({std::move(act),
                      {.label = Loc("cancel"), .run = [this] { Act([](const Controller& c) { c.back(); }); }, .enabled = !review.acting}});
    }
  }

 private:
  // The choice that is reviewed stands in for the one in force, until it is saved or left.
  std::optional<urnet::SidecarReviewerChoice> ChoiceNow() const {
    return shown_->terms && shown_->terms->choice ? shown_->terms->choice : shown_->choice;
  }
  ReviewActs Acts() {
    return {.review = [this] { Choose(ChoiceNow() ? ModelOf(*ChoiceNow()) : urnet::SidecarReviewerAuto); },
            .act = [this](int64_t version) { Act([version](const Controller& c) { c.save(version); }); },
            .accept =
                [this](int64_t version, const std::string& ask, bool on) {
                  Act([=](const Controller& c) { c.accept(version, ask, on); });
                },
            .retry = [this] { Refresh(); }};
  }
  static std::string ModelOf(const urnet::SidecarReviewerChoice& choice) {
    return choice.on ? choice.model : urnet::SidecarReviewerNone;
  }
  // Asks what the choice comes to. It saves nothing.
  void Choose(const std::string& model) {
    Act([model](const Controller& c) { c.choose(model); });
  }

  void AddChoice(std::vector<kit::Item>& items, const Snapshot& now, const urnet::SidecarReview& review) {
    const auto choice = now.terms && now.terms->choice ? now.terms->choice : now.choice;
    const hstring title = Loc("delivery_review_title");
    const bool on = choice && choice->on;
    kit::Group group{{{.key = "on",
                       .title = title,
                       .whole = true,
                       .supporting = choice ? hstring{} : Loc("programs_follows_default"),
                       .end = review.reviewing
                                  ? kit::End::Busy(title)
                                  : kit::End::Switch(on,
                                                     [this](bool to) {
                                                       Choose(to ? urnet::SidecarReviewerAuto : urnet::SidecarReviewerNone);
                                                     }),
                       .enabled = !review.acting}}};
    if (on) {
      const bool automatic = choice->model == urnet::SidecarReviewerAuto;
      group.rows.push_back({.key = "T4",
                            .title = Loc("programs_reviewer"),
                            .end = kit::End::Go(automatic ? Loc("dev_ip_family_auto") : NameText(choice->model)),
                            .enabled = !review.reviewing && !review.acting,
                            .press = [this, now = automatic ? std::string() : choice->model] {
                              context().open({"T4", link_->models()->Ask(
                                                        "", [this](const std::string& model) { Choose(model); },
                                                        weak_from_this(), now)});
                            }});
    }
    items.push_back({.key = "choice", .part = std::move(group)});
  }
  // The core's own words for the choice, and the most a check costs beside what a run
  // holds for two.
  static void AddTerms(std::vector<kit::Item>& items, const urnet::SidecarReviewerTerms& terms) {
    kit::Group group{
        {{.key = "summary",
          .title = NameText(terms.summary),
          .whole = true,
          .pill = bot::TierPill(terms.tier_id),
          .supporting = bot::LabelWithout(terms.tier_id, terms.label)}}};
    if (terms.check_nano_usd != 0) {
      const auto exact = [](int64_t nanoUsd) { return kit::MoneyText(nanoUsd, kit::MoneyForm::Exact); };
      group.rows.push_back({.key = "price",
                            .title = Loc("delivery_review_check"),
                            .supporting = Say("programs_review_hold", InSentence(exact(terms.check_nano_usd * kHeldChecks))),
                            .end = kit::End::Value(exact(terms.check_nano_usd))});
    }
    items.push_back({.key = "terms", .part = std::move(group)});
  }

  const std::shared_ptr<RunLink> link_;
  const std::shared_ptr<ReviewerLink> reviewers_;
  // of the template that asked, "" for none
  std::string ask_;
  std::optional<Snapshot> shown_;
  ReviewBody body_;
};

Snapshot SampleReviewer() {
  Snapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  urnet::SidecarReviewerChoice choice;
  choice.on = true;
  choice.model = urnet::SidecarReviewerAuto;
  snapshot.choice = choice;
  snapshot.review = urnet::SidecarReview{};
  snapshot.review->stage = urnet::SidecarReviewStageForm;
  return snapshot;
}
Snapshot SampleReviewerTerms() {
  Snapshot snapshot = SampleReviewer();
  urnet::SidecarReviewerTerms terms;
  terms.choice = snapshot.choice;
  terms.choice->model = "Kimi K3";
  terms.summary = "Kimi K3 reads each result before it is delivered. It is of another family than the model that did the work.";
  terms.label = "Private: runs where nobody else can read it";
  terms.check_nano_usd = 42'000'000;
  snapshot.terms = terms;
  snapshot.review = SampleReview();
  snapshot.review->asks = urnet::SidecarReviewAskList{SampleAsk(urnet::SidecarReviewAskReviewer, "", false)};
  snapshot.review->can_act = false;
  return snapshot;
}

}  // namespace

void AddReviewer(Areas& areas, std::shared_ptr<RunLink> link, std::shared_ptr<ReviewerLink> reviewers) {
  areas.AddScreen("T69", [link, reviewers](const ScreenContext& context) {
    auto screen = std::make_shared<ReviewerScreen>(context, link, reviewers);
    screen->OpenController();
    return screen;
  });
  const auto add = [&](const char* name, Snapshot sample) {
    AddBotPreview(areas, name, {}, [sample = std::move(sample), link, reviewers](const ScreenContext& context) {
      auto screen = std::make_shared<ReviewerScreen>(context, link, reviewers);
      screen->ShowSample(sample);
      return screen;
    });
  };
  add("programs.reviewer", SampleReviewer());
  add("programs.reviewer-quote", SampleReviewerTerms());
}

}  // namespace urnw::sidecar::bot
