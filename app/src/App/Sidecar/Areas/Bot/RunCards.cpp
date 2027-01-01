// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/RunCards.h"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <utility>
#include <variant>

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include <nlohmann/json.hpp>

#include "Sidecar/Areas/Bot/TierParts.h"
#include "Sidecar/Areas/Bot/WorkWords.h"
#include "Sidecar/Areas/Settings/ApprovalParts.h"
#include "Sidecar/Areas/Settings/ApprovalWords.h"
#include "Sidecar/Areas/Settings/SettingsToConfirm.h"
#include "Sidecar/Shell/Links.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/TextCard.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;

namespace {

constexpr int64_t kShortExtensionMinutes = 15;
constexpr int64_t kLongExtensionMinutes = 60;

kit::Item GroupOf(const std::string& key, std::vector<kit::Row> rows) {
  return {.key = key, .part = kit::Group{std::move(rows)}};
}

void AddNote(std::vector<kit::Item>& items, const std::string& key, const hstring& text) {
  if (!text.empty()) items.push_back({.key = key, .part = kit::Note{text}});
}

// ---- the deadline --------------------------------------------------------------

bool HasDeadline(const urnet::SidecarRunCard& card) {
  return 0 < card.due_millis || 0 < card.ready_millis || 0 < card.overdue_minutes || card.skeleton_working;
}

std::vector<kit::Action> DeadlineActions(const urnet::SidecarRunCard& card, bool idle, const RunCardActs& acts) {
  using Controller = urnet::SidecarRunDeadlineViewController;
  // the run and the revision that was drawn go with each: another one is refused
  const std::string run = card.run_id;
  const int64_t revision = card.revision;
  const auto act = [&acts](std::function<void(const Controller&)> run) {
    return [deadline = acts.deadline, run = std::move(run)] { deadline(run); };
  };
  const auto extend = [&](int64_t minutes) {
    return kit::Action{.label = Signed(L'+', MinutesText(minutes)),
                       .run = act([run, revision, minutes](const Controller& c) { c.extend(run, revision, minutes); }),
                       .enabled = idle};
  };
  std::vector<kit::Action> actions;
  if (card.can_review) {
    actions.push_back({.label = Loc("bot_deadline_reviewed"),
                       .run = act([run, revision](const Controller& c) { c.review(run, revision); }),
                       .enabled = idle});
  }
  if (card.can_extend) actions.push_back(extend(kShortExtensionMinutes));
  if (card.can_stop) {
    actions.push_back({.label = Loc("bot_deadline_stop"),
                       .run = act([run, revision](const Controller& c) { c.stopRun(run, revision); }),
                       .danger = true,
                       .enabled = idle});
  }
  if (card.can_extend) actions.push_back(extend(kLongExtensionMinutes));
  if (card.can_change_due) {
    actions.push_back({.label = Loc("change"), .run = acts.changeDue, .enabled = idle});
    if (0 < card.due_millis) {
      actions.push_back({.label = Loc("bot_deadline_none"),
                         .run = act([run, revision](const Controller& c) { c.removeDue(run, revision); }),
                         .enabled = idle});
    }
  }
  return actions;
}

// ---- what waits ----------------------------------------------------------------

// Why it was refused: first what the reviewer found, then what was checked and what
// the finding rests on.
void AddReasons(std::vector<kit::Item>& items, const std::string& key, const urnet::SidecarDeliveryReview& review) {
  const hstring severity = SeverityWords(review.severity);
  if (!severity.empty() || !review.model.empty()) {
    kit::Row by{.key = key + "-by",
                .title = Loc("programs_reviewer"),
                .supporting = NameText(review.model)};
    if (!severity.empty()) {
      by.end = kit::End::Chip(severity, review.severity == urnet::SidecarReviewSeverityMinor ? kit::Tone::Caution
                                                                                             : kit::Tone::Danger);
    }
    items.push_back(GroupOf(key + "-by", {by}));
  }
  AddFindings(items, key, ValuesOf(review.reasons));
}

// Every value of what would go out.
void AddSent(std::vector<kit::Item>& items, const std::string& key, const urnet::SidecarDeliveryReview& review) {
  if (!review.action_text.empty()) {
    items.push_back({.key = key + "-sends", .part = kit::Words{NameText(review.action_text), kit::WordsUse::Code}});
    return;
  }
  int number = 0;
  for (const auto& action : ValuesOf(review.actions)) {
    const std::string at = key + "-send-" + std::to_string(++number);
    kit::Facts facts;
    for (const auto& field : ValuesOf(action.fields)) {
      if (field.value.empty()) continue;
      facts.facts.push_back(
          {field.name == "recipients" ? Loc("programs_recipients") : NameText(field.name), NameText(field.value)});
    }
    items.push_back({.key = at, .part = std::move(facts)});
    std::vector<hstring> texts{NameText(action.subject)};
    for (const std::string& text : ValuesOf(action.text)) texts.push_back(NameText(text));
    for (const auto& section : ValuesOf(action.sections)) {
      std::wstring words{NameText(section.title.empty() ? section.name : section.title)};
      for (const std::string& line : ValuesOf(section.lines)) words += L"\n" + std::wstring(NameText(line));
      texts.push_back(hstring{words});
    }
    std::erase_if(texts, [](const hstring& text) { return text.empty(); });
    if (!texts.empty()) items.push_back(TextCard(at + "-text", std::move(texts)));
  }
}

// An answer the app has words for; else the program's own. `limited`: a plan's limit asks, and
// `resets` where its company said when it ends.
hstring ChoiceWords(const urnet::SidecarRunRequestOption& option, bool limited = false, bool resets = true) {
  const std::string& choice = option.choice;
  if (choice == urnet::SidecarRunChoicePaidModel && option.has_price) {
    return Say("plan_limit_paid", InSentence(ModelName(option.model_name, option.model)),
               PriceIn(option.input_nano_usd_per_million),
               PriceIn(option.output_nano_usd_per_million));
  }
  if (choice == urnet::SidecarRunChoicePaidModel) return Loc("bot_run_choose_paid");
  if (choice == urnet::SidecarRunChoiceLocalModel) return Loc("bot_run_use_local");
  if (choice == urnet::SidecarRunChoiceRetry) return Loc(limited ? "plans_try_again" : "retry");
  if (choice == urnet::SidecarRunChoiceAnotherModel) return Loc("bot_run_another_model");
  if (choice == urnet::SidecarRunChoiceAnotherProvider) return Loc("bot_run_another_provider");
  if (choice == urnet::SidecarRunChoiceAddCredit) return Loc("compute_add_credit");
  if (choice == urnet::SidecarRunChoiceRaiseBudget) return Loc("bot_run_raise_budget");
  if (choice == urnet::SidecarRunChoiceOnce) return Loc("approval_word_once");
  if (choice == urnet::SidecarRunChoiceAlways) return Loc("always");
  if (choice == urnet::SidecarRunChoiceWaitForReset) return Loc(resets ? "plan_limit_wait" : "plan_limit_wait_unknown");
  if (choice == urnet::SidecarRunChoiceStop) return Loc("bot_run_stop");
  if (choice == urnet::SidecarRunChoiceSteer) return Loc("plan_steer");
  if (choice == urnet::SidecarRunChoiceConfirmSettings) return Loc("settings_confirm_do");
  if (choice == urnet::SidecarRunChoiceSendAnyway) return Loc("delivery_review_send_anyway");
  return NameText(option.label.empty() ? option.option : option.label);
}

// Why a run stopped at one of the person's own provider keys.
hstring KeyStopWords(const urnet::SidecarRunRequest& request) {
  const std::wstring name = InSentence(request.provider_key_name);
  if (request.provider_key_stop == urnet::SidecarRunKeyStopLimit) return Say("provider_key_run_limit", name);
  if (request.provider_key_stop == urnet::SidecarRunKeyStopProviderLimit) return Say("provider_key_error_limit", name);
  return Say("provider_key_refused", name);
}

// What makes that key work again, on its page.
hstring KeyMendWords(const urnet::SidecarRunRequest& request) {
  if (request.provider_key_stop == urnet::SidecarRunKeyStopLimit) return Loc("provider_key_raise");
  if (request.provider_key_stop == urnet::SidecarRunKeyStopProviderLimit) {
    return Say("provider_key_raise_there", InSentence(request.provider_key_name));
  }
  return Loc("provider_key_replace_it");
}

// What a run asks, where the app has words for it; else the program's own.
hstring RequestTitle(const urnet::SidecarRunRequest& request) {
  const std::string& purpose = request.purpose;
  const hstring model = ModelName(request.model_name, request.model);
  // the tier of its model was switched off while it ran
  if (request.reason == "tier") return Loc("model_tiers_run_stopped");
  if (purpose == urnet::SidecarRunPurposeDeliveryReview) return Loc("delivery_review_failed");
  if (purpose == urnet::SidecarRunPurposeProviderKey) return KeyStopWords(request);
  if (purpose == urnet::SidecarRunPurposePlanLimit && !request.plan.empty()) {
    return Say("plan_limit_title", InSentence(request.plan));
  }
  if (purpose == urnet::SidecarRunPurposeModelFailure && !model.empty()) {
    return Say("bot_run_model_stopped", InSentence(model));
  }
  // a run on another device doesn't say which
  if (purpose == urnet::SidecarRunPurposeModelFailure) return Loc("bot_run_model_stopped_unnamed");
  if (purpose == urnet::SidecarRunPurposeModel) return Loc("bot_run_another_model");
  if (purpose == urnet::SidecarRunPurposeProvider) return Loc("bot_run_another_provider");
  if (purpose == urnet::SidecarRunPurposeProviderScope && !request.provider.empty() && !model.empty()) {
    return Say("bot_run_provider_for", InSentence(request.provider), InSentence(model));
  }
  if (purpose == urnet::SidecarRunPurposePaidModel) return Loc("bot_run_choose_paid");
  if (purpose == urnet::SidecarRunPurposeSettings) return Loc("settings_confirm_run_title");
  if (request.kind == urnet::SidecarRunRequestConnect && request.connect) {
    const urnet::SidecarRunRequestService& asked = *request.connect;
    return asked.connection.empty() ? Say("bot_run_connect_title", InSentence(asked.service_name))
                                    : Say("bot_run_connect_more", InSentence(asked.connection));
  }
  return request.title.empty() ? Loc("bot_run_request_title") : NameText(request.title);
}

// What an agent wants of a service, and why, in its own words.
void AddServiceAsked(std::vector<kit::Item>& items, const std::string& key, const urnet::SidecarRunRequestService& asked) {
  kit::Group features;
  for (const urnet::SidecarConnectionFeature& feature : ValuesOf(asked.features)) {
    features.rows.push_back({.key = key + "-feature-" + feature.id,
                             .title = winrt::to_hstring(feature.words.empty() ? feature.id : feature.words),
                             .whole = true});
  }
  if (!features.rows.empty()) {
    items.push_back({.key = key + "-features-title", .part = kit::SectionTitle{Loc("connections_features")}});
    items.push_back({.key = key + "-features", .part = std::move(features)});
  }
  if (!asked.agent_reason.empty()) {
    items.push_back({.key = key + "-why",
                     .part = kit::Facts{{{Loc("approval_field_agent_reason"), NameText(asked.agent_reason)}}}});
  }
}

std::vector<kit::Row> ChoiceRows(const urnet::SidecarRunRequest& request,
                                 const std::vector<urnet::SidecarRunRequestOption>& options, bool enabled,
                                 const RunCardActs& acts) {
  std::vector<kit::Row> rows;
  int number = 0;
  const bool limited = request.purpose == urnet::SidecarRunPurposePlanLimit;
  for (const auto& option : options) {
    std::function<void()> press = [requests = acts.requests, key = request.key, answer = option.option] {
      requests([key, answer](const auto& c) { c.choose(key, answer); });
    };
    // it answers nothing: credit is added on its own page, and the question stands until
    // the person comes back and says Retry, or another choice
    if (option.choice == urnet::SidecarRunChoiceAddCredit) press = acts.credit;
    rows.push_back({.key = request.key + "-choice-" + std::to_string(++number),
                    // chosen by its words, and a paid model by its price
                    .title = ChoiceWords(option, limited, 0 < request.reset_millis),
                    .whole = true,
                    .pill = TierPill(option.tier_id),
                    .end = kit::End::Go(),
                    .enabled = enabled,
                    .press = std::move(press),
                    .agrees = option.choice == urnet::SidecarRunChoiceSendAnyway ||
                              option.choice == urnet::SidecarRunChoiceConfirmSettings});
  }
  return rows;
}

// A review's last line before its choices: what one agrees to ends there.
std::string ReadingKey(const std::string& key) { return key + "-reading"; }

// What the run made did not pass its review (T70): why, what would go out, and then
// what to do with it.
void AddReviewRequest(std::vector<kit::Item>& items, const urnet::SidecarRunRequest& request, bool enabled,
                      const RunCardActs& acts) {
  const std::string& key = request.key;
  if (request.review) {
    AddReasons(items, key, *request.review);
    AddSent(items, key, *request.review);
  } else {
    items.push_back({.key = key + "-text", .part = kit::Words{NameText(request.message), kit::WordsUse::Code}});
  }
  AddNote(items, ReadingKey(key), Loc("delivery_review_reading"));
  // T70's order; one that the app doesn't know stands first, in its own words
  constexpr std::array<const char*, 3> kOrder{urnet::SidecarRunChoiceSendAnyway, urnet::SidecarRunChoiceRetry,
                                              urnet::SidecarRunChoiceStop};
  const auto place = [&kOrder](const urnet::SidecarRunRequestOption& option) {
    const auto found = std::find_if(kOrder.begin(), kOrder.end(),
                                    [&option](const char* choice) { return option.choice == choice; });
    return found == kOrder.end() ? std::ptrdiff_t{-1} : found - kOrder.begin();
  };
  std::vector<urnet::SidecarRunRequestOption> options = ValuesOf(request.options);
  std::stable_sort(options.begin(), options.end(),
                   [&place](const auto& one, const auto& other) { return place(one) < place(other); });
  items.push_back(GroupOf(key + "-choices", ChoiceRows(request, options, enabled, acts)));
}

// What a card says over its buttons. Another one is said while the card stands.
void ShowPinned(const xaml::Controls::TextBlock& line, const hstring& text, kit::Tone tone) {
  const bool same = line.Text() == text;
  line.Style(kit::StyleOf(ToneStyleKey(tone)));
  line.TextWrapping(xaml::TextWrapping::Wrap);
  SetWords(line, text);
  if (!same && !text.empty() && line.IsLoaded()) Announce(line);
}

}  // namespace

