// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/ModelWords.h"
#include "Sidecar/Areas/Bot/ProvidersScreen.h"
#include "Sidecar/Areas/Compute/Compute.h"
#include "Sidecar/Areas/Compute/ComputeBar.h"
#include "Sidecar/Areas/Compute/PaygoPage.h"
#include "Sidecar/Areas/Compute/PlanChangePage.h"
#include "Sidecar/Areas/Compute/PlanSheet.h"
#include "Sidecar/Areas/Compute/PlanWords.h"
#include "Sidecar/Areas/Compute/SpendChart.h"
#include "Sidecar/Areas/Storage/StorageLines.h"
#include "Sidecar/Core/ComputeBarLook.h"
#include "Sidecar/Core/RefundLook.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Links.h"
#include "Sidecar/Shell/Plans.h"
#include "Sidecar/Shell/TextCard.h"

namespace urnw::sidecar::compute {

namespace {

using Controller = urnet::SidecarComputeViewController;
using Snapshot = urnet::SidecarComputeViewSnapshot;
using Charge = urnet::SidecarComputeChargeRow;
using Credit = urnet::SidecarComputeCreditRow;

constexpr int64_t kWeek = 7;

hstring BalanceText(int64_t nanoUsd) { return kit::MoneyText(nanoUsd, kit::MoneyForm::Balance); }
std::wstring BalanceIn(int64_t nanoUsd) { return InSentence(BalanceText(nanoUsd)); }
hstring RefundedWords(int64_t nanoUsd) {
  return nanoUsd == 0 ? hstring{} : Say("compute_refunded", BalanceIn(nanoUsd));
}

// "" for a state that needs none.
hstring StateWords(const std::string& state) {
  if (state == "low") return Loc("compute_state_low");
  if (state == "grace") return Loc("compute_state_grace");
  if (state == "suspended") return Loc("compute_state_suspended");
  if (state == "closed") return Loc("compute_state_closed");
  return {};
}

hstring ServiceWords(const std::string& service) {
  if (service == urnet::SidecarComputeServiceInference) return Loc("compute_service_inference");
  if (service == urnet::SidecarComputeServiceEnclaves) return Loc("compute_service_enclaves");
  if (service == urnet::SidecarComputeServiceSearch) return Loc("compute_service_web_search");
  if (service == urnet::SidecarComputeServiceAdjustments) return Loc("compute_service_adjustments");
  return Loc("compute_service_other");
}

// Why a code wasn't redeemed.
hstring RedeemErrorWords(const std::string& errorId) {
  if (errorId == urnet::SidecarComputeRedeemUnknown || errorId == urnet::SidecarComputeRedeemEmpty) {
    return Loc("compute_redeem_code_unknown");
  }
  if (errorId == urnet::SidecarComputeRedeemEnded) return Loc("compute_redeem_code_ended");
  if (errorId == urnet::SidecarComputeRedeemUsed) return Loc("compute_redeem_code_redeemed");
  if (errorId == urnet::SidecarComputeRedeemRecently) return Loc("compute_redeem_redeemed_recently");
  if (errorId == urnet::SidecarComputeRedeemPaidNeeded) return Loc("compute_redeem_paid_lot_required");
  if (errorId == urnet::SidecarComputeErrorDailyLimit) return Loc("compute_redeem_daily_limit");
  if (errorId == urnet::SidecarComputeErrorBalanceCap) return Loc("compute_redeem_balance_cap");
  if (errorId == urnet::SidecarComputeErrorBusy) return Loc("compute_redeem_rate_limited");
  return Loc("compute_redeem_failed");
}

kit::Row SpendRow(const char* kind, const urnet::SidecarComputeSpendRow& spent) {
  kit::Row row{.key = std::string(kind) + "-" + spent.key,
               .title = spent.name.empty() ? Loc("unknown") : NameText(spent.name),
               .whole = true};
  // under 0 for nothing to say
  if (0 <= spent.cached_basis_points) {
    row.supporting = Say("compute_tier_cache", InSentence(bot::ShareOfBasisPoints(spent.cached_basis_points)),
                         spent.cache_write_tokens);
  }
  row.end = kit::End::Value(BalanceText(spent.amount_nano_usd));
  return row;
}

kit::Row ChargeRow(const Charge& charge) {
  const std::string& name = charge.model_name.empty() ? charge.enclave_name : charge.model_name;
  kit::Row row{.key = charge.key, .title = name.empty() ? ServiceWords(charge.service) : NameText(name)};
  row.supporting = FactsLine(
      {bot::HourText(charge.start_millis), NameText(charge.agent_name), NameText(charge.member_name),
       NameText(charge.provider_name),
       charge.overrun_nano_usd == 0 ? hstring{} : Say("compute_charge_overrun", ExactIn(charge.overrun_nano_usd)),
       charge.asked_model.empty() ? hstring{} : Say("compute_charge_asked", InSentence(charge.asked_model))});
  row.end = kit::End::Value(bot::PriceText(charge.amount_nano_usd));
  return row;
}

hstring CreditKindWords(const std::string& kind) {
  if (kind == urnet::SidecarComputeCreditBought) return Loc("compute_credit_bought");
  if (kind == urnet::SidecarComputeCreditPlan) return Loc("compute_credit_plan");
  if (kind == urnet::SidecarComputeCreditPromotion) return Loc("compute_credit_promotion");
  if (kind == urnet::SidecarComputeCreditPaygo) return Loc("compute_tier_paygo");
  if (kind == urnet::SidecarComputeCreditAdjustment) return Loc("compute_credit_adjustment");
  return Loc("unknown");
}

// What became of it. "" for a state that a later server adds: the amount alone is true.
hstring CreditStateWords(const Credit& credit) {
  const hstring left = credit.left_nano_usd == 0 ? hstring{} : Say("compute_credit_left", BalanceIn(credit.left_nano_usd));
  if (credit.state == urnet::SidecarComputeCreditOpen) return left;
  if (credit.state == urnet::SidecarComputeCreditUsed) return Loc("compute_credit_used");
  if (credit.state == urnet::SidecarComputeCreditExpired) {
    return Say("compute_credit_expired", BalanceIn(credit.expired_nano_usd));
  }
  if (credit.state == urnet::SidecarComputeCreditRefunded) {
    return FactsLine({Say("compute_credit_refunded", BalanceIn(credit.refunded_nano_usd)), left});
  }
  if (credit.state == urnet::SidecarComputeCreditReversed) return Loc("compute_credit_reversed");
  return {};
}

// Whether a store gives it back, on its own page.
bool IsStoreRefund(const std::string& refundBy) {
  return refundBy == urnet::SidecarComputeRefundByAppStore ||
         refundBy == urnet::SidecarComputeRefundByGooglePlay;
}

// `ask` opens its refund, for a credit that the card or a store gives back.
kit::Row CreditRow(const Credit& credit, std::function<void()> ask) {
  if (credit.kind == urnet::SidecarComputeCreditExtended) {
    // it added none: what there was stays valid longer. No amount, no state, nothing to press
    return {.key = credit.key,
            .title = SayCount("compute_credit_extended", credit.extended_days, credit.extended_days),
            .whole = true};
  }
  kit::Row row{.key = credit.key, .title = CreditKindWords(credit.kind), .whole = true};
  // everything else lapses with the balance, whose day stands over it
  const bool lapses = credit.kind == urnet::SidecarComputeCreditPromotion && 0 < credit.left_nano_usd &&
                      0 < credit.expire_millis;
  const bool isByCard = credit.refund_by == urnet::SidecarComputeRefundByCard;
  row.supporting = FactsLine({CreditStateWords(credit), lapses ? Loc("expires") : hstring{},
                              lapses ? DayText(credit.expire_millis) : hstring{},
                              isByCard ? Say("compute_refund_until", InSentence(DayText(credit.refund_until_millis)))
                                       : hstring{}});
  const hstring amount = BalanceText(credit.amount_nano_usd);
  const hstring added = 0 < credit.amount_nano_usd ? bot::Signed(L'+', amount) : amount;
  if (!isByCard && !IsStoreRefund(credit.refund_by)) {
    row.end = kit::End::Value(added);
    return row;
  }
  row.end = kit::End::Go(added);
  row.press = std::move(ask);
  return row;
}

// What came of a refund. It is made once the server says so: when the card shows it, or
// how long that takes, is nothing that is known here.
hstring RefundSaidWords(const RefundLook& look) {
  switch (look.said) {
    case RefundLook::Said::Nothing: return {};
    case RefundLook::Said::Done: return Say("compute_refund_done", BalanceIn(look.amountNanoUsd));
    case RefundLook::Said::Unknown: return Loc("compute_refund_unknown");
    case RefundLook::Said::Changed: return Loc("compute_refund_changed");
    case RefundLook::Said::NotRefundable: return Loc("compute_refund_none");
    case RefundLook::Said::NotAllowed: return Loc("compute_refund_not_allowed");
    case RefundLook::Said::Failed: return Loc("compute_refund_failed");
  }
  return {};
}

kit::Tone RefundTone(RefundLook::Said said) {
  if (said == RefundLook::Said::Done) return kit::Tone::Good;
  return said == RefundLook::Said::Unknown ? kit::Tone::Caution : kit::Tone::Danger;
}

// Whether the person may see what was added. Until that is known the row is there.
bool HasCredits(const Snapshot& now) {
  return !now.credit_read || (now.credit_read->state != urnet::SidecarReadNotAllowed &&
                              now.credit_read->state != urnet::SidecarReadUnavailable);
}

// A list that is open from the page: it is read only then.
enum class OpenList { None, Activity, Credits };

class BalanceScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit BalanceScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("account_compute_balance")),
        charges_(Loc("activity"), Loc("compute_activity_unread"),
                 {.row = [](const Charge& charge) { return ChargeRow(charge); },
                  .group = [](const Charge& charge) { return charge.day; },
                  .title = [](const Charge& charge) { return bot::ModelDayText(charge.day); }},
                 {.loadOlder = [this] { Act([](const Controller& c) { c.loadOlder(); }); },
                  .loadNewer = [this] { Act([](const Controller& c) { c.loadNewer(); }); },
                  .atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewest(at); }); }}),
        credits_(Loc("compute_credits"), Loc("compute_credits_unread"),
                 {.row =
                      [this](const Credit& credit) {
                        return CreditRow(credit,
                                         [this, key = credit.key, by = credit.refund_by] { AskRefund(key, by); });
                      },
                  .group = [](const Credit& credit) { return credit.day; },
                  .title = [](const Credit& credit) { return bot::ModelDayText(credit.day); }},
                 {.loadOlder = [this] { Act([](const Controller& c) { c.loadOlderCredits(); }); },
                  .loadNewer = [this] { Act([](const Controller& c) { c.loadNewerCredits(); }); },
                  .atNewest = [this](bool at) { Act([at](const Controller& c) { c.setCreditsAtNewest(at); }); }}),
        providers_(root(), context, [this](auto act) {
          if (providerHolder_) providerHolder_->Act(std::move(act));
        }),
        redeem_([this](const std::string&) { return RedeemSheet(); }, [this](const std::string&) { EndRedeem(); }),
        refund_([this](const std::string&) { return RefundSheet(); }, [this](const std::string&) { EndRefund(); }),
        store_([this](const std::string& by) { return StoreSheet(by); },
               [this](const std::string&) { ShowStore({}); }),
        paygo_(root(), context),
        change_(root(), context) {
    listening_ = context.plans->Listen([this] {
      // what renews beside the plan, pay as you go, and a change of the plan
      if (shown_ && open_->load() == OpenList::None) DrawPage();
      DrawPaygo();
      DrawChange();
    });
    // what was used, as the bar that leads here says it
    listeningBar_ = host().compute().Listen([this] {
      if (shown_) DrawPage();
    });
  }

  // It is open for as long as somebody looks at it.
  ~BalanceScreen() override {
    if (paygoShown_) context().plans->ClosePaygo();
    if (changeShown_) context().plans->CloseChange();
  }

  void OpenController() {
    context().plans->OpenForBalance();
    const auto built = [](Controller controller) {
      if (controller) controller.setBuild(urnet::ClientDistributionWindows, false);
      return controller;
    };
    OpenAnywhere(
        [built](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return built(sidecar.openComputeViewController(api));
        },
        [built](const urnet::Api& api) { return built(api.openSidecarComputeViewController()); },
        [open = open_](const Controller& controller) { TellOpen(controller, open->load()); });
    providerHolder_ = &Hold<urnet::SidecarModelProvidersViewController, urnet::SidecarModelProvidersSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return sidecar.openModelProvidersViewController(api);
        },
        [this](const urnet::SidecarModelProvidersSnapshot* snapshot) { ShowProviders(snapshot); });
    // what our servers do with the files of a plan that ended is the storage's to say
    Hold<urnet::SidecarStorageViewController, urnet::SidecarStorageSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openStorageViewController(api); },
        [this](const urnet::SidecarStorageSnapshot* storage) {
          ShowPlanEnd(storage ? storage->plan_end : std::nullopt);
        });
  }

  void ShowPlanEnd(std::optional<urnet::SidecarStoragePlanEnd> end) {
    planEnd_ = std::move(end);
    if (shown_) DrawPage();
  }

  void ShowProviders(const urnet::SidecarModelProvidersSnapshot* snapshot) {
    providers_.Draw(snapshot);
    if (shown_) DrawPage();
  }
  void ShowList(OpenList list) {
    // one page at a time
    if (list != OpenList::None && paygoShown_) context().plans->ClosePaygo();
    if (list != OpenList::None && changeShown_) context().plans->CloseChange();
    open_->store(list);
    Act([list](const Controller& c) { TellOpen(c, list); });
    if (list == OpenList::None) CloseInner();
    DrawLists();
  }
  void ShowRedeem() {
    code_.clear();
    redeeming_ = true;
    Act([](const Controller& c) { c.clearNotices(); });
    DrawRedeem();
  }
  // Where a credit that a store sold is given back, "" to close it.
  void ShowStore(const std::string& by) { store_.Show(root(), context(), by); }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (snapshot) {
      charges_.Show(snapshot->charge_list, snapshot->charge_rows);
      credits_.Show(snapshot->credit_list, snapshot->credit_rows);
    }
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    // the lists hold them
    if (shown_) {
      shown_->charge_rows.reset();
      shown_->credit_rows.reset();
    }
    DrawPage();
    DrawLists();
    DrawRedeem();
    DrawRefund();
    DrawPaygo();
    DrawChange();
  }

 private:
  using Items = std::vector<kit::Item>;

  static void TellOpen(const Controller& controller, OpenList list) {
    controller.setActivityShown(list == OpenList::Activity);
    controller.setCreditsShown(list == OpenList::Credits);
  }

  static ReadWords Words() {
    const std::wstring unread{Loc("compute_balance_unread")};
    return {.empty = unread, .failed = unread, .unavailable = unread};
  }

  void DrawPage() {
    Items items;
    storage::AddPlanEnd(items, planEnd_, context());
    providers_.Add(items);
    items.push_back(ReadItem(shown_ ? &*shown_ : nullptr, Words()));
    if (shown_ && HasContent(*shown_)) AddBalance(items);
    // paying never waits for the balance's read, nor hides with it
    AddPay(items);
    // nothing else is said before anything was read
    if (shown_ && shown_->read && shown_->read->state != urnet::SidecarReadLoading) {
      AddPlan(items);
      if (const Plans::Snapshot* plans = context().plans->now()) {
        AddOtherRenewals(items, context().plans);
        AddManageFailed(items, *plans);
      }
      if (HasContent(*shown_)) AddReserves(items);
      AddSpending(items);
      kit::Row activity{.key = "activity", .title = Loc("activity"), .end = kit::End::Go()};
      activity.press = [this] { ShowList(OpenList::Activity); };
      kit::Group lists{{std::move(activity)}};
      if (HasCredits(*shown_)) {
        kit::Row credits{.key = "credits", .title = Loc("compute_credits"), .end = kit::End::Go()};
        credits.press = [this] { ShowList(OpenList::Credits); };
        lists.rows.push_back(std::move(credits));
      }
      items.push_back({.key = "activity", .part = std::move(lists)});
      AddTerms(items);
    }
    Show(std::move(items));
  }

  void OpenPlans(const char* sheet, const char* action = "enclave") { context().plans->Open(sheet, action); }

  // ---- the balance ----

  void AddBalance(Items& items) {
    const Snapshot& now = *shown_;
    if (const hstring state = StateWords(now.state); !state.empty()) {
      kit::Attention low{.title = state};
      if (const int64_t count = now.at_risk_enclave_count; 0 < count) {
        low.text = SayCount("compute_at_risk_enclaves", count, count);
      }
      items.push_back({.key = "state", .part = std::move(low)});
    }
    // the card on top of the page says it, where the storage can be asked
    if (const int64_t days = now.storage_days_left; 0 < days && !planEnd_) {
      items.push_back({.key = "storage-warning",
                       .part = kit::Attention{.title = SayCount("compute_storage_delete_days", days, days),
                                              .text = DateTimeText(now.storage_delete_millis)}});
    }
    const ComputeBarLook bar = ComputeBarLookOf(host().compute().now());
    if (bar.shown) AddBar(items, bar);
    items.push_back(
        {.key = "balance", .part = kit::Words{BalanceText(now.balance_nano_usd), kit::WordsUse::Figure}});
    const auto note = [&items](const char* id, const hstring& words) {
      if (!words.empty()) items.push_back({.key = id, .part = kit::Note{words}});
    };
    if (now.read->stale != "none") {
      note("as-of", Say("compute_balance_as_of", InSentence(DateTimeText(now.update_millis))));
    }
    if (0 < now.credit_expire_millis) note("expires", FactsLine({Loc("expires"), DayText(now.credit_expire_millis)}));
    // a part of the balance above, never an amount beside it
    if (0 < now.promo_nano_usd) note("promo", Say("compute_promo_part", BalanceIn(now.promo_nano_usd)));
    kit::Facts figures{{{Loc("available"), BalanceText(now.available_nano_usd)}}};
    if (bar.figure == ComputeBarLook::Figure::Amount && !bar.sinceDay.empty()) {
      figures.facts.push_back(
          {Say("compute_used_since", InSentence(bot::ModelDayText(bar.sinceDay))), BalanceText(bar.usedNanoUsd)});
    }
    if (now.held_nano_usd != 0) figures.facts.push_back({Loc("compute_held"), BalanceText(now.held_nano_usd)});
    items.push_back({.key = "figures", .part = std::move(figures)});
  }

  // The bar that led here, from the same snapshot, and what is used before the balance.
  void AddBar(Items& items, const ComputeBarLook& bar) {
    items.push_back({.key = "bar", .part = kit::Custom{.make =
                                                           [this] {
                                                             parts_ = std::make_unique<ComputeParts>(
                                                                 ComputeParts::Place{.speaks = true});
                                                             return parts_->root();
                                                           },
                                                       .update = [this, bar](const auto&) { parts_->Draw(bar); }}});
    if (!bar.storageShown) return;
    kit::Row storage{.key = "included-storage",
                     .title = Loc("compute_storage_included"),
                     .whole = true,
                     .supporting = Loc("compute_storage_first"),
                     .end = kit::End::Go(StoredOfIncluded(bar))};
    storage.press = [this] { context().open({"ST3", ""}); };
    items.push_back({.key = "included-storage", .part = kit::Group{{std::move(storage)}}});
  }

  void AddPay(Items& items) {
    const std::string act = shown_ ? shown_->pay_act : std::string();
    kit::Action pay{.label = Loc("compute_tier_plans"), .run = [this] { OpenPlans(urnet::SidecarComputeSheetPlans); }};
    if (act == urnet::SidecarComputePayCredits) {
      pay = {.label = Loc("compute_add_credit"), .run = [this] { OpenPlans(urnet::SidecarComputeSheetCredits); }};
    } else if (act == urnet::SidecarComputePayChange) {
      pay.run = [this] { OpenPlans(urnet::SidecarComputeSheetNone); };
    } else if (act == urnet::SidecarComputePayRequest) {
      pay = {.label = Loc("compute_tier_ask"), .run = [this] { OpenPlans(urnet::SidecarComputeSheetNone); }};
    }
    kit::Action redeem{.label = Loc("compute_redeem_code"), .run = [this] { ShowRedeem(); }};
    items.push_back({.key = "pay", .part = kit::Actions{{std::move(pay), std::move(redeem)}, true}});
  }

  void AddPlan(Items& items) {
    const Snapshot& now = *shown_;
    kit::Group group;
    if (!now.plan_name.empty()) AddPlanRows(group);
    AddChange(group);
    AddPaygo(group);
    if (!group.rows.empty()) items.push_back({.key = "plan", .part = std::move(group)});
  }

  // The day the plan renews, or ends once it was cancelled.
  hstring PlanDayWords(const Snapshot& now) const {
    const auto& plans = context().plans->now();
    if (plans && plans->paid_ending && plans->paid_end_millis != 0) {
      return Say("compute_change_ends", InSentence(now.plan_name), InSentence(DayText(plans->paid_end_millis)));
    }
    return now.plan_renew_millis == 0 ? hstring{} : Say("compute_tier_renews", InSentence(DayText(now.plan_renew_millis)));
  }

  void AddPlanRows(kit::Group& group) {
    const Snapshot& now = *shown_;
    kit::Row plan{.key = "plan", .title = NameText(now.plan_name), .whole = true, .end = kit::End::Go()};
    plan.supporting =
        FactsLine({now.plan_credits == 0 ? hstring{} : Say("compute_tier_monthly", now.plan_credits),
                   PlanDayWords(now)});
    plan.press = [this, sells = now.plan_credits == 0] {
      OpenPlans(sells ? urnet::SidecarComputeSheetPlans : urnet::SidecarComputeSheetNone);
    };
    group.rows.push_back(std::move(plan));
    if (const hstring words = MarketWords(now.plan_market); !words.empty()) {
      kit::Row market{.key = "plan-market", .title = words, .whole = true, .end = kit::End::Go()};
      market.press = [this, id = now.plan_market] { context().plans->ManageRenewal(id); };
      group.rows.push_back(std::move(market));
    }
  }

  // Pay as you go, which opens its page.
  void AddPaygo(kit::Group& group) {
    const Snapshot& now = *shown_;
    const urnet::SidecarComputePaygo* paygo = context().plans->paygo();
    const PaygoState state = PaygoRowOf(now.paygo_state, paygo && paygo->shows_off);
    if (state == PaygoState::None) return;
    const PaygoSays says =
        PaygoStateSays(state, now.paygo_block_nano_usd, now.paygo_added_nano_usd, now.paygo_cap_nano_usd);
    kit::Row row{.key = "paygo",
                 .title = Loc("compute_tier_paygo"),
                 .whole = true,
                 .supporting = says.words,
                 .supportingTone = says.tone,
                 .end = kit::End::Go()};
    row.press = [this] {
      if (open_->load() != OpenList::None) ShowList(OpenList::None);
      if (changeShown_) context().plans->CloseChange();
      context().plans->OpenPaygo();
    };
    group.rows.push_back(std::move(row));
  }

  // Another amount for the monthly plan, which opens its page.
  void AddChange(kit::Group& group) {
    const Plans::Snapshot* plans = context().plans->now();
    if (!plans || !plans->change || !plans->change->shows) return;
    kit::Row row{.key = "plan-change", .title = Loc("compute_change_title"), .whole = true, .end = kit::End::Go()};
    row.press = [this] {
      if (open_->load() != OpenList::None) ShowList(OpenList::None);
      if (paygoShown_) context().plans->ClosePaygo();
      context().plans->OpenChange();
    };
    group.rows.push_back(std::move(row));
  }

  // Its page, for as long as the plans' controller has it open and no other is.
  void DrawChange() {
    const bool isOpen = change_.shown() && !paygoShown_ && open_->load() == OpenList::None;
    if (isOpen) {
      changeShown_ = true;
      OpenInner("plan-change", Loc("compute_change_title"), [this] { context().plans->CloseChange(); });
      ShowInner(change_.Items());
    } else if (std::exchange(changeShown_, false) && !paygoShown_ && open_->load() == OpenList::None) {
      CloseInner();
    }
    change_.DrawAsk();
  }

  // Its page, for as long as the plans' controller has it open.
  void DrawPaygo() {
    const bool isOpen = paygo_.shown() && open_->load() == OpenList::None;
    if (isOpen) {
      paygoShown_ = true;
      OpenInner("paygo", Loc("compute_tier_paygo"), [this] { context().plans->ClosePaygo(); });
      ShowInner(paygo_.Items());
    } else if (std::exchange(paygoShown_, false) && open_->load() == OpenList::None) {
      CloseInner();
    }
    paygo_.DrawAsk();
  }

  // What is set aside, apart from what can be spent.
  void AddReserves(Items& items) {
    const Snapshot& now = *shown_;
    kit::Group group;
    for (const auto& reserve : ValuesOf(now.reserves)) {
      kit::Row row{.key = "reserve-" + reserve.enclave_id,
                   .title = reserve.name.empty() ? Loc("compute_service_enclaves") : NameText(reserve.name),
                   .whole = true};
      if (0 < reserve.need_nano_usd) {
        row.supporting = Say("compute_reserve_needs", ExactIn(reserve.need_nano_usd));
      } else if (reserve.state == urnet::SidecarComputeActionFailed) {
        row.supporting = Loc("compute_reserve_failed");
      } else {
        row.supporting = Say("compute_tier_reserved", InSentence(DayText(reserve.end_millis)),
                             ExactIn(reserve.left_nano_usd));
      }
      if (reserve.can_change) {
        const auto change = [this, id = reserve.enclave_id, revision = reserve.revision](bool on) {
          Act([id, revision, on](const Controller& c) { c.setReserve(id, revision, on); });
        };
        row.end = kit::End::Switch(reserve.renew, change);
      }
      group.rows.push_back(std::move(row));
    }
    if (0 < now.storage_kept_nano_usd) {
      group.rows.push_back({.key = "storage-kept",
                            .title = Loc("compute_storage_reserve"),
                            .whole = true,
                            .supporting = Loc("compute_tier_retention"),
                            .end = kit::End::Value(BalanceText(now.storage_kept_nano_usd))});
    }
    if (!now.storage_funded) {
      kit::Row paused{.key = "storage-paused", .title = Loc("compute_tier_paused"), .whole = true};
      paused.end = kit::End::Go();
      paused.press = [this] { OpenPlans(urnet::SidecarComputeSheetNone, "storage"); };
      group.rows.push_back(std::move(paused));
    }
    if (group.rows.empty()) return;
    items.push_back({.key = "reserves-title", .part = kit::SectionTitle{Loc("compute_reserved")}});
    items.push_back({.key = "reserves", .part = std::move(group)});
  }

  // ---- the spending ----

  void AddSpending(Items& items) {
    const Snapshot& now = *shown_;
    const bool isWeek = now.spend_day_count == kWeek;
    kit::Choice window{.chosenKey = now.window};
    // the sdk asks for 30 days, and an older server can still answer with seven
    window.options = {{urnet::SidecarComputeWindowRecent,
                       isWeek ? Loc("compute_window_week") : Loc("compute_window_month")},
                      {urnet::SidecarComputeWindowAll, Loc("compute_window_all")}};
    window.chosen = [this](const std::string& key) { Act([key](const Controller& c) { c.setWindow(key); }); };
    items.push_back({.key = "window", .part = std::move(window)});
    const std::wstring unread{Loc("compute_spend_unread")};
    items.push_back(
        PartReadItem("spend-read", now.spend_read, {.empty = unread, .failed = unread, .unavailable = unread}));
    if (!now.spend_read || now.spend_read->state != urnet::SidecarReadContent) return;
    AddSpent(items);
    const auto list = [&items](const char* kind, const hstring& title, const auto& rows) {
      if (rows.empty()) return false;
      kit::Group group;
      for (const auto& row : rows) group.rows.push_back(SpendRow(kind, row));
      items.push_back({.key = std::string(kind) + "s-title", .part = kit::SectionTitle{title}});
      items.push_back({.key = std::string(kind) + "s", .part = std::move(group)});
      return true;
    };
    if (list("agent", Loc("compute_by_agent"), ValuesOf(now.agents)) && now.agents_recent_only) {
      items.push_back({.key = "agents-note",
                       .part = kit::Note{isWeek ? Loc("compute_by_agent_week") : Loc("compute_by_agent_month")}});
    }
    list("model", Loc("compute_by_model"), ValuesOf(now.models));
  }

  void AddSpent(Items& items) {
    const Snapshot& now = *shown_;
    const bool isRecent = now.window != urnet::SidecarComputeWindowAll;
    const auto& days = ValuesOf(now.days);
    hstring span;
    if (isRecent && !days.empty()) {
      span = Say("compute_window_days", InSentence(bot::ModelDayText(days.front().day)),
                 InSentence(bot::ModelDayText(days.back().day)));
    } else if (!isRecent) {
      span = now.first_charge_day.empty() ? Loc("compute_no_charges")
                                          : Say("compute_since", InSentence(bot::ModelDayText(now.first_charge_day)));
    }
    kit::Row spent{.key = "spent", .title = Say("compute_spent", BalanceIn(now.spend_nano_usd)), .whole = true};
    spent.supporting = FactsLine({RefundedWords(now.spend_refunded_nano_usd), span});
    items.push_back({.key = "spent", .part = kit::Group{{std::move(spent)}}});
    if (isRecent && !days.empty()) items.push_back(SpendChart("chart", days));
    if (isRecent && now.saved_nano_usd != 0) {
      items.push_back({.key = "saved",
                       .part = kit::Facts{{{Loc("compute_local_wait_saving"), BalanceText(now.saved_nano_usd)}}}});
    }
    kit::Group services;
    for (const auto& service : ValuesOf(now.services)) {
      hstring count;
      if (service.service == urnet::SidecarComputeServiceInference) {
        count = SayCount("compute_inference_models", service.model_count, service.model_count);
      } else if (service.service == urnet::SidecarComputeServiceSearch) {
        count = SayCount("compute_searches", service.search_count, service.search_count);
      }
      services.rows.push_back({.key = "service-" + service.service,
                               .title = ServiceWords(service.service),
                               .supporting = FactsLine({count, RefundedWords(service.refunded_nano_usd)}),
                               .end = kit::End::Value(BalanceText(service.amount_nano_usd))});
    }
    if (!services.rows.empty()) items.push_back({.key = "services", .part = std::move(services)});
  }

  void DrawLists() {
    if (open_->load() == OpenList::Activity) DrawActivity();
    if (open_->load() == OpenList::Credits) DrawCredits();
  }

  // Every charge, the newest first, by its day.
  void DrawActivity() {
    OpenInner("activity", Loc("activity"), [this] { ShowList(OpenList::None); }, charges_.root());
    const std::wstring unread{Loc("compute_activity_unread")};
    charges_.ShowHead({PartReadItem(
        "activity-read", shown_ ? shown_->activity_read : std::nullopt,
        {.empty = std::wstring(Loc("compute_no_charges")), .failed = unread, .unavailable = unread})});
  }

  // Every credit that was ever added, the newest first, with what became of it.
  void DrawCredits() {
    OpenInner("credits", Loc("compute_credits"), [this] { ShowList(OpenList::None); }, credits_.root());
    const std::wstring unread{Loc("compute_credits_unread")};
    credits_.ShowHead({PartReadItem("credits-read", shown_ ? shown_->credit_read : std::nullopt,
                                    {.empty = std::wstring(Loc("compute_credits_none")),
                                     .failed = unread,
                                     .unavailable = unread,
                                     .notAllowed = std::wstring(Loc("compute_credits_not_allowed"))})});
  }

  // ---- the web search's terms ----

  // Whole, for who may accept them, and Accept after their last word while they aren't.
  void AddTerms(Items& items) {
    const Snapshot& now = *shown_;
    if (now.terms_version.empty() || !now.terms_may_accept) return;
    items.push_back({.key = "terms-title", .part = kit::SectionTitle{Loc("compute_search_title")}});
    std::vector<hstring> paragraphs;
    for (const std::string& paragraph : LinesOf(now.terms_text)) paragraphs.push_back(winrt::to_hstring(paragraph));
    items.push_back(TextCard("terms", std::move(paragraphs)));
    hstring state;
    if (!now.search_current) {
      state = now.search_accepted ? Loc("compute_search_changed") : Loc("compute_search_not_accepted");
    } else if (0 < now.terms_accepted_millis) {
      state = Say("compute_search_accepted", InSentence(DayText(now.terms_accepted_millis)));
    }
    if (!state.empty()) items.push_back({.key = "terms-state", .part = kit::Note{state}});
    if (now.accept_state == urnet::SidecarComputeActionFailed) {
      AddSaid(items, "terms-failed",
              now.accept_error_id == urnet::SidecarComputeErrorTermsChanged ? Loc("compute_search_terms_changed")
                                                                            : Loc("compute_search_accept_failed"),
              kit::Tone::Danger);
    }
    if (now.search_current) return;
    kit::Action accept{.label = Loc("compute_search_accept"),
                       .run =
                           [this, version = now.terms_version] {
                             Act([version](const Controller& c) { c.acceptTerms(version); });
                           },
                       .busy = now.accept_state == urnet::SidecarComputeActionSending};
    items.push_back({.key = "terms-accept", .part = kit::Actions{{std::move(accept)}}});
  }

  static std::vector<std::string> LinesOf(const std::string& text) {
    std::vector<std::string> lines;
    for (size_t at = 0; at < text.size();) {
      const size_t end = std::min(text.find('\n', at), text.size());
      if (at < end) lines.push_back(text.substr(at, end - at));
      at = end + 1;
    }
    return lines;
  }

  // ---- a code ----

  void DrawRedeem() { redeem_.Show(root(), context(), redeeming_ ? "redeem" : ""); }

  void EndRedeem() {
    redeeming_ = false;
    code_.clear();
    Act([](const Controller& c) { c.clearNotices(); });
  }

  SheetParts RedeemSheet() {
    SheetParts sheet{.title = Loc("compute_redeem_code")};
    const std::string state = shown_ ? shown_->redeem_state : std::string();
    if (state == urnet::SidecarComputeActionDone) {
      // the balance and the day it lapses, which every credit has
      AddSaid(sheet.items, "redeemed",
              Say("compute_redeemed", BalanceIn(shown_->redeemed_nano_usd),
                  InSentence(DayText(shown_->redeemed_expire_millis))),
              kit::Tone::Good);
      sheet.leave = Loc("done");
      return sheet;
    }
    const bool isSending = state == urnet::SidecarComputeActionSending;
    const bool isFailed = state == urnet::SidecarComputeActionFailed;
    const bool hasCode = code_.find_first_not_of(" \t") != std::string::npos;
    const auto redeem = [this] { Act([code = code_](const Controller& c) { c.redeem(code); }); };
    kit::Field code{.label = Loc("compute_redeem_field"), .enabled = !isSending};
    if (isFailed) {
      code.line = RedeemErrorWords(shown_->redeem_error_id);
      code.tone = kit::Tone::Danger;
    }
    code.edited = [this](std::string text) {
      code_ = std::move(text);
      DrawRedeem();
    };
    if (hasCode && !isSending) code.entered = redeem;
    sheet.items.push_back({.key = "code", .part = std::move(code)});
    sheet.action = {.label = Loc("redeem"), .run = redeem, .enabled = hasCode, .busy = isSending};
    return sheet;
  }

  // ---- a refund ----

  void AskRefund(const std::string& key, const std::string& by) {
    if (IsStoreRefund(by)) {
      ShowStore(by);
      return;
    }
    // the same one may be asked again right after it was closed
    refund_.Show(root(), context(), {});
    Act([key](const Controller& c) { c.openRefund(key); });
  }

  // Open for as long as the controller has a question, and drawn from that alone.
  void DrawRefund() {
    const bool isOpen = shown_ && shown_->refund && shown_->refund->open;
    refund_.Show(root(), context(), isOpen ? "refund-" + shown_->refund->key : std::string());
  }

  // One that was sent goes on.
  void EndRefund() {
    Act([](const Controller& c) { c.closeRefund(); });
  }

  SheetParts RefundSheet() {
    const RefundLook look = RefundLookOf(*shown_->refund);
    SheetParts sheet{.title = Loc("compute_refund_title")};
    AddSaid(sheet.items, "refund-said", RefundSaidWords(look), RefundTone(look.said));
    const auto say = [&sheet](const char* key, const hstring& words) {
      sheet.items.push_back({.key = key, .part = kit::Words{words}});
    };
    if (look.asks) say("refund-card", Say("compute_refund_card", BalanceIn(look.amountNanoUsd)));
    if (look.saysStays) say("refund-stays", Say("compute_refund_stays", BalanceIn(look.staysNanoUsd)));
    if (look.saysAfter) say("refund-after", Say("compute_refund_after", BalanceIn(look.afterNanoUsd)));
    if (look.act != RefundLook::Act::None) {
      sheet.action = {.label = look.act == RefundLook::Act::Again
                                   ? Loc("try_again")
                                   : Say("compute_refund_act", BalanceIn(look.amountNanoUsd)),
                      .run =
                          [this, revision = look.revision] {
                            Act([revision](const Controller& c) { c.sendRefund(revision); });
                          },
                      .busy = look.busy};
    }
    if (look.finished) sheet.leave = Loc("done");
    return sheet;
  }

  // The store that sold it decides about it and pays it, also where another device bought it.
  static SheetParts StoreSheet(const std::string& by) {
    const bool isApple = by == urnet::SidecarComputeRefundByAppStore;
    SheetParts sheet{.title = Loc("compute_refund")};
    const hstring words = isApple ? Loc("compute_refund_app_store") : Loc("compute_refund_google_play");
    sheet.items.push_back({.key = "store", .part = kit::Words{words}});
    const char* page = isApple ? urnet::SidecarComputeRefundAppStoreUrl : urnet::SidecarComputeRefundGooglePlayUrl;
    sheet.action = {.label = isApple ? Loc("compute_refund_app_store_open") : Loc("compute_refund_google_play_open"),
                    .run = [page] { OpenLink(page); }};
    sheet.leave = Loc("close");
    return sheet;
  }

  // the controller is told of it each time the page is back in sight, off this thread
  const std::shared_ptr<std::atomic<OpenList>> open_ = std::make_shared<std::atomic<OpenList>>(OpenList::None);
  std::optional<Snapshot> shown_;
  std::optional<urnet::SidecarStoragePlanEnd> planEnd_;
  RowList<Charge> charges_;
  RowList<Credit> credits_;
  ControllerHolder<urnet::SidecarModelProvidersViewController, urnet::SidecarModelProvidersSnapshot>* providerHolder_ =
      nullptr;
  bool redeeming_ = false;
  std::string code_;
  // the bar's drawing, as long as its item stands
  std::unique_ptr<ComputeParts> parts_;
  Plans::Listening listening_;
  ComputeBalance::Listening listeningBar_;
  // last, so they close while what they draw still stands
  bot::ProviderCards providers_;
  bot::OneSheet redeem_;
  bot::OneSheet refund_;
  bot::OneSheet store_;
  PaygoPage paygo_;
  PlanChangePage change_;
  // its page stands over this one
  bool paygoShown_ = false;
  bool changeShown_ = false;
};

