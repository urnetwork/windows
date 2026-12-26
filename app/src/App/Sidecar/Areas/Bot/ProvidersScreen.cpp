// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/ProvidersScreen.h"

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/TierParts.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarModelProvidersViewController;
using Snapshot = urnet::SidecarModelProvidersSnapshot;
using Row = urnet::SidecarModelProviderRow;
using Overrun = urnet::SidecarModelOverrunRow;

std::wstring ExactIn(int64_t nanoUsd) { return InSentence(kit::MoneyText(nanoUsd, kit::MoneyForm::Exact)); }

hstring StateWords(const std::string& state) {
  if (state == urnet::SidecarModelProviderPaused) return Loc("overrun_paused");
  if (state == urnet::SidecarModelProviderKept) return Loc("overrun_kept");
  if (state == urnet::SidecarModelProviderStopped) return Loc("bot_run_stopped");
  return Loc("overrun_active");
}

hstring AnswerWords(const std::string& answer) {
  if (answer == urnet::SidecarModelProviderStop) return Loc("overrun_stop");
  if (answer == urnet::SidecarModelProviderResume) return Loc("overrun_resume");
  return Loc("overrun_keep");
}

hstring ProviderErrorWords(const std::string& errorId) {
  if (errorId == urnet::SidecarModelProviderErrorAnswered) return Loc("overrun_answered");
  if (errorId == urnet::SidecarComputeErrorOffline) return Loc("compute_pay_offline");
  return Loc("overrun_changed");
}

// Whose budget it was: the agent by its name, or the kind; the amount set aside for one
// call where it was none.
hstring BudgetOwner(const Overrun& call) {
  if (call.budget.empty()) return Loc("overrun_reservation");
  const std::string kind = call.budget.substr(0, call.budget.find('_'));
  if (kind == "agent") return call.agent_name.empty() ? Loc("overrun_agent") : NameText(call.agent_name);
  if (kind == "device") return Loc("device");
  if (kind == "tagged") return Loc("overrun_tagged");
  if (kind == "ceiling") return Loc("overrun_ceiling");
  return Loc("overrun_policy");
}

hstring BudgetWords(const Overrun& call) {
  if (call.budget.empty()) return BudgetOwner(call);
  return FactsLine({BudgetOwner(call), Loc(call.budget.ends_with("_day") ? "overrun_daily" : "overrun_monthly")});
}

// What a call cost, and what its budget had left for it.
hstring CallWords(const Overrun& call) {
  return Say("overrun_notice", ExactIn(call.amount_nano_usd), InSentence(BudgetOwner(call)),
             ExactIn(call.left_nano_usd));
}

hstring TotalWords(const Row& row) {
  return row.overrun_count == 0 ? hstring{}
                                : Say("overrun_total", row.overrun_count, ExactIn(row.overrun_nano_usd));
}

// One call: its model, when, and what it cost past which budget, whole.
kit::Row OverrunRow(const std::string& provider, const Overrun& call) {
  return {.key = call.key,
          .title = NameText(call.model),
          .whole = true,
          .supporting = RowLines({Say("overrun_charged", InSentence(provider), ExactIn(call.amount_nano_usd),
                                      ExactIn(call.overrun_nano_usd), InSentence(BudgetWords(call))),
                                  call.asked_model.empty() ? hstring{}
                                                           : Say("overrun_served", InSentence(call.model),
                                                                 InSentence(call.asked_model))}),
          .end = kit::End::Value(AgoText(call.settle_millis))};
}

kit::Action Answer(const Row& row, const std::string& answer, const ProviderAct& act) {
  return {.label = AnswerWords(answer),
          .run = [act, key = row.key, answer] { act([key, answer](const Controller& c) { c.ask(key, answer); }); },
          .enabled = !row.sending,
          .busy = row.sending && answer != urnet::SidecarModelProviderStop};
}