TypedFields::Fill TypedFields::Of(const std::string& key, const std::string& now) {
  Field& field = fields_[key];
  if (field.seen != now) {
    field.seen = now;
    // cleared, as after it was sent, or restored; anything else is behind what is typed
    if (now != field.typed && (now.empty() || field.typed.empty())) {
      field.typed = now;
      ++field.number;
    }
  }
  return {winrt::to_hstring(field.typed), field.number};
}

WorkBar::WorkBar(std::function<void()> open) {
  button_.Style(kit::StyleOf(L"KitRowButtonStyle"));
  button_.CornerRadius(xaml::CornerRadiusHelper::FromUniformRadius(kTight));
  button_.Padding(xaml::ThicknessHelper::FromLengths(0, kit::kSpaceXs, 0, kit::kSpaceXs));
  button_.Content(lines_->root());
  xaml::Automation::AutomationProperties::SetAutomationId(button_, L"sidecar.plan");
  button_.Click(Living([open = std::move(open)](const auto&, const auto&) { open(); }));
  Show(nullptr, false);
}

void WorkBar::Show(const urnet::SidecarWorkStatus* status, bool low) {
  const bool shows =
      status && status->state == urnet::SidecarWorkRun && status->kind != urnet::SidecarWorkKindNoGoal;
  SetShown(button_, shows);
  if (!shows) return;
  // how it ended says no more of what works on it
  const hstring activity = status->outcome.empty() ? ActivityWords(*status) : hstring{};
  const bool works = status->activity == urnet::SidecarWorkActivityWorking;
  const hstring progress = ProgressWords(*status);
  std::vector<kit::Item> lines;
  if (const std::optional<kit::Progress> bar = ProgressOf(*status)) {
    const hstring words = works ? progress : FactsLine({progress, activity});
    lines.push_back({.key = "work",
                     .part = kit::ProgressLines{*bar, works && low ? hstring{} : words,
                                                works ? activity : hstring{}}});
  } else {
    AddNote(lines, "work-words", FactsLine({progress, activity}));
  }
  // what it waits for, and for how long already
  std::vector<hstring> spoken{progress, activity};
  for (const auto& wait : ValuesOf(status->waits)) {
    spoken.push_back(WaitedSinceWords(wait.cause, wait.started_at_millis));
    AddNote(lines, "wait-" + wait.key, spoken.back());
  }
  lines_->Show(std::move(lines));
  spoken.push_back(Loc("bot_work_open_plan"));
  xaml::Automation::AutomationProperties::SetName(button_, FactsLine(spoken));
}

