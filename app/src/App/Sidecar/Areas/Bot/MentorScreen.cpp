// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/MentorScreen.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/ReviewParts.h"
#include "Sidecar/Areas/Bot/RunLink.h"
#include "Sidecar/Areas/Bot/TierParts.h"
#include "Sidecar/Areas/Settings/DisclosureText.h"
#include "Sidecar/Areas/Settings/MemoryRows.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarMentorViewController;
using Snapshot = urnet::SidecarMentorSnapshot;

bool IsNone(const std::string& mentor) { return mentor.empty() || mentor == urnet::SidecarMentorNone; }

// "19×, projected": nobody has measured it yet.
hstring PairTag(const urnet::SidecarMentorSuggestion& pair) {
  return pair.projected && !pair.tag.empty() ? Say("amp_projected", InSentence(pair.tag)) : NameText(pair.tag);
}

class MentorScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit MentorScreen(const ScreenContext& context, std::shared_ptr<RunLink> link = std::make_shared<RunLink>())
      : ControllerScreen(context, Loc("amp_title")),
        link_(std::move(link)),
        terms_([this](const std::string&) { return TermsSheet(*shown_->terms); },
               [this](const std::string&) { Act([](const Controller& c) { c.back(); }); }) {
    page().SetTitleWhole(true);
    LoadLook();
  }

  void OpenController() {
    Open([agent = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return agent.empty() ? sidecar.openMentorViewController(api)
                           : sidecar.openAgentMentorViewController(api, agent);
    });
    memory_.SetHolder(&Hold<settings::MemoryRows::Controller, settings::MemoryRows::Snapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openMemoryViewController(api); },
        [this](const settings::MemoryRows::Snapshot* snapshot) { memory_.Draw(snapshot); }));
  }

  void ShowMemory(const settings::MemoryRows::Snapshot& sample) { memory_.Draw(&sample); }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    Show(Items());
    // another provider would see the work: its price and its disclosure whole, first
    terms_.Show(root(), context(), shown_ && shown_->terms ? "terms-" + shown_->terms->model : "");
  }

 private:
  static ReadWords Words() {
    const std::wstring unread{Loc("load_failed")};
    return {.empty = unread, .failed = unread};
  }

  std::vector<kit::Item> Items() {
    std::vector<kit::Item> items;
    if (!shown_) return {ReadItem(nullptr, Words())};
    items.push_back(ReadItem(&*shown_, Words()));
    if (!HasContent(*shown_)) return items;
    if (!shown_->terms) AddReviewState(items, shown_->review);
    AddPair(items);
    kit::Group memory;
    memory_.AddTo(memory);
    if (!memory.rows.empty()) items.push_back({.key = "memory", .part = std::move(memory)});
    AddAlwaysOn(items);
    return items;
  }

  // The mentor in force, the one the core suggests, and none.
  void AddPair(std::vector<kit::Item>& items) {
    const Snapshot& now = *shown_;
    const bool isBusy = now.review && (now.review->acting || now.review->reviewing);
    const bool follows = now.mentor.empty() && !now.agent.empty();
    const std::string& mentor = now.mentor.empty() ? now.default_ : now.mentor;
    kit::Group pair;
    pair.rows.push_back({.key = "mentor",
                         .title = IsNone(mentor) ? Loc("none") : NameText(mentor),
                         .whole = true,
                         // and what no check shows of the machines it runs on
                         .supporting = RowLines({follows ? Loc("programs_follows_default") : hstring{},
                                                 NameText(now.mentor_note)}),
                         .end = isBusy ? kit::End::Busy(Loc("amp_mentor")) : kit::End::Go(),
                         .enabled = !isBusy,
                         .press = [this, mentor, revision = now.revision] {
                           const auto chosen = [this, revision](const std::string& model) { Choose(revision, model); };
                           context().open({"T4", link_->models()->Ask("", chosen, weak_from_this(),
                                                                       IsNone(mentor) ? std::string{} : mentor)});
                         }});
    if (now.suggestion) {
      const urnet::SidecarMentorSuggestion& other = *now.suggestion;
      pair.rows.push_back({.key = "suggestion",
                           .title = NameText(other.model),
                           .whole = true,
                           .pill = TierPill(other.tier_id),
                           .supporting = FactsLine({PairTag(other), NameText(other.reason), NameText(other.tests),
                                                    NameText(other.price)}),
                           .end = kit::End::Act({.label = Loc("amp_add"),
                                                 .run = [this, revision = now.revision,
                                                         model = other.model] { Choose(revision, model); },
                                                 .enabled = !isBusy})});
    }
    if (!IsNone(mentor)) {
      pair.rows.push_back({.key = "no-mentor",
                           .title = Loc("amp_no_mentor"),
                           .enabled = !isBusy,
                           .press = [this, revision = now.revision] {
                             Choose(revision, urnet::SidecarMentorNone);
                           }});
    }
    items.push_back({.key = "mentor-title", .part = kit::SectionTitle{Loc("amp_mentor")}});
    items.push_back({.key = "pair", .part = std::move(pair)});
    items.push_back({.key = "mentor-line", .part = kit::Note{Loc("amp_mentor_line")}});
  }

  void Choose(int64_t revision, const std::string& model) {
    Act([revision, model](const Controller& c) { c.choose(revision, model); });
  }

  SheetParts TermsSheet(const urnet::SidecarMentorTerms& terms) {
    SheetParts sheet{.title = Loc("amp_add")};
    kit::Group who;
    who.rows.push_back({.key = "terms-mentor",
                        .title = NameText(terms.model),
                        .whole = true,
                        .pill = TierPill(terms.tier_id),
                        .supporting = FactsLine({LabelWithout(terms.tier_id, terms.label), NameText(terms.price)})});
    if (!terms.worker_label.empty()) {
      who.rows.push_back({.key = "terms-worker",
                          .title = NameText(shown_->worker),
                          .whole = true,
                          .pill = TierPill(terms.worker_tier_id),
                          .supporting = LabelWithout(terms.worker_tier_id, terms.worker_label)});
    }
    sheet.items.push_back({.key = "who", .part = std::move(who)});
    const ReviewActs acts{
        .review = [this, revision = shown_->revision, model = terms.model] { Choose(revision, model); },
        .act = [this](int64_t version) { Act([version](const Controller& c) { c.save(version); }); },
        .accept =
            [this](int64_t version, const std::string& ask, bool accepted) {
              Act([=](const Controller& c) { c.accept(version, ask, accepted); });
            },
        .retry = [this] { Act([](const Controller& c) { c.refresh(); }); }};
    if (shown_->review) AddReviewAsks(sheet.items, *shown_->review, acts);
    AddReviewState(sheet.items, shown_->review);
    sheet.action = ReviewButton(shown_->review, Loc("amp_add"), acts);
    // its price, and who sees the work from then on
    sheet.action.agrees = IsReviewed(shown_->review);
    sheet.asked = terms.model + "\n" + terms.label + "\n" + terms.tier_id + "\n" + terms.price + "\n" + terms.worker_label +
                  "\n" + terms.worker_tier_id;
    if (shown_->review) {
      for (const auto& ask : ValuesOf(shown_->review->asks)) {
        if (ask.disclosure) sheet.asked += "\n" + DisclosureKey(*ask.disclosure);
      }
    }
    return sheet;
  }

  std::shared_ptr<RunLink> link_;
  std::optional<Snapshot> shown_;
  settings::MemoryRows memory_{[this] { context().open({"memory", ""}); }, [this] { Show(Items()); }};
  // last, so it closes while what it draws still stands
  OneSheet terms_;
};