// What happened, and the two answers. Keep using is taken at once; a stop first names
// what it changes.
kit::Attention Question(const Row& row, const ProviderAct& act) {
  kit::Attention card{.title = Say(row.state == urnet::SidecarModelProviderPaused ? "overrun_pause_title"
                                                                                  : "overrun_title_admin",
                                   InSentence(row.name)),
                      .equal = true};
  std::vector<hstring> lines;
  if (row.latest) lines.push_back(CallWords(*row.latest));
  if (row.stop_unknown) lines.push_back(Loc("overrun_stop_unknown"));
  card.text = Paragraphs(lines);
  if (row.can_keep) card.actions.push_back(Answer(row, urnet::SidecarModelProviderKeep, act));
  if (row.can_stop) card.actions.push_back(Answer(row, urnet::SidecarModelProviderStop, act));
  return card;
}

// What an answer changes, before it is given.
SheetParts ReviewSheet(const urnet::SidecarModelProviderReview& review, const ProviderAct& act) {
  const bool stops = review.answer == urnet::SidecarModelProviderStop;
  const std::wstring name = InSentence(review.name);
  SheetParts sheet{.title = Say(stops ? "overrun_stop_ask" : "overrun_resume_ask", name)};
  if (review.changed) sheet.items.push_back(MessageItem("changed", Loc("overrun_changed")));
  sheet.items.push_back(
      {.key = "effects", .part = kit::Words{Say(stops ? "overrun_effects" : "overrun_keep_effect", name)}});
  int number = 0;
  for (const auto& move : ValuesOf(review.moves)) {
    sheet.items.push_back({.key = "move-" + std::to_string(++number),
                           .part = kit::Words{move.destination.empty()
                                                  ? Say("overrun_stops", InSentence(move.model))
                                                  : Say("overrun_moves", InSentence(move.model),
                                                        InSentence(move.destination))}});
  }
  sheet.action = {.label = AnswerWords(review.answer),
                  .run =
                      [act, revision = review.revision] {
                        act([revision](const Controller& c) { c.answer(revision); });
                      },
                  .danger = stops,
                  .busy = review.sending};
  return sheet;
}

class ProvidersScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit ProvidersScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("overrun_title")),
        review_([this](const std::string&) { return ReviewSheet(*shown_->review, act_); },
                [this](const std::string&) { Act([](const Controller& c) { c.cancelAnswer(); }); }) {
    LoadLook();
  }

  void OpenController() {
    Open([provider = route().argument, linked = std::make_shared<std::atomic<bool>>(false)](
             const urnet::Sidecar& sidecar, const urnet::Api& api) {
      Controller controller = sidecar.openModelProvidersViewController(api);
      // the company of the link, once: the person can go back from it to the list
      if (controller && !provider.empty() && !linked->exchange(true)) controller.openProvider(provider);
      return controller;
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    Show(ListItems());
    DrawDetail(snapshot);
    review_.Show(root(), context(), shown_ && shown_->review ? "review-" + shown_->review->answer : "");
    // the list of calls holds them
    if (shown_) shown_->overruns.reset();
  }

 private:
  static ReadWords Words() {
    return {.empty = std::wstring(Loc("overrun_none")), .failed = std::wstring(Loc("overrun_unread"))};
  }

  // ---- the list ----

  std::vector<kit::Item> ListItems() {
    std::vector<kit::Item> items;
    if (!shown_) return {ReadItem(nullptr, Words())};
    const Snapshot& now = *shown_;
    if (!now.open) AddError(items);
    items.push_back(ReadItem(&now, Words()));
    if (!HasContent(now)) return items;
    const auto& rows = ValuesOf(now.rows);
    if (!rows.empty() && now.stopped_count == 0) {
      items.push_back({.key = "none-stopped", .part = kit::Note{Loc("overrun_none")}});
    }
    if (!rows.empty()) items.push_back({.key = "providers", .part = Groups(rows)});
    if (!now.can_answer) items.push_back({.key = "admins", .part = kit::Note{Loc("overrun_admins")}});
    kit::Group verified;
    for (const auto& name : ValuesOf(now.verified_hardware)) {
      verified.rows.push_back({.key = "verified-" + name, .title = NameText(name)});
    }
    if (!verified.rows.empty()) {
      items.push_back({.key = "verified-title", .part = kit::SectionTitle{Loc("overrun_hardware")}});
      items.push_back({.key = "verified", .part = std::move(verified)});
      items.push_back({.key = "verified-line", .part = kit::Note{Loc("overrun_never")}});
    }
    return items;
  }

  // By their state, those that wait for an answer first.
  kit::Sections Groups(const std::vector<Row>& rows) {
    kit::Sections sections{.groups = {{.key = urnet::SidecarModelProviderPaused,
                                       .title = Loc("burner_paused"),
                                       .urgent = true},
                                      {.key = urnet::SidecarModelProviderStopped, .title = Loc("bot_run_stopped")},
                                      {.key = urnet::SidecarModelProviderKept, .title = Loc("overrun_kept")},
                                      {.key = urnet::SidecarModelProviderInUse, .title = Loc("overrun_active")}},
                           .totalCount = static_cast<int64_t>(rows.size())};
    for (const Row& row : rows) {
      const auto found = std::ranges::find(sections.groups, row.state, &kit::SectionRows::key);
      // a state this app doesn't know goes with those in use
      auto& group = found == sections.groups.end() ? sections.groups.back() : *found;
      group.rows.push_back({.key = row.key,
                            .title = NameText(row.name),
                            .pill = TierPill(row.tier_id),
                            // only why it is paused is more than its heading says
                            .supporting = RowLines({row.state == urnet::SidecarModelProviderPaused
                                                        ? StateWords(row.state)
                                                        : hstring{},
                                                    TotalWords(row)}),
                            .end = kit::End::Go(),
                            .press = [this, key = row.key] {
                              Act([key](const Controller& c) { c.openProvider(key); });
                            }});
    }
    std::erase_if(sections.groups, [](const kit::SectionRows& group) { return group.rows.empty(); });
    return sections;
  }

  // Why the last answer wasn't taken, until the person has read it.
  void AddError(std::vector<kit::Item>& items) {
    if (shown_->error_id.empty() || shown_->review) return;
    items.push_back(NoticeItem("failed", ProviderErrorWords(shown_->error_id), kit::Tone::Danger,
                               [this] { Act([](const Controller& c) { c.clearError(); }); }));
  }

  // ---- one company, and its calls that went past a budget ----

  void DrawDetail(const Snapshot* snapshot) {
    if (!snapshot || !snapshot->open) {
      CloseInner();
      calls_.reset();
      openKey_.clear();
      return;
    }
    const Row& row = *snapshot->open;
    if (openKey_ != row.key) {
      openKey_ = row.key;
      calls_ = std::make_unique<RowList<Overrun>>(
          NameText(row.name), Loc("overrun_calls_unread"),
          RowList<Overrun>::Draws{.row = [name = row.name](const Overrun& call) { return OverrunRow(name, call); }},
          RowList<Overrun>::Asks{
              .loadOlder = [this] { Act([](const Controller& c) { c.loadOlder(); }); },
              .loadNewer = [this] { Act([](const Controller& c) { c.loadNewer(); }); },
              .atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewest(at); }); }});
    }
    OpenInner(row.key, NameText(row.name), [this] { Act([](const Controller& c) { c.closeProvider(); }); },
              calls_->root());
    calls_->ShowHead(DetailHead(row));
    calls_->Show(snapshot->window, snapshot->overruns);
  }

  std::vector<kit::Item> DetailHead(const Row& row) {
    std::vector<kit::Item> items;
    AddError(items);
    if (row.question && shown_->can_answer) {
      items.push_back({.key = "question", .part = Question(row, act_)});
    } else {
      items.push_back(
          {.key = "state",
           .part = kit::Group{{{.key = "state-row",
                                .title = StateWords(row.state),
                                .whole = true,
                                .pill = TierPill(row.tier_id),
                                .supporting =
                                    FactsLine({NameText(row.answered_by), DateTimeText(row.answer_millis)})}}}});
      AddAnswers(items, row);
    }
    if (const hstring total = TotalWords(row); !total.empty()) {
      items.push_back({.key = "total", .part = kit::SectionTitle{total}});
    }
    items.push_back(PartReadItem("overruns", shown_->overruns_read,
                                 {.empty = std::wstring(Loc("overrun_calls_none")),
                                  .failed = std::wstring(Loc("overrun_calls_unread"))}));
    return items;
  }

  // The answers there are when nothing is asked.
  void AddAnswers(std::vector<kit::Item>& items, const Row& row) {
    if (!shown_->can_answer) {
      items.push_back({.key = "admins-here", .part = kit::Note{Loc("overrun_admins")}});
      return;
    }
    if (row.stop_unknown) items.push_back({.key = "stop-unknown", .part = kit::Note{Loc("overrun_stop_unknown")}});
    kit::Actions answers{.equal = true};
    if (row.can_stop) answers.actions.push_back(Answer(row, urnet::SidecarModelProviderStop, act_));
    if (row.can_keep) answers.actions.push_back(Answer(row, urnet::SidecarModelProviderKeep, act_));
    if (row.can_resume) answers.actions.push_back(Answer(row, urnet::SidecarModelProviderResume, act_));
    if (!answers.actions.empty()) items.push_back({.key = "answers", .part = std::move(answers)});
  }

  const ProviderAct act_ = [this](std::function<void(const Controller&)> act) { Act(std::move(act)); };
  std::optional<Snapshot> shown_;
  std::string openKey_;
  std::unique_ptr<RowList<Overrun>> calls_;
  // last, so it closes while what it draws still stands
  OneSheet review_;
};