void AddDeadline(std::vector<kit::Item>& items, const urnet::SidecarRunDeadlineSnapshot& deadline, bool running,
                 DeadlineSize size, const RunCardActs& acts) {
  if (!deadline.card) return;
  const urnet::SidecarRunCard& card = *deadline.card;
  if (!HasDeadline(card)) {
    if (!running || !card.intent) return;
    const urnet::SidecarRunIntent& intent = *card.intent;
    items.push_back(GroupOf("understood", {{.key = "understood",
                                            .title = Loc("plan_understood"),
                                            .supporting = NameText(intent.goal.empty() ? intent.ask : intent.goal),
                                            .supportingLines = 2,
                                            .end = kit::End::Go(),
                                            .press = acts.details}}));
    return;
  }
  const bool ready = 0 < card.ready_millis;
  const bool idle = deadline.act.empty();
  hstring parts;
  if (ready && 0 < card.later_count) {
    parts = Loc("bot_deadline_later") + L" " +
            Say("bot_work_of", CountIn(card.later_kept_count), CountIn(card.later_count));
  } else if (!ready && 0 < card.first_count) {
    parts = Say("bot_work_of", CountIn(card.first_checked_count), CountIn(card.first_count));
  }
  std::vector<kit::Action> actions = DeadlineActions(card, idle, acts);
  // what the person has to answer keeps its buttons
  const bool oneRow = size != DeadlineSize::Whole && !card.can_review && !actions.empty();
  // in a low window with large text the row has one line's room: by when, unless there is
  // something newer to say
  const bool oneLine = oneRow && size == DeadlineSize::Line;
  const bool due = oneLine && 0 < card.due_millis && !ready && card.overdue_minutes <= 0 &&
                   card.phase != urnet::SidecarRunStopped;
  const hstring facts =
      FactsLine({ready && card.due_millis <= 0 ? hstring{} : DueWords(card),
                 ready ? Say("bot_deadline_delivered", InSentence(ClockText(card.ready_millis))) : hstring{}, parts});
  items.push_back(GroupOf(
      "deadline",
      {{.key = "deadline",
        .title = due ? Say("bot_deadline_due", InSentence(ClockText(card.due_millis))) : DeadlineTitle(card),
        .whole = !oneLine,
        .supporting = oneLine ? hstring{} : facts,
        .end = !idle    ? kit::End::Busy(Loc("loading"))
               : oneRow ? kit::End::Menu(actions)
                        : kit::End::Go(),
        .press = acts.details}}));
  if (!oneRow) items.push_back({.key = "deadline-acts", .part = kit::Actions{std::move(actions)}});
  if (!deadline.failed_act.empty()) {
    AddSaid(items, "deadline-failed", NotTakenWords(deadline.failed_reason), kit::Tone::Danger);
  }
}

WaitingCards::WaitingCards(std::function<void()> resized) : resized_(std::move(resized)) { panel_.Spacing(kit::kSpaceM); }

