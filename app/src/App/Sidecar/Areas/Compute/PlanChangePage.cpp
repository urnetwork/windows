// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Compute/PlanChangePage.h"

#include <optional>
#include <string>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Compute/PlanSheet.h"
#include "Sidecar/Areas/Compute/PlanWords.h"
#include "Sidecar/Core/PlanChangeWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::compute {

using Change = PlanChangePage::Change;
using Ask = urnet::SidecarComputeChangeAsk;
using Plan = urnet::SidecarComputeChangePlan;
using Controller = Plans::Controller;

namespace {

std::wstring NameIn(const std::optional<Plan>& plan) { return plan ? InSentence(plan->name) : std::wstring(); }
std::wstring DayIn(int64_t millis) { return InSentence(DayText(millis)); }

// What it costs a month, in the store's own text where a store sells it.
std::wstring PriceIn(const std::optional<Plan>& plan) {
  if (!plan) return {};
  return plan->store_price.empty() ? ExactIn(plan->month_nano_usd) : InSentence(plan->store_price);
}

// What holds now, and from the renewal on.
hstring StandWords(const Change& change) {
  if (!change.plan) return {};
  if (change.state == urnet::SidecarComputeChangeRenews) {
    return Say("compute_change_renews", NameIn(change.plan), DayIn(change.end_millis), PriceIn(change.plan));
  }
  if (change.state == urnet::SidecarComputeChangeWaits) {
    return Say("compute_change_waits", NameIn(change.plan), DayIn(change.next_millis), NameIn(change.next),
               PriceIn(change.next));
  }
  if (change.state == urnet::SidecarComputeChangeEnds) {
    return Say("compute_change_ends", NameIn(change.plan), DayIn(change.end_millis));
  }
  return {};
}

// The question, or what came of it. "" for a line that this app has no words for.
hstring LineWords(const Ask& ask) {
  using Takes = PlanChangeLine::Takes;
  const PlanChangeLine line = PlanChangeLineOf(ask.line_id);
  if (!line.key) return {};
  const std::wstring from = NameIn(ask.from);
  const std::wstring to = NameIn(ask.to);
  const std::wstring day = DayIn(ask.start_millis);
  switch (line.takes) {
    case Takes::Nothing: return Loc(line.key);
    case Takes::PlanDateNextPrice: return Say(line.key, from, day, to, PriceIn(ask.to));
    case Takes::PlanDateNextPriceOther: return Say(line.key, from, day, to, PriceIn(ask.to), NameIn(ask.leaves));
    case Takes::PlanPriceDateOther: return Say(line.key, from, PriceIn(ask.from), day, NameIn(ask.leaves));
    case Takes::PlanDatePrice: return Say(line.key, from, day, PriceIn(ask.from));
    case Takes::NextDate: return Say(line.key, to, day);
    case Takes::PlanDate: return Say(line.key, to, day);
  }
  return {};
}

}  // namespace

const Change* PlanChangePage::shown() const {
  const Plans::Snapshot* now = context_.plans->now();
  return now && now->change && now->change->open ? &*now->change : nullptr;
}

std::vector<kit::Item> PlanChangePage::Items() const {
  std::vector<kit::Item> items;
  const Change* change = shown();
  if (!change) return items;
  const Plans::Snapshot& now = *context_.plans->now();
  const std::wstring unread{Loc("compute_balance_unread")};
  items.push_back({.key = "change-read",
                   .part = kit::Read{.view = ViewOfRead(now.read, {.empty = unread, .failed = unread, .unavailable = unread}),
                                     .retry = [plans = context_.plans] {
                                       plans->Act([](const Controller& c) { c.refresh(); });
                                     }}});
  if (const hstring stand = StandWords(*change); !stand.empty()) AddSaid(items, "change-stand", stand, kit::Tone::Neutral);
  if (const char* where = PlanChangeWhereKey(change->where_id)) {
    items.push_back({.key = "change-where", .part = kit::Note{Loc(where)}});
  }
  if (!change->manage_market.empty()) {
    const hstring words = MarketWords(change->manage_market);
    kit::Row manage{.key = "change-manage",
                    .title = words.empty() ? Loc("widget_open") : words,
                    .whole = true,
                    .end = kit::End::Go(),
                    .press = [plans = context_.plans, market = change->manage_market] { plans->ManageRenewal(market); }};
    items.push_back({.key = "change-manage", .part = kit::Group{{std::move(manage)}}});
    AddManageFailed(items, now);
  }
  // why, before the press that asks
  if (change->account_sign_in_first) {
    items.push_back({.key = "change-sign-in", .part = kit::Note{Loc("compute_paygo_sign_in")}});
  }
  AddPlans(items, *change);
  return items;
}