// ---- previews ------------------------------------------------------------------

Overrun SampleOverrun(const char* id, const char* budget, const char* agent, int64_t hoursAgo) {
  Overrun call;
  call.key = id;
  call.provider = "northwind";
  call.settle_millis = 1'766'000'000'000 - hoursAgo * 3'600'000;
  call.amount_nano_usd = 412'500'000;
  call.overrun_nano_usd = 112'500'000;
  call.left_nano_usd = 300'000'000;
  call.budget = budget;
  call.agent_name = agent;
  call.model = "DeepSeek R2";
  return call;
}

Row SampleProvider(const char* id, const char* name, const char* state) {
  Row row;
  row.key = id;
  row.name = name;
  row.state = state;
  row.can_stop = true;
  return row;
}

Snapshot Sample() {
  Snapshot now;
  now.version = 1;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.can_answer = true;
  Row paused = SampleProvider("northwind", "Northwind", urnet::SidecarModelProviderPaused);
  paused.question = paused.can_keep = true;
  paused.overrun_count = 2;
  paused.overrun_nano_usd = 225'000'000;
  paused.latest = SampleOverrun("call-1", "agent_day", "Scout", 2);
  Row kept = SampleProvider("contoso", "Contoso", urnet::SidecarModelProviderKept);
  kept.answered_by = "Dana";
  kept.answer_millis = 1'765'900'000'000;
  now.rows = {paused, kept, SampleProvider("example", "Example Cloud", urnet::SidecarModelProviderInUse)};
  now.question_count = now.stopped_count = 1;
  now.verified_hardware = {"Sealed Models"};
  return now;
}

Snapshot SampleOpen() {
  Snapshot now = Sample();
  now.open = now.rows->front();
  now.overruns_read = SampleRead(urnet::SidecarReadContent);
  Overrun other = SampleOverrun("call-2", "device_month", "", 30);
  other.asked_model = "DeepSeek R2 Large";
  SampleRows(now.window, now.overruns, urnet::SidecarModelOverrunRowList{*now.open->latest, other});
  return now;
}

}  // namespace

// ---- in Windows' notification (ProviderNotices.h) ----------------------------------

std::pair<hstring, hstring> ProviderNoticeWords(const urnet::SidecarModelProviderNotice& notice) {
  const std::wstring name = InSentence(notice.name);
  const char* title = notice.again        ? "overrun_again"
                      : notice.paused     ? "overrun_pause_title"
                      : notice.can_answer ? "overrun_title_admin"
                                          : "overrun_title_member";
  hstring ask;
  if (!notice.can_answer) {
    ask = Say("overrun_asked", name);
  } else if (notice.can_stop) {
    ask = Say("overrun_stop_ask", name);
  } else if (!notice.again) {
    ask = Say("overrun_question", name);
  }
  const hstring call = notice.overrun ? CallWords(*notice.overrun) : hstring{};
  return {Say(title, name), call.empty() || ask.empty() ? call + ask : call + L"\n" + ask};
}