std::shared_ptr<WaitingCards::Card> WaitingCards::Make() {
  using xaml::Controls::ScrollViewer;
  auto made = std::make_shared<Card>();
  made->root.Style(kit::StyleOf(L"KitAttentionStyle"));
  made->root.MaxHeight(room_);
  made->title = kit::MakeText(L"KitAttentionTitleTextStyle");
  made->parts = kit::Column::MakeHead();
  xaml::Controls::StackPanel words;
  words.Spacing(kTight);
  words.Children().Append(made->title);
  words.Children().Append(made->parts->root());
  made->text.Content(words);
  made->text.VerticalScrollBarVisibility(xaml::Controls::ScrollBarVisibility::Auto);
  made->text.HorizontalScrollMode(xaml::Controls::ScrollMode::Disabled);
  // a card that comes is said once, by its title
  made->text.Loaded([](const auto& sender, const auto&) { Announce(sender.template as<kit::FrameworkElement>()); });
  const auto seen = [card = std::weak_ptr<Card>(made)] {
    if (const auto shown = card.lock()) Draw(*shown);
  };
  made->read = std::make_unique<ReadThrough>(made->text, seen, ReadThrough::On::Card);
  made->read->EndsWith([card = made.get()]() -> kit::FrameworkElement {
    return card->lastAsked.empty() ? nullptr : card->parts->At(card->lastAsked);
  });
  made->pinned = kit::MakeText(L"KitDetailTextStyle");
  made->acts = kit::Column::MakeHead();
  const kit::FrameworkElement acts = made->acts->root();
  made->pinned.Margin(xaml::ThicknessHelper::FromLengths(0, kTight, 0, 0));
  acts.Margin(xaml::ThicknessHelper::FromLengths(0, kTight, 0, 0));
  for (const kit::FrameworkElement& part : {kit::FrameworkElement(made->pinned), acts, made->parts->root()}) {
    part.SizeChanged(Living([this](const auto&, const auto&) {
      if (resized_) resized_();
    }));
  }
  xaml::Controls::Grid content;
  content.RowDefinitions().Append(xaml::Controls::RowDefinition());
  for (int i = 0; i < 2; ++i) {
    xaml::Controls::RowDefinition row;
    row.Height(xaml::GridLengthHelper::Auto());
    content.RowDefinitions().Append(row);
  }
  const kit::FrameworkElement parts[] = {made->read->root(), made->pinned, acts};
  for (int row = 0; row < 3; ++row) {
    xaml::Controls::Grid::SetRow(parts[row], row);
    content.Children().Append(parts[row]);
  }
  made->root.Child(content);
  return made;
}

void WaitingCards::SetLow(bool low) {
  if (std::exchange(low_, low) != low) Show(std::vector<WaitingCard>(shown_));
}

void WaitingCards::Show(const std::vector<WaitingCard>& cards) {
  shown_ = cards;
  cards_.Show(
      cards, [](const WaitingCard& card) { return card.key; }, [this](const WaitingCard&) { return Make(); },
      [this](size_t at, const std::shared_ptr<Card>& card) {
        panel_.Children().InsertAt(static_cast<uint32_t>(at), card->root);
      },
      [this](size_t at) { panel_.Children().RemoveAt(static_cast<uint32_t>(at)); });
  for (size_t i = 0; i < cards.size(); ++i) {
    const std::shared_ptr<Card>& card = cards_.ViewAt(i);
    SetWords(card->title, cards[i].title);
    const bool brief = low_ && !cards[i].shortWarning.empty();
    ShowPinned(card->pinned, Paragraphs({brief ? cards[i].shortWarning : cards[i].warning, cards[i].problem}),
               cards[i].problem.empty() ? kit::Tone::Caution : kit::Tone::Danger);
    // the card is one thing to a screen reader, by its title
    xaml::Automation::AutomationProperties::SetName(card->root, cards[i].title);
    xaml::Automation::AutomationProperties::SetName(card->text, cards[i].title);
    std::vector<kit::Item>& items = card->texts = cards[i].items;
    card->given.clear();
    std::vector<kit::Action> after;
    if (!items.empty() && std::holds_alternative<kit::Actions>(items.back().part)) {
      kit::Item bar = std::move(items.back());
      items.pop_back();
      auto& acts = std::get<kit::Actions>(bar.part);
      acts.folded = low_ && cards[i].folds;
      if (low_ && cards[i].yesAfter) {
        for (const kit::Action& action : acts.actions) {
          if (action.agrees) after.push_back(action);
        }
        std::erase_if(acts.actions, [](const kit::Action& action) { return action.agrees; });
      }
      if (!acts.actions.empty()) card->given.push_back(std::move(bar));
    }
    if (brief) AddNote(items, cards[i].key + "-warning", cards[i].warning);
    if (!after.empty()) items.push_back({.key = cards[i].key + "-yes", .part = kit::Actions{std::move(after)}});
    card->lastAsked = cards[i].lastAsked;
    Draw(*card);
    card->read->Ask(cards[i].key + "\n" + cards[i].asked);
    // off again where this is another request than before
    Draw(*card);
  }
  ShowTitles();
}

void WaitingCards::Draw(const Card& card) {
  const auto held = [&card](std::vector<kit::Item> items) {
    for (kit::Item& item : items) {
      if (auto* acts = std::get_if<kit::Actions>(&item.part)) card.read->Hold(acts->actions);
      if (auto* group = std::get_if<kit::Group>(&item.part)) card.read->Hold(group->rows);
    }
    return items;
  };
  card.parts->Show(held(card.texts));
  SetShown(card.acts->root(), !card.given.empty());
  card.acts->Show(held(card.given));
}

void WaitingCards::SetRoom(double height) {
  if (std::exchange(room_, height) != height) {
    for (const xaml::UIElement& card : panel_.Children()) card.as<kit::FrameworkElement>().MaxHeight(height);
  }
  ShowTitles();
}

// A screen reader has the title as the card's name all the same.
void WaitingCards::ShowTitles() {
  for (size_t i = 0; i < shown_.size(); ++i) {
    const std::shared_ptr<Card>& card = cards_.ViewAt(i);
    const bool goes = shown_[i].plainTitle && room_ < Fixed(*card) + LinesHigh(3) + kTight;
    SetShown(card->title, !shown_[i].title.empty() && !goes);
  }
}

double WaitingCards::Fixed(const Card& card) {
  // KitAttentionStyle's own edge and padding
  double height = 26;
  for (const kit::FrameworkElement& part : {kit::FrameworkElement(card.pinned), card.acts->root()}) {
    if (part.Visibility() == xaml::Visibility::Visible) height += part.ActualHeight() + kTight;
  }
  return height;
}

double WaitingCards::least(int lines) {
  if (panel_.Children().Size() == 0) return 0;
  const Card& first = *cards_.ViewAt(0);
  return Fixed(first) + LinesHigh(lines);
}