void PlanChangePage::AddPlans(std::vector<kit::Item>& items, const Change& change) const {
  for (const auto& row : ValuesOf(change.rows)) {
    if (!row.plan) continue;
    const Plan& plan = *row.plan;
    kit::Group group;
    kit::Row named{.key = "plan", .title = NameText(plan.name), .whole = true};
    named.supporting =
        FactsLine({row.current ? Loc("compute_plan_yours") : hstring{}, row.next ? Loc("compute_change_next") : hstring{},
                   plan.compute_credits == 0 ? hstring{} : Say("compute_tier_monthly", plan.compute_credits)});
    named.end = kit::End::Value(Say("compute_per_month", PriceIn(row.plan)));
    group.rows.push_back(std::move(named));
    if (row.can_now) {
      group.rows.push_back({.key = "now",
                            .title = Loc("compute_change_now"),
                            .whole = true,
                            .supporting = Say("compute_change_now_price", ExactIn(row.now_nano_usd)),
                            .end = kit::End::Go(),
                            .press = [plans = context_.plans, id = plan.plan] {
                              plans->Act([id](const Controller& c) { c.openPlan(id); });
                            }});
    }
    if (const char* label = PlanAtRenewalKey(row.at_renewal_id)) {
      group.rows.push_back({.key = "renewal",
                            .title = Loc(label),
                            .whole = true,
                            .end = kit::End::Go(),
                            .press = [plans = context_.plans, id = plan.plan] {
                              plans->Act([id](const Controller& c) { c.askChange(id); });
                            }});
    }
    items.push_back({.key = "change-plan-" + plan.plan, .part = std::move(group)});
    // the mark says the one, and that nothing is sold here is said once, over the rows
    if (row.reason_id != urnet::SidecarComputeReasonCurrentPlan &&
        row.reason_id != urnet::SidecarComputeReasonNotSoldHere) {
      if (const hstring why = ReasonWords(row.reason_id); !why.empty()) {
        items.push_back({.key = "change-why-" + plan.plan, .part = kit::Note{why}});
      }
    }
  }
}

void PlanChangePage::DrawAsk() {
  const Change* change = shown();
  if (!change || !change->ask || change->ask->kind.empty()) {
    ask_.Close();
    return;
  }
  const Ask& ask = *change->ask;
  const hstring line = LineWords(ask);
  const bool sending = ask.state == urnet::SidecarComputeActionSending;
  const bool unknown = ask.state == urnet::SidecarComputeActionUnknown;
  const bool asks = !unknown && ask.state != urnet::SidecarComputeActionDone;
  SheetParts sheet{.title = Loc("compute_change_title")};
  if (ask.state == urnet::SidecarComputeActionFailed) {
    AddSaid(sheet.items, "change-failed", ErrorWords(ask.error_id, Loc("compute_pay_failed")), kit::Tone::Danger);
  }
  AddSaid(sheet.items, "change-line", line, kit::Tone::Neutral);
  if (unknown) {
    // it turns into what holds by itself: the same change isn't sent twice
    AddSaid(sheet.items, "change-unknown", ErrorWords(ask.error_id, Loc("connections_check")), kit::Tone::Caution);
  }
  if (const char* label = PlanAtRenewalKey(ask.kind); asks && label) {
    sheet.action = {.label = Loc(label),
                    .run =
                        [plans = context_.plans, revision = ask.revision] {
                          plans->Act([revision](const Controller& c) { c.sendChange(revision); });
                        },
                    // nobody agrees to a change that this app has no words for
                    .enabled = !ask.revision.empty() && !line.empty(),
                    .busy = sending,
                    .agrees = true};
    sheet.asked = winrt::to_string(line);
  }
  // the sdk takes nothing back while it sends
  sheet.canLeave = !sending;
  ask_.Show(over_, context_, std::move(sheet),
            [plans = context_.plans] { plans->Act([](const Controller& c) { c.askChange(""); }); });
}

// ---- to look at with no account ----------------------------------------------------

Plans::Snapshot SamplePlanChange(const char* state, const char* ask, const char* askState, const char* errorId) {
  const auto plan = [](const char* id, const char* name, int64_t dollars) {
    Plan made;
    made.plan = id;
    made.name = name;
    made.month_nano_usd = dollars * 1'000'000'000;
    made.compute_credits = dollars;
    return made;
  };
  const Plan mini = plan("mini", "Mini", 5);
  const Plan pro = plan("pro", "Pro", 20);
  const Plan ultra = plan("ultra", "Ultra", 100);
  constexpr int64_t kRenewal = 1'798'000'000'000;
  Change change;
  change.shows = change.open = true;
  change.state = state;
  change.plan = pro;
  change.end_millis = kRenewal;
  change.where_id = urnet::SidecarComputeChangeHere;
  const bool waits = change.state == urnet::SidecarComputeChangeWaits;
  if (waits) {
    change.next = mini;
    change.next_millis = kRenewal;
  }
  urnet::SidecarComputeChangeRow smaller;
  smaller.plan = mini;
  smaller.next = waits;
  if (!waits) smaller.at_renewal_id = urnet::SidecarComputeChangeToOther;
  urnet::SidecarComputeChangeRow own;
  own.plan = pro;
  own.current = true;
  own.reason_id = urnet::SidecarComputeReasonCurrentPlan;
  if (waits) own.at_renewal_id = urnet::SidecarComputeChangeKeep;
  if (change.state == urnet::SidecarComputeChangeEnds) own.at_renewal_id = urnet::SidecarComputeChangeRenew;
  urnet::SidecarComputeChangeRow larger;
  larger.plan = ultra;
  larger.can_now = true;
  larger.now_nano_usd = 41'500'000'000;
  larger.at_renewal_id = urnet::SidecarComputeChangeToOther;
  change.rows = urnet::SidecarComputeChangeRowList{smaller, own, larger};
  if (*ask) {
    Ask question;
    question.kind = waits ? urnet::SidecarComputeChangeKeep : urnet::SidecarComputeChangeToOther;
    question.line_id = ask;
    question.from = pro;
    question.to = waits ? pro : mini;
    if (waits) question.leaves = mini;
    question.start_millis = kRenewal;
    question.state = askState;
    question.error_id = errorId;
    if (question.state.empty() || question.state == urnet::SidecarComputeActionFailed) question.revision = "1";
    change.ask = std::move(question);
  }
  Plans::Snapshot plans;
  plans.version = 1;
  plans.read = SampleRead(urnet::SidecarReadContent);
  plans.change = std::move(change);
  return plans;
}

}  // namespace urnw::sidecar::compute