// ---- on the balance's page ---------------------------------------------------------

ProviderCards::ProviderCards(kit::FrameworkElement over, const ScreenContext& context, ProviderAct act)
    : over_(std::move(over)),
      context_(context),
      act_(std::move(act)),
      review_([this](const std::string&) { return ReviewSheet(*shown_->review, act_); },
              [this](const std::string&) { act_([](const Controller& c) { c.cancelAnswer(); }); }) {}

void ProviderCards::Draw(const Snapshot* snapshot) {
  shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
  review_.Show(over_, context_, shown_ && shown_->review ? "review-" + shown_->review->answer : "");
}

void ProviderCards::Add(std::vector<kit::Item>& items) const {
  // none is known of yet, or none ever answered for the network
  if (!shown_ || ValuesOf(shown_->rows).empty()) return;
  if (!shown_->error_id.empty() && !shown_->review) {
    items.push_back(NoticeItem("provider-failed", ProviderErrorWords(shown_->error_id), kit::Tone::Danger,
                               [act = act_] { act([](const Controller& c) { c.clearError(); }); }));
  }
  const auto opens = [open = context_.open](const std::string& provider) {
    return [open, provider] { open({"T60", provider}); };
  };
  kit::Group group;
  for (const Row& row : *shown_->rows) {
    if (row.question && shown_->can_answer) {
      kit::Attention card = Question(row, act_);
      card.actions.push_back({.label = Loc("burner_details"), .run = opens(row.key)});
      items.push_back({.key = "provider-" + row.key, .part = std::move(card)});
    } else if (row.question || 0 < row.since_answer_count) {
      kit::Row told{.key = "provider-" + row.key, .title = NameText(row.name), .whole = true, .pill = TierPill(row.tier_id)};
      told.supporting = row.question ? Say("overrun_asked", InSentence(row.name))
                                     : Say("overrun_since", InSentence(Loc("overrun_kept")), row.since_answer_count);
      told.end = kit::End::Go();
      told.press = opens(row.key);
      group.rows.push_back(std::move(told));
    }
  }
  group.rows.push_back(
      {.key = "providers", .title = Loc("overrun_title"), .end = kit::End::Go(), .press = opens("")});
  items.push_back({.key = "providers", .part = std::move(group)});
}

urnet::SidecarModelProvidersSnapshot SampleProviders() { return Sample(); }

void AddProviders(Areas& areas) {
  const Areas::Factory make = [](const ScreenContext& context) {
    auto screen = std::make_shared<ProvidersScreen>(context);
    screen->OpenController();
    return screen;
  };
  areas.AddScreen("T60", make);
  // Settings opens its pages by the row
  areas.AddScreen("model_providers", make);
  const auto add = [&areas](const char* name, Snapshot sample) {
    AddBotPreview(areas, name, {}, MakesSample<ProvidersScreen>(std::move(sample)));
  };
  add("bot.providers", Sample());
  add("bot.providers-open", SampleOpen());
  Snapshot kept = SampleOpen();
  kept.open = kept.rows->at(1);
  kept.open->overrun_count = 2;
  kept.open->overrun_nano_usd = 225'000'000;
  add("bot.providers-kept", std::move(kept));
  Snapshot member = Sample();
  member.can_answer = false;
  add("bot.providers-member", std::move(member));
  Snapshot stop = SampleOpen();
  stop.review.emplace();
  stop.review->revision = "r1";
  stop.review->name = "Northwind";
  stop.review->answer = urnet::SidecarModelProviderStop;
  urnet::SidecarModelProviderMove moves;
  moves.model = "DeepSeek R2";
  moves.destination = "Contoso";
  urnet::SidecarModelProviderMove stops;
  stops.model = "Example Large";
  stop.review->moves = {moves, stops};
  add("bot.providers-stop", std::move(stop));
}

}  // namespace urnw::sidecar::bot