namespace {

// What a run that waits for the person's settings asks them to confirm.
std::string SettingsOf(const urnet::SidecarRunRequest& request) {
  std::string asked;
  for (const auto& setting : ValuesOf(request.settings)) {
    asked += "\n" + setting.key + "\n" + setting.reason;
    if (setting.value) asked += "\n" + winrt::to_string(settings::SettingValueWords(setting.key, *setting.value));
  }
  return asked;
}

// All a person decides by: with another word in it, it is another request. A review is
// another one when it was made again.
std::string AskedOf(const urnet::SidecarRunRequest& request) {
  const std::string service = request.connect ? request.connect->service_id + "\n" + request.connect->feature_ids + "\n" +
                                                    request.connect->connection + "\n" + request.connect->agent_reason
                                              : std::string();
  return request.title + "\n" + request.message + "\n" +
         (request.review ? std::to_string(request.review->created_millis) : std::string()) + SettingsOf(request) + service;
}

// The same of a question: what the person chose and typed in it doesn't make it another.
std::string AskedOf(const std::vector<urnet::SidecarRunQuestionPart>& parts) {
  std::string asked;
  for (const auto& part : parts) {
    asked += part.question + "\n";
    for (const auto& option : ValuesOf(part.options)) {
      asked += option.recommended ? "*" : "-";
      asked += option.label + "\n" + option.description + "\n" + option.preview + "\n";
    }
  }
  return asked;
}

// How often it can be done, where that isn't once.
kit::Facts UsesOf(const auto& approval) {
  kit::Facts facts;
  if (approval.template_ || 1 < approval.use_count) {
    facts.facts.push_back({Loc("settings_approval_uses"), CountText(approval.use_count)});
  }
  return facts;
}

}  // namespace

WaitingCard ApprovalCard(const urnet::SidecarAgentApproval& approval, const RunCardActs& acts) {
  const std::string key = "approval-" + approval.key;
  WaitingCard card{.key = key, .title = Loc("bot_agents_needs_approval"), .plainTitle = true};
  if (approval.tainted) {
    card.warning = Loc("private_outside");
    card.shortWarning = Loc("approval_field_tainted");
  }
  if (!approval.detail) return card;
  const urnet::SidecarApprovalDetail& detail = *approval.detail;
  card.asked = settings::ApprovalAsked(detail);
  std::vector<kit::Item>& items = card.items;
  // what a yes means and what to look out for come before what it is about: that can be
  // longer than the card
  AddNote(items, key + "-act", settings::ApprovalActWords(detail.action_id));
  if (detail.agent) {
    // a teammate asks for a session: who, for what and how long, as on the approval's page
    settings::AddApprovalRequest(items, detail);
  } else {
    settings::AddApprovalAsked(items, key + "-", detail.meanings, detail.warnings, detail.fields, approval.tainted,
                               UsesOf(detail));
  }
  // the core's own text, where this build's words don't say it all. The events of a calendar,
  // the machines of a removal and the number to compare have words on the approval's page alone
  const bool wholeHere = settings::ApprovalIsWorded(detail) && ValuesOf(detail.events).empty() &&
                         ValuesOf(detail.workers).empty() && detail.safety_number.empty();
  if (!wholeHere && !detail.text.empty()) {
    items.push_back({.key = key + "-text", .part = kit::Words{NameText(detail.text), kit::WordsUse::Code}});
  }
  settings::AddApprovalLines(items, key + "-ids", detail.support_fields);

  const bool idle = approval.deciding_id.empty();
  const auto decision = [&](const char* label, const char* decision) {
    return kit::Action{.label = Loc(label),
                       // the version goes with it, so a decision is of what the person read
                       .run =
                           [approvals = acts.approvals, id = approval.key, version = approval.version, decision] {
                             approvals([id, version, decision](const auto& c) { c.decide(id, version, decision); });
                           },
                       .enabled = idle,
                       .busy = approval.deciding_id == decision};
  };
  // why this device takes no yes, where Approve would be, and what helps
  const std::vector<hstring> reasons = settings::ApprovalNoteTexts(detail.reasons);
  settings::AddApprovalWarnings(items, key + "-reason", detail.reasons);
  if (detail.instead) AddNote(items, key + "-instead", settings::ApprovalNoteText(*detail.instead));
  // its run ended: a yes does nothing any more, a no takes it off the list
  if (detail.retired) AddNote(items, key + "-retired", Loc("approval_retired"));
  // what a yes lets a teammate do, and what it replaces: the last words before the buttons
  if (detail.agent && detail.offers_approve) settings::AddApprovalSessionTerms(items, *detail.agent);
  if (detail.can_approve) {
    AddNote(items, key + "-prompt", settings::ApprovalPromptWords(detail));
  }
  std::vector<kit::Action> actions;
  if (detail.can_deny) actions.push_back(decision("bot_run_deny", urnet::SidecarDecisionDeny));
  if (detail.can_approve) {
    if (detail.mail_session) {
      if (!actions.empty()) {
        items.push_back({.key = key + "-deny", .part = kit::Actions{.actions = std::move(actions)}});
        actions.clear();
      }
      actions.push_back(decision("approval_mail_send_one", urnet::SidecarDecisionApprove));
      actions.back().agrees = true;
      actions.push_back(decision("burner_send", urnet::SidecarDecisionMailSession));
    } else {
      actions.push_back(decision("bot_run_approve", urnet::SidecarDecisionApprove));
    }
    actions.back().agrees = true;
  }
  // who may decide it where this device may not, or what came of the last decision
  const std::string& outcome = approval.outcome_id;
  if (!outcome.empty()) {
    const bool failed = outcome == urnet::SidecarApprovalsOutcomeRefused;
    const hstring words = failed && !approval.outcome_text.empty()
                              ? NameText(approval.outcome_text)
                              : settings::ApprovalOutcome(outcome, approval.outcome_text, approval.outcome_unlock_id, {});
    if (failed) {
      card.problem = words;
    } else {
      AddSaid(items, key + "-outcome", words, kit::Tone::Neutral);
    }
  } else if (actions.empty() && reasons.empty() && !detail.instead) {
    AddNote(items, key + "-elsewhere", AnswerOnWords(approval.answer_devices, approval.answer_devices_more));
  }
  items.push_back({.key = key + "-acts", .part = kit::Actions{.actions = std::move(actions), .equal = true}});
  return card;
}

WaitingCard ApprovalElsewhereCard(const std::string& key, const urnet::SidecarThreadApprovalView& approval) {
  WaitingCard card{.key = "elsewhere-" + key, .title = Loc("bot_run_approval_title")};
  if (approval.tainted) card.warning = Loc("private_outside");
  AddNote(card.items, "act", settings::ApprovalActWords(approval.approval_kind));
  settings::AddApprovalAsked(card.items, {}, approval.meanings, approval.warnings, approval.fields, approval.tainted,
                             UsesOf(approval));
  if (!settings::ApprovalIsWorded(approval)) {
    card.items.push_back({.key = "text", .part = kit::Words{NameText(approval.text), kit::WordsUse::Code}});
  }
  settings::AddApprovalLines(card.items, "ids", approval.support_fields);
  settings::AddApprovalWarnings(card.items, "reason", approval.reasons);
  AddNote(card.items, "notes", Paragraphs({approval.parked ? Loc("bot_run_carries_on") : hstring{},
                                           // answered on this device, and it goes out once it is online
                                           approval.answer_unsent
                                               ? Loc("bot_run_approval_unsent")
                                               : AnswerOnWords(approval.answer_devices, approval.answer_devices_more),
                                           approval.shortened ? Loc("bot_run_approval_cut") : hstring{}}));
  return card;
}