// ---- previews ------------------------------------------------------------------

Snapshot Sample() {
  Snapshot now;
  now.version = 1;
  now.read = now.spend_read = now.plan_read = now.agent_read = now.activity_read = now.terms_read =
      SampleRead(urnet::SidecarReadContent);
  now.state = "active";
  now.balance_nano_usd = 12'400'000'000;
  now.available_nano_usd = 7'650'000'000;
  now.held_nano_usd = 420'000'000;
  now.promo_nano_usd = 2'000'000'000;
  now.credit_expire_millis = 1'797'300'000'000;
  now.update_millis = 1'766'000'000'000;
  now.plan = "mini";
  now.plan_name = "Compute Mini";
  now.plan_credits = 5;
  now.plan_market = "stripe";
  now.plan_renew_millis = 1'768'400'000'000;
  now.paygo_state = "on";
  now.paygo_block_nano_usd = 5'000'000'000;
  now.paygo_added_nano_usd = 35'000'000'000;
  now.paygo_cap_nano_usd = 200'000'000'000;
  now.pay_act = urnet::SidecarComputePayCredits;
  urnet::SidecarComputeReserveRow reserve;
  reserve.enclave_id = "e1";
  reserve.revision = "1";
  reserve.name = "mail-indexer";
  reserve.end_millis = 1'768'400'000'000;
  reserve.amount_nano_usd = 5'760'000'000;
  reserve.left_nano_usd = 4'320'000'000;
  reserve.renew = reserve.can_change = true;
  now.reserves = {reserve};
  now.storage_kept_nano_usd = 4'930'000'000;
  now.storage_byte_count = 100'000'000'000;
  now.storage_funded = true;
  now.window = urnet::SidecarComputeWindowRecent;
  now.spend_day_count = 30;
  now.spend_nano_usd = 6'180'000'000;
  now.spend_refunded_nano_usd = 250'000'000;
  now.saved_nano_usd = 1'120'000'000;
  now.days.emplace();
  for (int day = 1; day <= 30; ++day) {
    urnet::SidecarComputeSpendDay spent;
    spent.day = std::string("2026-11-") + (day < 10 ? "0" : "") + std::to_string(day);
    spent.amount_nano_usd = day % 6 == 0 ? 0 : (day * 37 % 100) * 4'500'000LL;
    now.days->push_back(spent);
  }
  const auto service = [&now](const char* name, int64_t amount, int64_t models, int64_t searches) {
    urnet::SidecarComputeServiceRow row;
    row.service = name;
    row.amount_nano_usd = amount;
    row.model_count = models;
    row.search_count = searches;
    now.services->push_back(row);
  };
  now.services.emplace();
  service(urnet::SidecarComputeServiceEnclaves, 2'880'000'000, 0, 0);
  service(urnet::SidecarComputeServiceInference, 3'120'000'000, 2, 0);
  service(urnet::SidecarComputeServiceSearch, 180'000'000, 0, 36);
  const auto spent = [](const char* id, const char* name, int64_t amount, int64_t cached, int64_t written) {
    urnet::SidecarComputeSpendRow row;
    row.key = id;
    row.name = name;
    row.amount_nano_usd = amount;
    row.cached_basis_points = cached;
    row.cache_write_tokens = written;
    return row;
  };
  now.agents = {spent("a1", "release-notes", 1'900'000'000, -1, 0), spent("a2", "build-helper", 1'220'000'000, -1, 0)};
  now.models = {spent("m1", "GLM 5.2", 2'210'000'000, 8'125, 41'200), spent("m2", "DeepSeek V4", 910'000'000, 0, 0)};
  now.terms_version = "2";
  now.terms_text =
      "When an agent searches the web, the search provider receives the words of the search and the time.\n"
      "It keeps them for up to 30 days, and may use them to prevent abuse.\n"
      "It doesn't receive your name, your network's name or your conversations.";
  now.terms_may_accept = true;
  now.search_accepted = now.search_current = true;
  now.terms_accepted_version = 2;
  now.terms_accepted_millis = 1'764'000'000'000;
  return now;
}

// Credit that ran low, files that will go, and terms nobody accepted yet.
Snapshot SampleLow() {
  Snapshot now = Sample();
  now.state = "grace";
  now.balance_nano_usd = now.available_nano_usd = 0;
  now.promo_nano_usd = now.held_nano_usd = 0;
  now.at_risk_enclave_count = 2;
  now.storage_days_left = 12;
  now.storage_delete_millis = 1'767'000'000'000;
  now.storage_funded = false;
  now.reserves->front().need_nano_usd = 1'440'000'000;
  now.search_accepted = now.search_current = false;
  now.window = urnet::SidecarComputeWindowAll;
  now.first_charge_day = "2026-10-02";
  return now;
}

// The network could not be reached: what is sold stays.
Snapshot SampleUnread() {
  Snapshot now;
  now.version = 1;
  now.read = now.spend_read = SampleRead(urnet::SidecarReadFailed, "none", true);
  now.window = urnet::SidecarComputeWindowRecent;
  now.pay_act = urnet::SidecarComputePayPlans;
  return now;
}

Charge SampleCharge(const char* id, const char* day, int64_t startMillis, const char* service, int64_t amount) {
  Charge charge;
  charge.key = id;
  charge.version = 1;
  charge.day = day;
  charge.start_millis = startMillis;
  charge.service = service;
  charge.amount_nano_usd = amount;
  return charge;
}

Snapshot SampleActivity() {
  Snapshot now = Sample();
  Charge call = SampleCharge("c1", "2026-12-17", 1'766'000'000'000, urnet::SidecarComputeServiceInference, 4'200'000);
  call.model_name = "GLM 5.2";
  call.agent_name = "release-notes";
  call.member_name = "Dana";
  call.provider_name = "Northwind";
  Charge over =
      SampleCharge("c2", "2026-12-17", 1'765'996'000'000, urnet::SidecarComputeServiceInference, 2'000'000'000);
  over.model_name = "DeepSeek R2";
  over.agent_name = "build-helper";
  over.provider_name = "Contoso";
  over.overrun_nano_usd = 1'950'000'000;
  over.asked_model = "DeepSeek V4 Flash";
  Charge enclave =
      SampleCharge("c3", "2026-12-16", 1'765'880'000'000, urnet::SidecarComputeServiceEnclaves, 120'000'000);
  enclave.enclave_name = "mail-indexer";
  const Charge search =
      SampleCharge("c4", "2026-12-16", 1'765'870'000'000, urnet::SidecarComputeServiceSearch, 5'000'000);
  const Charge refund =
      SampleCharge("c5", "2026-12-15", 1'765'790'000'000, urnet::SidecarComputeServiceAdjustments, -250'000'000);
  SampleRows(now.charge_list, now.charge_rows,
             urnet::SidecarComputeChargeRowList{call, over, enclave, search, refund});
  return now;
}

Credit SampleCredit(const char* id, const char* day, const char* kind, const char* state, int64_t amount,
                    int64_t left = 0) {
  Credit credit;
  credit.key = id;
  credit.version = 1;
  credit.day = day;
  credit.kind = kind;
  credit.state = state;
  credit.amount_nano_usd = amount;
  credit.left_nano_usd = left;
  return credit;
}

// Each kind of credit and each state it can be in.
Snapshot SampleCredits() {
  Snapshot now = Sample();
  now.credit_read = SampleRead(urnet::SidecarReadContent);
  // the three who give one back: the card it was paid with, and the two stores
  Credit bought = SampleCredit("k8", "2026-12-15", urnet::SidecarComputeCreditBought, urnet::SidecarComputeCreditOpen,
                               25'000'000'000, 18'400'000'000);
  bought.refund_by = urnet::SidecarComputeRefundByCard;
  bought.refundable_nano_usd = 17'900'000'000;
  bought.refund_until_millis = 1'768'400'000'000;
  Credit apple = SampleCredit("k9", "2026-12-15", urnet::SidecarComputeCreditBought, urnet::SidecarComputeCreditOpen,
                              15'000'000'000, 15'000'000'000);
  apple.refund_by = urnet::SidecarComputeRefundByAppStore;
  Credit google = SampleCredit("k10", "2026-12-15", urnet::SidecarComputeCreditBought, urnet::SidecarComputeCreditOpen,
                               15'000'000'000, 6'200'000'000);
  google.refund_by = urnet::SidecarComputeRefundByGooglePlay;
  const Credit plan = SampleCredit("k1", "2026-12-14", urnet::SidecarComputeCreditPlan,
                                   urnet::SidecarComputeCreditOpen, 5'000'000'000, 3'100'000'000);
  Credit code = SampleCredit("k2", "2026-12-14", urnet::SidecarComputeCreditPromotion, urnet::SidecarComputeCreditOpen,
                             2'000'000'000, 2'000'000'000);
  code.expire_millis = 1'797'300'000'000;
  const Credit added = SampleCredit("k3", "2026-12-02", urnet::SidecarComputeCreditPaygo,
                                    urnet::SidecarComputeCreditUsed, 5'000'000'000);
  Credit refunded = SampleCredit("k4", "2026-11-28", urnet::SidecarComputeCreditBought,
                                 urnet::SidecarComputeCreditRefunded, 15'000'000'000, 1'500'000'000);
  refunded.refunded_nano_usd = 10'000'000'000;
  Credit expired = SampleCredit("k5", "2026-11-14", urnet::SidecarComputeCreditPromotion,
                                urnet::SidecarComputeCreditExpired, 1'000'000'000);
  expired.expired_nano_usd = 400'000'000;
  const Credit reversed = SampleCredit("k6", "2026-11-09", urnet::SidecarComputeCreditBought,
                                       urnet::SidecarComputeCreditReversed, 15'000'000'000);
  const Credit adjusted = SampleCredit("k7", "2026-11-02", urnet::SidecarComputeCreditAdjustment,
                                       urnet::SidecarComputeCreditUsed, 250'000'000);
  Credit extended = SampleCredit("k11", "2026-11-20", urnet::SidecarComputeCreditExtended, "", 0);
  extended.extended_days = 3;
  SampleRows(now.credit_list, now.credit_rows,
             urnet::SidecarComputeCreditRowList{bought, apple, google, plan, code, added, refunded, extended, expired,
                                                reversed, adjusted});
  return now;
}

// The question whether to give the first of them back, and each thing that comes of it.
Snapshot SampleRefund(const char* state = urnet::SidecarComputeActionNone, const char* errorId = "",
                      bool canSend = true) {
  Snapshot now = SampleCredits();
  urnet::SidecarComputeRefund refund;
  refund.open = true;
  refund.key = "k8";
  refund.state = state;
  refund.error_id = errorId;
  if (canSend) {
    refund.revision = "r1";
    refund.amount_nano_usd = 17'900'000'000;
    refund.stays_nano_usd = 500'000'000;
    refund.until_millis = 1'768'400'000'000;
    refund.after_nano_usd = 0;
    refund.after_known = true;
  }
  now.refund = refund;
  return now;
}

// Made: what went back, and nothing left to send.
Snapshot SampleRefunded() {
  Snapshot now = SampleRefund(urnet::SidecarComputeActionDone, "", false);
  now.refund->amount_nano_usd = 17'900'000'000;
  return now;
}

Snapshot SampleCreditsRead(const char* state, bool canRetry = false) {
  Snapshot now = Sample();
  now.credit_read = SampleRead(state, "none", canRetry);
  return now;
}

// With no sidecar there is no spending by agent or model.
Snapshot SampleAlone() {
  Snapshot now = Sample();
  now.agent_read = SampleRead(urnet::SidecarReadUnavailable);
  now.agents.reset();
  now.models.reset();
  return now;
}

// The bar that leads here, in each state, on the app's own Account page.
urnet::SidecarComputeBarSnapshot SampleBar() {
  urnet::SidecarComputeBarSnapshot now;
  now.version = 1;
  now.shown = true;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.state = "active";
  now.period = urnet::SidecarComputeBarPeriodPlan;
  now.period_start_day = "2026-12-14";
  now.used_nano_usd = 3'100'000'000;
  now.set_aside_nano_usd = 4'320'000'000;
  now.available_nano_usd = 12'400'000'000;
  now.total_nano_usd = 19'820'000'000;
  now.used_points = 1'564;
  now.set_aside_points = 2'180;
  now.available_points = 6'256;
  return now;
}

constexpr int64_t kGb = 1'000'000'000;

// The same with storage in the plan, which leaves the rest of the bar to the money.
urnet::SidecarComputeBarSnapshot SampleBarStorage(int64_t usedByteCount, int64_t usedPoints) {
  urnet::SidecarComputeBarSnapshot now = SampleBar();
  now.storage_shown = true;
  now.storage_used_byte_count = usedByteCount;
  now.storage_included_byte_count = 10 * kGb;
  now.storage_used_points = usedPoints;
  now.storage_left_points = 1'200 - usedPoints;
  now.used_points = 1'376;
  now.set_aside_points = 1'918;
  now.available_points = 5'506;
  return now;
}

urnet::SidecarComputeBarSnapshot SampleBarRead(const char* state, bool canRetry = false) {
  urnet::SidecarComputeBarSnapshot now;
  now.version = 1;
  now.shown = true;
  now.read = SampleRead(state, "none", canRetry);
  return now;
}

void AddBarPreviews(Areas& areas) {
  const auto add = [&areas](const char* name, urnet::SidecarComputeBarSnapshot bar) {
    areas.AddPreview(name, {.section = Section::Account, .open = "account", .bar = std::move(bar)});
  };
  add("account.bar", SampleBar());
  add("account.bar-loading", SampleBarRead(urnet::SidecarReadLoading));
  add("account.bar-empty", SampleBarRead(urnet::SidecarReadEmpty));
  add("account.bar-failed", SampleBarRead(urnet::SidecarReadFailed, true));
  urnet::SidecarComputeBarSnapshot below = SampleBar();
  below.state = "grace";
  below.available_nano_usd = -1'200'000'000;
  below.total_nano_usd = below.used_nano_usd = 20'000'000'000;
  below.set_aside_nano_usd = 0;
  below.used_points = 10'000;
  below.set_aside_points = below.available_points = 0;
  add("account.bar-below", below);
  // the most that a part or the amount can be
  urnet::SidecarComputeBarSnapshot large = SampleBar();
  large.used_nano_usd = 98'765'432'100'000'000;
  large.set_aside_nano_usd = 1'000'000'000;
  large.available_nano_usd = 123'456'789'000'000'000;
  large.total_nano_usd = large.used_nano_usd + large.set_aside_nano_usd + large.available_nano_usd;
  large.used_points = 4'378;
  large.set_aside_points = 150;
  large.available_points = 5'472;
  add("account.bar-large", large);
  urnet::SidecarComputeBarSnapshot none = SampleBar();
  none.shown = false;
  add("account.bar-none", none);
  add("account.bar-storage", SampleBarStorage(3'200'000'000, 384));
  add("account.bar-storage-unused", SampleBarStorage(0, 0));
  add("account.bar-storage-full", SampleBarStorage(10 * kGb, 1'200));
  add("account.bar-storage-above", SampleBarStorage(12'500'000'000, 1'200));
  // nothing but the storage: it is the whole bar, beside $0.00
  urnet::SidecarComputeBarSnapshot alone = SampleBarStorage(3'200'000'000, 3'200);
  alone.storage_left_points = 6'800;
  alone.used_nano_usd = alone.set_aside_nano_usd = alone.available_nano_usd = alone.total_nano_usd = 0;
  alone.used_points = alone.set_aside_points = alone.available_points = 0;
  add("account.bar-storage-alone", alone);
  // the longest words: a large Team's pool beside the largest amounts
  urnet::SidecarComputeBarSnapshot pool = large;
  pool.storage_shown = true;
  pool.storage_used_byte_count = 1'234 * kGb;
  pool.storage_included_byte_count = 2'500 * kGb;
  pool.storage_used_points = 2'468;
  pool.storage_left_points = 2'532;
  pool.used_points = 2'189;
  pool.set_aside_points = 150;
  pool.available_points = 2'661;
  add("account.bar-storage-pool", pool);
}

// Pay as you go in this build, once it may be changed from the app: with all it can do.
urnet::SidecarComputePaygo SamplePaygo(const char* state = urnet::SidecarComputePaygoOn) {
  const std::string now = state;
  urnet::SidecarComputePaygo paygo;
  paygo.shows_off = paygo.open = true;
  paygo.read = SampleRead(urnet::SidecarReadContent);
  paygo.state = now;
  paygo.block_nano_usd = 5'000'000'000;
  paygo.added_nano_usd = now == urnet::SidecarComputePaygoOff ? 0 : 35'000'000'000;
  paygo.threshold_nano_usd = 2'500'000'000;
  paygo.bill_at_nano_usd = 50'000'000'000;
  paygo.cap_nano_usd = 200'000'000'000;
  paygo.can_turn_on = now != urnet::SidecarComputePaygoSuspended;
  paygo.can_turn_off = now != urnet::SidecarComputePaygoOff;
  paygo.can_open_billing = true;
  paygo.ask.emplace();
  return paygo;
}

// The same with what a build or a member can't do taken away.
urnet::SidecarComputePaygo SamplePaygoFixed(const char* webId, const char* reasonId, bool opensBilling) {
  urnet::SidecarComputePaygo paygo = SamplePaygo();
  paygo.can_turn_on = paygo.can_turn_off = false;
  paygo.web_id = webId;
  paygo.reason_id = reasonId;
  paygo.can_open_billing = opensBilling;
  return paygo;
}

urnet::SidecarComputePaygo SamplePaygoAsk(const char* kind, const char* state = urnet::SidecarComputeActionNone,
                                          const char* errorId = "") {
  const bool isOn = std::string(kind) == urnet::SidecarComputePaygoOn;
  urnet::SidecarComputePaygo paygo =
      SamplePaygo(isOn ? urnet::SidecarComputePaygoOff : urnet::SidecarComputePaygoOn);
  paygo.ask->kind = kind;
  paygo.ask->state = state;
  paygo.ask->error_id = errorId;
  paygo.ask->revision = "r1";
  if (isOn) {
    paygo.ask->threshold_text = "2.5";
    paygo.ask->bill_at_text = "50";
    paygo.ask->cap_text = "200";
  }
  return paygo;
}

template <class Then>
Areas::Preview PreviewOf(Snapshot sample, Then then,
                         std::optional<urnet::SidecarComputeBarSnapshot> bar = std::nullopt) {
  return {.section = Section::Account,
          .detail =
              [sample = std::move(sample), then](const ScreenContext& context) {
                auto screen = std::make_shared<BalanceScreen>(context);
                screen->ShowSample(sample);
                then(*screen);
                return screen;
              },
          .bar = std::move(bar)};
}

// T7 with a change of the monthly plan as the plans' controller has it.
void AddChangePreviews(Areas& areas) {
  const auto add = [&areas](const char* name, Plans::Snapshot plans, bool open = true) {
    plans.change->open = open;
    Areas::Preview preview = PreviewOf(Sample(), [](BalanceScreen&) {});
    preview.plans = std::move(plans);
    areas.AddPreview(name, std::move(preview));
  };
  const char* renews = urnet::SidecarComputeChangeRenews;
  const char* waits = urnet::SidecarComputeChangeWaits;
  add("account.balance-change", SamplePlanChange(renews), false);
  add("account.plan-change", SamplePlanChange(renews));
  add("account.plan-change-waits", SamplePlanChange(waits));
  add("account.plan-change-ends", SamplePlanChange(urnet::SidecarComputeChangeEnds));
  Plans::Snapshot store = SamplePlanChange(renews);
  store.change->where_id = urnet::SidecarComputeChangeInAppStore;
  store.change->account_sign_in_first = true;
  add("account.plan-change-store", std::move(store));
  add("account.plan-change-ask", SamplePlanChange(renews, urnet::SidecarComputeChangeLineChange));
  add("account.plan-change-keep", SamplePlanChange(waits, urnet::SidecarComputeChangeLineKeep));
  add("account.plan-change-failed",
      SamplePlanChange(renews, urnet::SidecarComputeChangeLineChange, urnet::SidecarComputeActionFailed,
                       urnet::SidecarComputeErrorPlanPayer));
  add("account.plan-change-unknown",
      SamplePlanChange(renews, urnet::SidecarComputeChangeLineChange, urnet::SidecarComputeActionUnknown,
                       urnet::SidecarComputeErrorUnanswered));
  add("account.plan-change-done",
      SamplePlanChange(renews, urnet::SidecarComputeChangeLineChanged, urnet::SidecarComputeActionDone));
}

// T7 with pay as you go as the plans' controller has it.
void AddPaygoPreviews(Areas& areas) {
  const auto add = [&areas](const char* name, const urnet::SidecarComputePaygo& paygo) {
    Snapshot sample = Sample();
    sample.paygo_state = paygo.state;
    sample.paygo_added_nano_usd = paygo.added_nano_usd;
    Areas::Preview preview = PreviewOf(std::move(sample), [](BalanceScreen&) {});
    urnet::SidecarComputePlansSnapshot plans;
    plans.version = 1;
    plans.paygo = paygo;
    preview.plans = std::move(plans);
    areas.AddPreview(name, std::move(preview));
  };
  const auto row = [&add](const char* name, const char* state) {
    urnet::SidecarComputePaygo paygo = SamplePaygo(state);
    paygo.open = false;
    add(name, paygo);
  };
  row("account.balance-paygo-off", urnet::SidecarComputePaygoOff);
  row("account.balance-paygo-suspended", urnet::SidecarComputePaygoSuspended);
  add("account.paygo", SamplePaygo());
  add("account.paygo-off", SamplePaygo(urnet::SidecarComputePaygoOff));
  add("account.paygo-suspended", SamplePaygo(urnet::SidecarComputePaygoSuspended));
  urnet::SidecarComputePaygo account = SamplePaygo();
  account.account_sign_in_first = true;
  add("account.paygo-account-first", account);
  add("account.paygo-web", SamplePaygoFixed(urnet::SidecarComputeWebCompute, "", true));
  add("account.paygo-role", SamplePaygoFixed("", urnet::SidecarComputeErrorMayNotBuy, false));
  add("account.paygo-store", SamplePaygoFixed("", "", false));
  urnet::SidecarComputePaygo billing = SamplePaygo();
  billing.page_state = urnet::SidecarComputeActionFailed;
  billing.page_error_id = urnet::SidecarComputeErrorNoCustomer;
  add("account.paygo-billing-none", billing);
  urnet::SidecarComputePaygo unread;
  unread.shows_off = unread.open = true;
  unread.read = SampleRead(urnet::SidecarReadFailed, "none", true);
  unread.ask.emplace();
  add("account.paygo-unread", unread);
  const char* on = urnet::SidecarComputePaygoOn;
  add("account.paygo-form", SamplePaygoAsk(on));
  urnet::SidecarComputePaygo limit = SamplePaygoAsk(on);
  limit.ask->revision.clear();
  limit.ask->limit_id = urnet::SidecarComputePaygoBillAt;
  limit.ask->limit_reason_id = urnet::SidecarComputePaygoLimitFirst;
  limit.ask->limit_nano_usd = 25'000'000'000;
  add("account.paygo-form-limit", limit);
  add("account.paygo-form-sending", SamplePaygoAsk(on, urnet::SidecarComputeActionSending));
  add("account.paygo-form-opened", SamplePaygoAsk(on, urnet::SidecarComputeActionOpened));
  add("account.paygo-form-failed",
      SamplePaygoAsk(on, urnet::SidecarComputeActionFailed, urnet::SidecarComputeErrorOffline));
  const char* off = urnet::SidecarComputePaygoOff;
  add("account.paygo-stop", SamplePaygoAsk(off));
  add("account.paygo-stop-unknown",
      SamplePaygoAsk(off, urnet::SidecarComputeActionUnknown, urnet::SidecarComputeErrorUnanswered));
}

}  // namespace

std::shared_ptr<Screen> MakeBalance(const ScreenContext& context) {
  auto screen = std::make_shared<BalanceScreen>(context);
  screen->OpenController();
  return screen;
}

void AddBalance(Areas& areas) {
  areas.AddScreen("T7", MakeBalance);
  AddBarPreviews(areas);
  AddPaygoPreviews(areas);
  AddChangePreviews(areas);
  const auto nothing = [](BalanceScreen&) {};
  areas.AddPreview("account.balance", PreviewOf(Sample(), nothing, SampleBar()));
  areas.AddPreview("account.balance-storage",
                   PreviewOf(Sample(), nothing, SampleBarStorage(3'200'000'000, 384)));
  areas.AddPreview("account.balance-low", PreviewOf(SampleLow(), nothing));
  areas.AddPreview("account.balance-plan-end", PreviewOf(SampleLow(), [](BalanceScreen& screen) {
                     screen.ShowPlanEnd(storage::SamplePlanEnd(urnet::SidecarStoragePlanEndKept, 3));
                   }));
  areas.AddPreview("account.balance-unread", PreviewOf(SampleUnread(), nothing));
  areas.AddPreview("account.balance-providers", PreviewOf(Sample(), [](BalanceScreen& screen) {
                     const urnet::SidecarModelProvidersSnapshot providers = bot::SampleProviders();
                     screen.ShowProviders(&providers);
                   }));
  areas.AddPreview("account.balance-activity",
                   PreviewOf(SampleActivity(), [](BalanceScreen& screen) { screen.ShowList(OpenList::Activity); }));
  const auto credits = [](BalanceScreen& screen) { screen.ShowList(OpenList::Credits); };
  areas.AddPreview("account.balance-credits", PreviewOf(SampleCredits(), credits));
  areas.AddPreview("account.balance-credits-none", PreviewOf(SampleCreditsRead(urnet::SidecarReadEmpty), credits));
  areas.AddPreview("account.balance-credits-unread",
                   PreviewOf(SampleCreditsRead(urnet::SidecarReadFailed, true), credits));
  areas.AddPreview("account.balance-credits-not-allowed",
                   PreviewOf(SampleCreditsRead(urnet::SidecarReadNotAllowed), credits));
  const auto refund = [&areas, &credits](const char* name, Snapshot sample) {
    areas.AddPreview(name, PreviewOf(std::move(sample), credits));
  };
  refund("account.balance-refund", SampleRefund());
  refund("account.balance-refund-sending", SampleRefund(urnet::SidecarComputeActionSending));
  refund("account.balance-refund-done", SampleRefunded());
  refund("account.balance-refund-unknown",
         SampleRefund(urnet::SidecarComputeActionUnknown, urnet::SidecarComputeErrorUnanswered));
  refund("account.balance-refund-changed",
         SampleRefund(urnet::SidecarComputeActionFailed, urnet::SidecarComputeErrorOfferChanged));
  refund("account.balance-refund-none",
         SampleRefund(urnet::SidecarComputeActionFailed, urnet::SidecarComputeErrorNotRefundable, false));
  const auto store = [&areas](const char* name, const char* by) {
    areas.AddPreview(name, PreviewOf(SampleCredits(), [by](BalanceScreen& screen) {
                       screen.ShowList(OpenList::Credits);
                       screen.ShowStore(by);
                     }));
  };
  store("account.balance-refund-app-store", urnet::SidecarComputeRefundByAppStore);
  store("account.balance-refund-google-play", urnet::SidecarComputeRefundByGooglePlay);
  areas.AddPreview("account.balance-alone", PreviewOf(SampleAlone(), nothing));
  areas.AddPreview("account.balance-redeem", PreviewOf(Sample(), [](BalanceScreen& screen) { screen.ShowRedeem(); }));
  Snapshot wrong = Sample();
  wrong.redeem_state = urnet::SidecarComputeActionFailed;
  wrong.redeem_error_id = urnet::SidecarComputeRedeemEnded;
  areas.AddPreview("account.balance-redeem-ended",
                   PreviewOf(wrong, [](BalanceScreen& screen) { screen.ShowRedeem(); }));
}

}  // namespace urnw::sidecar::compute