// ---- previews ------------------------------------------------------------------

Snapshot Sample() {
  Snapshot now;
  now.version = now.revision = 1;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.agent = "Scout";
  now.worker = "Example Fast";
  now.default_ = urnet::SidecarMentorNone;
  now.suggestion.emplace();
  now.suggestion->model = "Example Large";
  now.suggestion->tag = "19\u00d7";
  now.suggestion->projected = true;
  now.suggestion->reason = "Checks the work before it is delivered.";
  now.suggestion->price = "US$0.20 per task";
  now.review.emplace();
  now.review->stage = urnet::SidecarReviewStageForm;
  return now;
}

Snapshot SampleTerms() {
  Snapshot now = Sample();
  now.terms.emplace();
  now.terms->model = "Example Large";
  now.terms->price = "US$0.20 per task";
  now.terms->label = "Example Cloud sees your work";
  now.terms->worker_label = "Sealed: nobody else sees your work";
  now.review->version = 1;
  now.review->stage = urnet::SidecarReviewStageReview;
  urnet::SidecarReviewAsk ask;
  ask.key = "mentor";
  ask.kind = urnet::SidecarReviewAskMentor;
  ask.agents = {"Scout"};
  ask.disclosure.emplace();
  ask.disclosure->label_text = "Example Cloud sees your work";
  ask.disclosure->summary = "A second company reads what this agent sends for help.";
  ask.disclosure->exposed = {"Example Cloud reads the task, the files it needs and the answers."};
  ask.disclosure->private_ = {"Your sign-ins are never sent."};
  now.review->asks = {ask};
  return now;
}

}  // namespace

void AddAlwaysOn(std::vector<kit::Item>& items) {
  items.push_back({.key = "always-title", .part = kit::SectionTitle{Loc("amp_always")}});
  kit::Group always;
  const auto add = [&always](const char* id, const hstring& words) {
    always.rows.push_back({.key = id, .title = words, .whole = true});
  };
  add("always-goal", Loc("amp_goal"));
  add("always-checks", Loc("amp_checks"));
  add("always-retries", Loc("amp_retries"));
  add("always-guardrails", Loc("amp_guardrails"));
  add("always-tuned", Loc("amp_tuned"));
  items.push_back({.key = "always", .part = std::move(always)});
}

void AddMentor(Areas& areas, std::shared_ptr<RunLink> link) {
  const Areas::Factory make = [link](const ScreenContext& context) {
    auto screen = std::make_shared<MentorScreen>(context, link);
    screen->OpenController();
    return screen;
  };
  areas.AddScreen("T31", make);
  // Settings opens its pages by the row
  areas.AddScreen("default_mentor", make);
  const auto add = [&areas](const char* name, Snapshot sample) {
    AddBotPreview(areas, name, {}, MakesSample<MentorScreen>(std::move(sample)));
  };
  AddBotPreview(areas, "bot.mentor", {}, [](const ScreenContext& context) {
    auto screen = std::make_shared<MentorScreen>(context);
    screen->ShowMemory(settings::SampleMemory());
    screen->ShowSample(Sample());
    return screen;
  });
  Snapshot chosen = Sample();
  chosen.agent.clear();
  chosen.suggestion.reset();
  chosen.default_ = chosen.mentor = "Example Large";
  add("bot.mentor-default", chosen);
  chosen.mentor_note =
      "We can\u2019t prove that the GPU is in the same machine as the processor we checked. For that we rely on Example.";
  add("bot.mentor-note", std::move(chosen));
  add("bot.mentor-terms", SampleTerms());
}

}  // namespace urnw::sidecar::bot