WaitingCard DialogCard(const urnet::SidecarThreadRow& row, const DialogState& state, TypedFields& fields) {
  const urnet::SidecarThreadRequestView& request = *row.request;
  const std::string& id = request.request_id;
  const std::string key = "dialog-" + id;
  // the harness's own question, in the same words as one of this computer
  urnet::SidecarRunRequest named;
  named.purpose = request.purpose;
  named.title = request.title;
  WaitingCard card{.key = key, .title = RequestTitle(named)};
  card.asked = request.title + "\n" + request.message;
  for (const std::string& option : ValuesOf(request.options)) card.asked += "\n" + option;
  if (row.untrusted) card.warning = Loc("bot_run_untrusted_text");
  card.problem = state.problem;
  if (!request.message.empty()) {
    card.items.push_back({.key = key + "-text", .part = kit::Words{NameText(request.message)}});
  }
  if (request.maybe_charged) {
    card.items.push_back({.key = key + "-charged", .part = kit::Words{Loc("bot_run_maybe_charged")}});
  }
  const auto answer = [&](const char* field, const auto& value) {
    nlohmann::json response;
    response[field] = value;
    return [answer = state.answer, id, json = response.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)] {
      answer(id, json);
    };
  };
  const kit::Action cancel{.label = Loc("cancel"), .run = answer("cancelled", true), .enabled = state.idle};
  kit::Actions actions;
  if (request.method == urnet::SidecarRunRequestModelTiers && state.tiers) {
    // it goes on by itself once the page is accepted
    card.title = Loc("model_tiers_waits");
    actions.actions = {{.label = Loc("model_tiers_see"), .run = state.tiers}};
    if (state.answer) actions.actions.push_back(cancel);
    card.items.push_back({.key = key + "-acts", .part = std::move(actions)});
    return card;
  }
  // what a review found is on that device alone, and so is a connection's page
  if (!state.answer || request.is_delivery_review) {
    AddNote(card.items, key + "-where", Loc("bot_run_request_elsewhere"));
  } else if (request.method == urnet::SidecarRunRequestSelect) {
    std::vector<kit::Row> rows;
    const std::vector<std::string> choices = ValuesOf(request.choices);
    for (const std::string& option : ValuesOf(request.options)) {
      urnet::SidecarRunRequestOption worded;
      worded.option = option;
      // what a paid model is and costs stands in the option's own text alone
      if (rows.size() < choices.size() && choices[rows.size()] != urnet::SidecarRunChoicePaidModel) {
        worded.choice = choices[rows.size()];
      }
      rows.push_back({.key = key + "-" + std::to_string(rows.size()),
                      .title = ChoiceWords(worded),
                      .whole = true,
                      .enabled = state.idle,
                      .press = answer("value", option)});
    }
    card.items.push_back(GroupOf(key + "-choices", std::move(rows)));
    actions.actions = {cancel};
  } else if (request.method == urnet::SidecarRunRequestConfirm) {
    // No first, as an approval has Deny
    actions.equal = true;
    actions.actions = {{.label = Loc("no"), .run = answer("confirmed", false), .enabled = state.idle},
                       {.label = Loc("yes"),
                        .run = answer("confirmed", true),
                        .enabled = state.idle,
                        .busy = state.sending,
                        .agrees = true}};
  } else if (request.method == urnet::SidecarRunRequestInput) {
    const TypedFields::Fill fill = fields.Of(key, state.text);
    const bool has = state.text.find_first_not_of(" \t\r\n") != std::string::npos;
    card.items.push_back({.key = key + "-field",
                          .part = kit::Field{.label = Loc("bot_thr_reply"),
                                             .text = fill.text,
                                             .fill = fill.number,
                                             .placeholder = NameText(request.placeholder),
                                             .enabled = state.idle,
                                             .edited =
                                                 [&fields, key, id, edited = state.edited](std::string text) {
                                                   fields.Typed(key, text);
                                                   edited(id, text);
                                                 },
                                             .entered = has ? std::function<void()>(answer("value", state.text))
                                                            : std::function<void()>()}});
    actions.actions = {{.label = Loc("send"),
                        .run = answer("value", state.text),
                        .enabled = state.idle && has,
                        .busy = state.sending},
                       cancel};
  } else {
    AddNote(card.items, key + "-where", Loc("bot_run_request_elsewhere"));
  }
  if (!actions.actions.empty()) card.items.push_back({.key = key + "-acts", .part = std::move(actions)});
  return card;
}

WaitingCard DeliveryCard(const urnet::SidecarDelivery& delivery, const RunCardActs& acts,
                         std::function<void()> openRun) {
  using Controller = urnet::SidecarDeliveriesViewController;
  const std::string& id = delivery.key;
  const std::string key = "delivery-" + id;
  const int64_t revision = delivery.revision;
  WaitingCard card{
      .key = key, .title = Loc("delivery_review_failed"), .yesAfter = true, .asked = std::to_string(revision)};
  std::vector<kit::Item>& items = card.items;
  if (delivery.review) {
    AddReasons(items, key, *delivery.review);
    AddSent(items, key, *delivery.review);
  } else {
    items.push_back({.key = key + "-text", .part = kit::Words{NameText(delivery.text), kit::WordsUse::Code}});
  }
  if (0 < delivery.expires_at_millis) {
    AddNote(items, key + "-until", Say("delivery_dropped_at", InSentence(ClockText(delivery.expires_at_millis))));
  }
  if (!delivery.problem.empty()) {
    card.problem = delivery.problem == urnet::SidecarDeliveryProblemChanged   ? Loc("delivery_changed")
                   : delivery.problem == urnet::SidecarDeliveryProblemOffline ? Loc("load_failed")
                                                                              : Loc("connected_apps_unconfirmed");
  }
  std::vector<kit::Action> actions;
  actions.push_back({.label = Loc("delivery_review_dont_send"),
                     .run =
                         [deliveries = acts.deliveries, id, revision] {
                           deliveries([id, revision](const Controller& c) { c.refuse(id, revision); });
                         },
                     .enabled = delivery.can_refuse && !delivery.acting});
  actions.push_back({.label = Loc("delivery_review_send_anyway"),
                     .run =
                         [deliveries = acts.deliveries, id, revision] {
                           deliveries([id, revision](const Controller& c) { c.send(id, revision); });
                         },
                     .enabled = delivery.can_send && !delivery.acting,
                     .agrees = true});
  if (openRun) actions.push_back({.label = Loc("delivery_review_open"), .run = std::move(openRun)});
  if (acts.request) {
    actions.push_back({.label = Loc("delivery_request"),
                       .run = [request = acts.request, text = delivery.text] { request(text); }});
  }
  items.push_back({.key = key + "-acts", .part = kit::Actions{std::move(actions)}});
  return card;
}

WaitingCard RequestCard(const urnet::SidecarRunRequest& request, const RunCardActs& acts, TypedFields& fields) {
  using Controller = urnet::SidecarRunRequestsViewController;
  const std::string& key = request.key;
  const bool idle = !request.sending;
  const bool enabled = request.can_answer && idle;
  const auto act = [&acts](std::function<void(const Controller&)> run) {
    return [requests = acts.requests, run = std::move(run)] { requests(run); };
  };
  const bool limit = request.purpose == urnet::SidecarRunPurposePlanLimit;
  const bool review = request.purpose == urnet::SidecarRunPurposeDeliveryReview;
  const bool ofKey = request.purpose == urnet::SidecarRunPurposeProviderKey;
  const bool failed = request.purpose == urnet::SidecarRunPurposeModelFailure;
  const urnet::SidecarRunRequestService* service =
      request.kind == urnet::SidecarRunRequestConnect && request.connect ? &*request.connect : nullptr;
  WaitingCard card{.key = "request-" + key, .title = RequestTitle(request)};
  card.asked = AskedOf(request);
  std::vector<kit::Item>& items = card.items;
  if (review) {
    AddReviewRequest(items, request, enabled, acts);
    card.lastAsked = ReadingKey(key);
  } else if (request.purpose == urnet::SidecarRunPurposeSettings) {
    // its message is `ur`'s
    settings::AddSettingsToConfirm(items, key, ValuesOf(request.settings));
  } else if (service) {
    if (service->tainted) card.warning = Loc("private_outside");
    AddServiceAsked(items, key, *service);
  } else {
    if (request.untrusted) card.warning = Loc("bot_run_untrusted_text");
    // why a model failed, in the person's language where the cause has words. Of a key the
    // title says it
    const hstring cause = failed ? RunFailedWords(request.code) : hstring{};
    const hstring text = ofKey ? hstring{} : cause.empty() ? NameText(request.message) : cause;
    if (!text.empty()) items.push_back({.key = key + "-text", .part = kit::Words{text}});
  }
  // the provider's own words, where the person's own key was asked with
  if ((ofKey || (failed && !request.provider_key_name.empty())) && !request.provider_text.empty()) {
    AddNote(items, key + "-said-by", Say("provider_key_said", InSentence(request.provider_key_name)));
    items.push_back({.key = key + "-said", .part = kit::Words{NameText(request.provider_text)}});
  }
  if (failed && !request.buyer.empty()) {
    items.push_back({.key = key + "-buyer", .part = kit::Words{Say("bot_run_credit_from", InSentence(request.buyer))}});
  }
  if (limit) {
    const hstring resets = 0 < request.reset_millis ? Say("plan_limit_resets", InSentence(ClockText(request.reset_millis)))
                                                    : Loc("plan_limit_resets_unknown");
    const hstring asks = 0 < request.reset_millis || request.retry_millis <= 0
                             ? hstring{}
                             : Say("plans_retry_at", InSentence(request.plan_company),
                                   InSentence(ClockText(request.retry_millis)));
    AddNote(items, key + "-reset", RowLines({resets, asks, Loc("plan_limit_nothing_yet")}));
  }
  // part of the question, right over its answers: Retry is the person's yes to it
  if (request.maybe_charged) items.push_back({.key = key + "-charged", .part = kit::Words{Loc("bot_run_maybe_charged")}});

  const kit::Action cancel{.label = Loc("cancel"),
                           .run = act([key](const Controller& c) { c.cancel(key); }),
                           .enabled = request.can_cancel && idle};
  kit::Actions actions;
  if (review) {
    // each of its choices is a row
  } else if (request.kind == urnet::SidecarRunRequestSelect) {
    std::vector<kit::Row> rows = ChoiceRows(request, ValuesOf(request.options), enabled, acts);
    if (ofKey && acts.providerKey && !request.provider_key.empty()) {
      // it is mended on its own page, and "Try again" goes on with it after that
      rows.insert(rows.begin(), {.key = key + "-mend",
                                 .title = KeyMendWords(request),
                                 .whole = true,
                                 .end = kit::End::Go(),
                                 .enabled = enabled,
                                 .press = [open = acts.providerKey, slug = request.provider_key] { open(slug); }});
    }
    if (limit && !request.usage_url.empty()) {
      // the company's own page, which answers nothing here
      rows.push_back({.key = key + "-usage",
                      .title = Loc("plans_manage_usage"),
                      .whole = true,
                      .end = kit::End::Go(),
                      .press = [url = request.usage_url] { OpenLink(url); }});
    }
    if (request.can_always_wait) {
      rows.push_back({.key = key + "-always",
                      .title = Loc("plan_limit_always_wait"),
                      .whole = true,
                      .end = kit::End::Switch(request.always_wait, [requests = acts.requests, plan = request.plan](bool on) {
                        requests([plan, on](const Controller& c) { c.setAlwaysWait(plan, on); });
                      })});
    }
    items.push_back(GroupOf(key + "-choices", std::move(rows)));
    if (request.always_wait_failed) AddSaid(items, key + "-always-failed", NotTakenWords({}), kit::Tone::Danger);
    if (request.can_cancel) actions.actions = {cancel};
  } else if (request.kind == urnet::SidecarRunRequestConfirm) {
    // No first, as an approval has Deny
    actions.equal = true;
    actions.actions = {{.label = Loc("no"),
                        .run = act([key](const Controller& c) { c.confirm(key, false); }),
                        .enabled = enabled},
                       {.label = Loc("yes"),
                        .run = act([key](const Controller& c) { c.confirm(key, true); }),
                        .enabled = enabled,
                        .agrees = true}};
  } else if (request.kind == urnet::SidecarRunRequestInput) {
    const TypedFields::Fill fill = fields.Of(key, request.text);
    items.push_back({.key = key + "-field",
                     .part = kit::Field{.label = Loc("bot_thr_reply"),
                                        .text = fill.text,
                                        .fill = fill.number,
                                        .placeholder = NameText(request.placeholder),
                                        .enabled = idle,
                                        .edited =
                                            [&fields, key, requests = acts.requests](std::string text) {
                                              fields.Typed(key, text);
                                              requests([key, text](const Controller& c) { c.setText(key, text); });
                                            },
                                        .entered = act([key](const Controller& c) { c.sendText(key); })}});
    actions.actions = {{.label = Loc("send"),
                        .run = act([key](const Controller& c) { c.sendText(key); }),
                        .enabled = enabled},
                       cancel};
  } else if (request.kind == urnet::SidecarRunRequestDisclosure) {
    AddNote(items, key + "-asks", Loc("bot_run_notice_asks"));
    kit::Action later = cancel;
    later.label = Loc("bot_run_not_now");
    actions.actions = {{.label = Loc("bot_run_read_notice"),
                        .run = [open = acts.disclosure, key] { open(key); },
                        .enabled = idle},
                       later};
  } else if (service) {
    // the sign-in there answers it by itself
    kit::Action later = cancel;
    later.label = Loc("bot_run_not_now");
    actions.actions = {{.label = service->connection.empty() ? Loc("connect") : Loc("add"),
                        .run = [open = acts.connect, asked = *service] { open(asked); },
                        .enabled = idle},
                       later};
  } else {
    // one the app doesn't know is answered elsewhere
    AddNote(items, key + "-where", Loc("bot_run_request_elsewhere"));
    actions.actions = {cancel};
  }
  if (!request.failed_reason.empty()) card.problem = NotTakenWords(request.failed_reason);
  items.push_back({.key = key + "-acts", .part = std::move(actions)});
  return card;
}

bool WaitsForAnswer(const urnet::SidecarRunQuestion& question) {
  return question.state == urnet::SidecarRunQuestionWaiting || question.state == urnet::SidecarRunQuestionSending;
}

namespace {

std::string OptionKey(const std::string& key, size_t part, const urnet::SidecarRunQuestionOption& option) {
  return key + "-" + std::to_string(part) + "-" + std::to_string(option.option);
}

std::string PreviewKey(const std::string& optionKey) { return optionKey + "-preview"; }

}  // namespace

void AddQuestionParts(std::vector<kit::Item>& items, const std::string& key,
                      const std::vector<urnet::SidecarRunQuestionPart>& parts, bool named, bool enabled,
                      const QuestionActs& acts, TypedFields& fields) {
  for (size_t at = 0; at < parts.size(); ++at) {
    const urnet::SidecarRunQuestionPart& part = parts[at];
    const int64_t number = static_cast<int64_t>(at);
    const std::string partKey = key + "-" + std::to_string(at);
    if (named) {
      AddNote(items, partKey + "-head", NameText(part.header));
    } else {
      if (!part.header.empty()) {
        items.push_back({.key = partKey + "-head", .part = kit::SectionTitle{NameText(part.header)}});
      }
      items.push_back({.key = partKey, .part = kit::Words{NameText(part.question)}});
    }
    std::vector<kit::Row> rows;
    for (const auto& option : ValuesOf(part.options)) {
      const std::string optionKey = OptionKey(key, at, option);
      rows.push_back({.key = optionKey,
                      .title = NameText(option.label),
                      .whole = true,
                      .supporting = FactsLine(
                          {option.recommended ? Loc("plan_recommended") : hstring{}, NameText(option.description)}),
                      .end = kit::End::Choice(option.chosen),
                      .enabled = enabled,
                      .press = [choose = acts.choose, number, chosen = option.option,
                                on = !(option.chosen && part.multiple)] { choose(number, chosen, on); }});
      if (option.preview.empty()) continue;
      // under the answer it shows, which starts a card of its own again
      items.push_back(GroupOf(optionKey + "-row", std::move(rows)));
      rows.clear();
      items.push_back({.key = PreviewKey(optionKey),
                       .part = kit::Words{NameText(option.preview), kit::WordsUse::Code}});
    }
    if (!rows.empty()) items.push_back(GroupOf(partKey + "-options", std::move(rows)));
    const std::string fieldKey = partKey + "-other";
    const TypedFields::Fill fill = fields.Of(fieldKey, part.other);
    items.push_back({.key = fieldKey,
                     .part = kit::Field{.label = ValuesOf(part.options).empty() ? Loc("bot_thr_reply") : Loc("plan_other"),
                                        .text = fill.text,
                                        .fill = fill.number,
                                        .enabled = enabled,
                                        .edited = [&fields, fieldKey, other = acts.other, number](std::string text) {
                                          fields.Typed(fieldKey, text);
                                          other(number, text);
                                        }}});
  }
}

WaitingCard QuestionCard(const urnet::SidecarRunQuestion& question, const RunCardActs& acts, TypedFields& fields) {
  using Controller = urnet::SidecarRunQuestionsViewController;
  const std::string& key = question.key;
  const bool idle = question.state != urnet::SidecarRunQuestionSending;
  const auto& parts = ValuesOf(question.parts);
  // one question names the card, and several each stand over their answers
  const bool one = parts.size() == 1;
  WaitingCard card{.key = "question-" + key, .title = one ? NameText(parts[0].question) : hstring{}};
  // the second of its actions only sends the answer that is marked in the list
  card.folds = true;
  card.asked = AskedOf(parts);
  for (size_t part = 0; part < parts.size(); ++part) {
    for (const auto& option : ValuesOf(parts[part].options)) {
      if (!option.recommended) continue;
      card.lastAsked = OptionKey(key, part, option);
      if (!option.preview.empty()) card.lastAsked = PreviewKey(card.lastAsked);
    }
  }
  std::vector<kit::Item>& items = card.items;
  if (question.tainted) card.warning = Loc("bot_run_untrusted_text");
  AddQuestionParts(items, key, parts, one, idle,
                   {.choose =
                        [questions = acts.questions, key](int64_t part, int64_t option, bool chosen) {
                          questions([key, part, option, chosen](const Controller& c) { c.choose(key, part, option, chosen); });
                        },
                    .other =
                        [questions = acts.questions, key](int64_t part, const std::string& text) {
                          questions([key, part, text](const Controller& c) { c.setOther(key, part, !text.empty(), text); });
                        }},
                   fields);
  AddNote(items, key + "-until",
          FactsLine({question.working ? Loc("plan_work_continues") : hstring{},
                     0 < question.deadline_millis
                         ? Say("bot_question_answer_by", InSentence(ClockText(question.deadline_millis)))
                         : hstring{}}));
  if (!question.failed_reason.empty()) card.problem = NotTakenWords(question.failed_reason);
  kit::Actions actions;
  if (!question.one_tap || question.can_send) {
    actions.actions.push_back({.label = Loc("send"),
                               .run =
                                   [questions = acts.questions, key] {
                                     questions([key](const Controller& c) { c.send(key); });
                                   },
                               .enabled = question.can_send && idle});
  }
  if (question.can_send_recommended) {
    actions.actions.push_back({.label = Loc("plan_use_recommendation"),
                               .run =
                                   [questions = acts.questions, key] {
                                     questions([key](const Controller& c) { c.sendRecommended(key); });
                                   },
                               .enabled = idle,
                               .agrees = true});
  }
  items.push_back({.key = key + "-acts", .part = std::move(actions)});
  return card;
}

}  // namespace urnw::sidecar::bot
