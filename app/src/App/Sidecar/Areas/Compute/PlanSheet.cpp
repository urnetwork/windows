// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Compute/PlanSheet.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <string_view>
#include <utility>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.System.h>

#include "CryptoPayPresentation.h"  // FormatCountdown
#include "CryptoPayViews.h"         // PaymentMethodName
#include "Log.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Compute/EnclaveBody.h"
#include "Sidecar/Areas/Compute/PayCode.h"
#include "Sidecar/Areas/Compute/PlanWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::compute {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;

using bot::LeftToRight;
using winrt::Microsoft::UI::Dispatching::DispatcherQueue;
using winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer;
using Snapshot = Plans::Snapshot;
using Purchase = urnet::SidecarComputePurchase;
using PlanRow = urnet::SidecarComputePlanRow;

namespace {

constexpr std::chrono::seconds kTryAgainAfter{1};

const PlanRow* PlanOf(const Snapshot& now, const std::string& plan) {
  if (plan.empty()) return nullptr;
  const std::vector<PlanRow>& plans = ValuesOf(now.plans);
  const auto found = std::find_if(plans.begin(), plans.end(), [&](const PlanRow& row) { return row.plan == plan; });
  return found == plans.end() ? nullptr : &*found;
}

// The storage with URnetwork that a plan has without credit. "" for none, and where the
// service doesn't say.
hstring StorageOf(const PlanRow& plan) {
  if (plan.storage_byte_count <= 0) return {};
  const std::wstring size = SizeInSentence(plan.storage_byte_count);
  if (plan.plan == "team") return Say("plan_storage_seat", size);
  // it lies on the person's own devices until they move it
  if (plan.plan == "network_pro") return Say("plan_storage_pro", size);
  return plan.compute ? Say("plan_storage_included", size) : hstring{};
}

hstring WithStorage(const hstring& words, const PlanRow& plan) {
  const hstring storage = StorageOf(plan);
  if (storage.empty()) return words;
  return words.empty() ? storage : words + L"\n" + storage;
}

bool HasStorage(const PlanRow& plan) { return !StorageOf(plan).empty(); }

const Purchase& PurchaseOf(const Snapshot& now) {
  static const Purchase none{};
  return now.purchase ? *now.purchase : none;
}

const urnet::SidecarComputeButton& ButtonOf(const Snapshot& now) {
  static const urnet::SidecarComputeButton none{};
  return now.button ? *now.button : none;
}

std::string ReadOf(const Snapshot& now) {
  return now.read ? now.read->state : std::string(urnet::SidecarReadLoading);
}

// A payment took money, or may have, and did not go through: nothing is sold beside it.
bool IsUnsettled(const Snapshot& now) {
  return ButtonOf(now).act == urnet::SidecarComputeActCheck &&
         PurchaseOf(now).state == urnet::SidecarComputePurchaseFailed;
}

// Whether the plans' read is told as failed. Once money moved, or may have, the payment
// is what is told.
bool ReadFails(const Snapshot& now) {
  const std::string read = ReadOf(now);
  const std::string& moved = PurchaseOf(now).money_moved;
  return read != urnet::SidecarReadLoading && read != urnet::SidecarReadContent &&
         (moved.empty() || moved == urnet::SidecarComputeMoneyNo);
}

// Nothing is left to decide on the sheet.
bool IsSettled(const Snapshot& now) {
  const std::string& state = PurchaseOf(now).state;
  return state == urnet::SidecarComputePurchaseDone || state == urnet::SidecarComputePurchaseCrediting ||
         state == urnet::SidecarComputePurchaseStorePending || now.request_state == urnet::SidecarComputeRequestSent ||
         now.sheet == urnet::SidecarComputeSheetStorage ||
         (now.launch && now.launch->state == urnet::SidecarComputeLaunchStarted);
}

hstring TitleOf(const Snapshot& now) {
  if (now.payment_only) return Loc(0 < PurchaseOf(now).credits ? "compute_add_credit" : "compute_plans_title");
  if (now.sheet == urnet::SidecarComputeSheetCredits) return Loc("compute_add_credit");
  if (now.sheet == urnet::SidecarComputeSheetRequest) return Loc("compute_tier_ask");
  if (now.sheet == urnet::SidecarComputeSheetStorage) return Loc("account_storage");
  if (now.launch) {
    return now.launch->role == "indexer" ? Loc("cloud_kind_indexer_enclave") : Loc("cloud_kind_agents_enclave");
  }
  const PlanRow* plan = now.sheet == urnet::SidecarComputeSheetUpgrade   ? PlanOf(now, now.chosen_plan)
                        : now.sheet == urnet::SidecarComputeSheetRenewal ? PlanOf(now, now.current_plan)
                                                                         : nullptr;
  return plan ? PlanName(*plan) : Loc("compute_plans_title");
}

kit::Item BalanceItem(int64_t nanoUsd) {
  return {.key = "balance",
          .part = kit::Group{{{.key = "balance",
                               .title = Loc("balance"),
                               .end = kit::End::Value(kit::MoneyText(nanoUsd, kit::MoneyForm::Balance))}}}};
}

// What is said of the payment, heard when it changes. What the person decides by is as
// plain as the sheet's own words.
void AddTold(std::vector<kit::Item>& items, const std::string& key, const hstring& text, bool plain) {
  if (!plain) {
    AddSaid(items, key, text, kit::Tone::Neutral);
    return;
  }
  if (text.empty()) return;
  items.push_back({.key = key + "-plain",
                   .part = kit::Custom{.make = [] { return kit::MakeText(L"KitBodyTextStyle"); },
                                       .update = [text](const kit::FrameworkElement& element) {
                                         const auto line = element.as<controls::TextBlock>();
                                         line.TextWrapping(xaml::TextWrapping::Wrap);
                                         if (line.Text() == text) return;
                                         kit::SetText(line, text);
                                         Announce(line);
                                       }}});
}

struct Said {
  hstring money;
  hstring why;
  bool isPlain = false;
};

Said StatusOf(const Snapshot& now) {
  const Purchase& purchase = PurchaseOf(now);
  if (const auto& launch = now.launch) {
    Said said;
    if (launch->state == urnet::SidecarComputeLaunchStarted) {
      said.money = Say("compute_launch_started", InSentence(launch->name));
    }
    if (launch->error_id == urnet::SidecarComputeErrorDeviceLimit && 0 < launch->device_limit) {
      said.why = Say("compute_launch_device_limit", std::wstring{kit::CountText(launch->device_limit)});
    } else if (!launch->error_id.empty()) {
      said.why = ErrorWords(launch->error_id, Loc("compute_launch_failed"));
    }
    return said;
  }
  if (now.request_state == urnet::SidecarComputeRequestSent) return {.money = Loc("compute_request_sent")};
  if (now.request_state == urnet::SidecarComputeRequestFailed) {
    return {.why = ErrorWords(now.request_error_id, Loc("compute_request_failed"))};
  }
  Said said{.isPlain = purchase.page_open};
  if (purchase.state == urnet::SidecarComputePurchaseDone) {
    if (const PlanRow* plan = PlanOf(now, purchase.plan)) {
      said.money = Say("compute_pay_on", InSentence(plan->name));
    } else {
      // only the balance shows that credit came, and another member may have bought it
      said.money = 0 < purchase.credits ? Loc("compute_pay_credit_came") : Loc("payment_received_title");
    }
    // a page that still takes money is told as plainly as what came
    if (purchase.page_open) said.why = Loc("compute_pay_close_page");
    return said;
  }
  PlanSays says = SaysOf(purchase);
  said.money = std::move(says.money);
  if (0 < purchase.limit_credits) {
    said.why = Say("compute_limit_up_to", ExactIn(NanoOfCredits(purchase.limit_credits)));
  } else if (0 < purchase.limit_millis) {
    said.why = Say("compute_limit_from", InSentence(DateTimeText(purchase.limit_millis)));
  } else if (0 < purchase.again_millis) {
    said.why = Say("compute_pay_again_from", InSentence(bot::HourText(purchase.again_millis)));
  } else {
    said.why = std::move(says.why);
  }
  return said;
}

// A wallet, by a link that the sdk checked against the address (CheckCryptoPaymentUri).
void OpenWallet(const std::string& uri) {
  try {
    winrt::Windows::System::Launcher::LaunchUriAsync(winrt::Windows::Foundation::Uri(winrt::to_hstring(uri)));
  } catch (const winrt::hresult_error& e) {
    LogWarn("sidecar: no wallet opened: {}", winrt::to_string(e.message()));
  }
}

std::string UpperOf(std::string text) {
  for (char& letter : text) {
    if ('a' <= letter && letter <= 'z') letter -= 'a' - 'A';
  }
  return text;
}

}  // namespace

void AddOtherRenewals(std::vector<kit::Item>& items, const std::shared_ptr<Plans>& plans) {
  if (!plans->now()) return;
  const Snapshot& now = *plans->now();
  const PlanRow* own = PlanOf(now, now.current_plan);
  const hstring ownName = own ? PlanName(*own) : hstring{};
  kit::Group group;
  if (const auto& other = now.other_plan) {
    if (other->renewal == urnet::SidecarComputeRenewalOn) {
      kit::Row row{.key = "other", .whole = true, .supporting = MarketWords(other->market), .end = kit::End::Go()};
      row.title = Say("compute_other_renews", InSentence(other->name), InSentence(DayText(other->end_millis)));
      row.press = [plans, market = other->market] { plans->ManageRenewal(market); };
      group.rows.push_back(std::move(row));
    } else {
      items.push_back({.key = "other-off",
                       .part = kit::Note{Say("compute_other_off", InSentence(other->name), InSentence(ownName))}});
    }
  }
  for (const auto& renewal : ValuesOf(now.pro_renewals)) {
    kit::Row row{.key = "pro-" + renewal.market, .title = ProRenewalWords(renewal), .whole = true};
    if (own) row.supporting = Say("compute_plan_includes_pro", InSentence(ownName));
    row.end = kit::End::Go();
    row.press = [plans, market = renewal.market] { plans->ManageRenewal(market); };
    group.rows.push_back(std::move(row));
  }
  if (!group.rows.empty()) items.push_back({.key = "renewals", .part = std::move(group)});
}

void AddManageFailed(std::vector<kit::Item>& items, const Snapshot& now) {
  if (now.manage_state != urnet::SidecarComputeActionFailed) return;
  AddSaid(items, "manage-failed", Loc("compute_manage_failed"), kit::Tone::Danger);
}

PlanSheet::PlanSheet(kit::FrameworkElement over, ScreenContext context)
    : over_(std::move(over)), context_(std::move(context)) {
  context_.show = [this, show = context_.show](const controls::ContentDialog& dialog) {
    refused_ = !show(dialog);
    return !refused_;
  };
  const DispatcherQueue queue = DispatcherQueue::GetForCurrentThread();
  retry_ = queue.CreateTimer();
  retry_.Interval(kTryAgainAfter);
  retry_.IsRepeating(false);
  retry_.Tick([this](const auto&, const auto&) { Draw(); });
  clock_ = queue.CreateTimer();
  clock_.Interval(std::chrono::seconds(1));
  clock_.Tick([this](const auto&, const auto&) { ShowTimeLeft(); });
  listening_ = context_.plans->Listen([this] { Draw(); });
}

PlanSheet::~PlanSheet() {
  retry_.Stop();
  clock_.Stop();
}

void PlanSheet::Draw() {
  const Snapshot* now = context_.plans->now();
  const std::string sheet = now && !context_.plans->isAddingSignIn() ? now->sheet : std::string();
  if (sheet != left_) left_.clear();
  const bool needsTiers = !sheet.empty() && now->launch && now->launch->needs_tiers;
  if (needsTiers) slot_.Close();
  // who can read what runs there comes once before the first machine
  const bool explains = tiers_.Show(
      over_, context_, needsTiers, [this] { Act([](const Plans::Controller& c) { c.cancelStart(); }); },
      [this] { Draw(); });
  if (explains) return;
  if (sheet.empty() || sheet == left_) {
    slot_.Close();
    clock_.Stop();
    timeLeft_ = nullptr;
    compares_ = false;
    return;
  }
  slot_.Show(over_, context_, Parts(*now), [this, sheet] {
    if (std::exchange(refused_, false)) {
      retry_.Start();
      return;
    }
    left_ = sheet;
    Act([](const Plans::Controller& c) { c.dismiss(); });
  });
}

void PlanSheet::Leave(std::function<void()> then) {
  if (const Snapshot* now = context_.plans->now()) left_ = now->sheet;
  slot_.Close(std::move(then));
  Act([](const Plans::Controller& c) { c.dismiss(); });
}

// ---- what scrolls ------------------------------------------------------------------

SheetParts PlanSheet::Parts(const Snapshot& now) {
  SheetParts sheet{.title = TitleOf(now)};
  AddBody(sheet.items, now);
  AddFoot(sheet, now);
  return sheet;
}

void PlanSheet::AddBody(Items& items, const Snapshot& now) {
  const Purchase& purchase = PurchaseOf(now);
  const bool isDone = purchase.state == urnet::SidecarComputePurchaseDone;
  if (!now.invoice || now.invoice->expired) clock_.Stop();
  if (now.payment_only) {
    AddPayment(items, now);
    if (isDone) AddOtherRenewals(items, context_.plans);
    AddManageFailed(items, now);
    return;
  }
  // it can still be paid, and that counts
  if (now.page_left) AddSaid(items, "page-left", Loc("compute_pay_left_page"), kit::Tone::Neutral);
  if (0 < now.storage_byte_count) {
    items.push_back({.key = "storage",
                     .part = kit::Facts{{{Loc("account_storage"), SizeText(now.storage_byte_count)},
                                         {Loc("compute_plan_month"),
                                          kit::MoneyText(now.storage_month_nano_usd, kit::MoneyForm::Balance)},
                                         {Loc("compute_plan_kept"),
                                          kit::MoneyText(now.storage_retention_nano_usd, kit::MoneyForm::Balance)}}}});
    items.push_back({.key = "storage-kept", .part = kit::Note{Loc("compute_tier_retention")}});
  }
  if (now.launch) {
    AddEnclave(items, now,
               {.act = [this](auto act) { Act(std::move(act)); },
                .openCloud =
                    [this, role = now.launch->role] {
                      const std::string purpose = role == "indexer" ? role : urnet::SidecarCloudForAgents;
                      Leave([open = context_.open, purpose] { open({"CL1", purpose}); });
                    },
                .why = context_.plans->enclaveWhy()});
  } else if (IsUnsettled(now)) {
    AddPayment(items, now);
  } else if (isDone && purchase.has_balance) {
    // the balance as it is now, in the place of the amount to buy
    items.push_back(BalanceItem(purchase.balance_nano_usd));
  } else if (ValuesOf(now.plans).empty()) {
    if (ReadOf(now) == urnet::SidecarReadLoading) {
      items.push_back({.key = "reading", .part = kit::Read{.view = {.body = ReadBody::Loading}}});
    } else if (ReadFails(now)) {
      std::optional<kit::Action> retry;
      if (now.read->can_retry) {
        retry = {.label = Loc("retry"), .run = [this] { Act([](const Plans::Controller& c) { c.refresh(); }); }};
      }
      items.push_back(MessageItem("unread", Loc("compute_plans_failed"), std::move(retry)));
    }
  } else if (now.sheet == urnet::SidecarComputeSheetPlans) {
    AddChoice(items, now);
  } else if (now.sheet == urnet::SidecarComputeSheetUpgrade) {
    AddUpgrade(items, now);
  } else if (now.sheet == urnet::SidecarComputeSheetCredits) {
    if (now.invoice) {
      AddInvoice(items, *now.invoice);
    } else {
      AddCredits(items, now);
    }
  } else if (now.sheet == urnet::SidecarComputeSheetRenewal) {
    AddInForce(items, now);
  } else if (now.sheet == urnet::SidecarComputeSheetRequest) {
    // no price and no purchase, only what is asked and of whom
    const PlanRow* plan = PlanOf(now, now.chosen_plan);
    items.push_back({.key = "ask", .part = kit::Note{Loc("compute_request_body")}});
    kit::Row asked{.key = "asked", .title = plan ? PlanName(*plan) : Loc("compute_add_credit"), .whole = true};
    asked.supporting =
        now.request_name.empty() ? ForWords(now.action) : Say("compute_for_named", InSentence(now.request_name));
    items.push_back({.key = "asked", .part = kit::Group{{std::move(asked)}}});
  }
  if (isDone) AddOtherRenewals(items, context_.plans);
  AddManageFailed(items, now);
  if (now.raise_cap && now.may_buy) {
    items.push_back({.key = "raise",
                     .part = kit::Group{{{.key = "raise",
                                          .title = Loc("compute_paygo_raise"),
                                          .end = kit::End::Go(),
                                          .press = [this] {
                                            Leave([plans = context_.plans, open = context_.open] {
                                              plans->OpenPaygo();
                                              open({"T7", ""});
                                            });
                                          }}}}});
  }
}

// T63: the plans that renew credits each month, and what each of them includes, said once.
void PlanSheet::AddChoice(Items& items, const Snapshot& now) {
  items.push_back({.key = "why", .part = kit::Note{Loc("compute_tier_why")}});
  items.push_back({.key = "include", .part = kit::Note{Loc("compute_plans_include")}});
  kit::Group plans;
  for (const PlanRow& plan : ValuesOf(now.choices)) {
    kit::Row row{.key = "plan-" + plan.plan, .title = PlanName(plan), .whole = true};
    row.supporting =
        WithStorage(FactsLine({PriceWords(plan), Say("compute_tier_monthly", plan.compute_credits)}), plan);
    if (plan.current) {
      row.end = kit::End::Value(Loc("compute_plan_yours"));
    } else {
      row.end = kit::End::Choice(plan.chosen);
      row.press = [this, id = plan.plan] { Act([id](const Plans::Controller& c) { c.choose(id); }); };
    }
    plans.rows.push_back(std::move(row));
  }
  items.push_back({.key = "plans", .part = std::move(plans)});
  // the comparison names the network's Pro and the Team too
  const std::vector<PlanRow>& named = compares_ ? ValuesOf(now.plans) : ValuesOf(now.choices);
  if (std::any_of(named.begin(), named.end(), HasStorage)) {
    items.push_back({.key = "storage-beyond", .part = kit::Note{Loc("plan_storage_beyond")}});
  }
  AddElsewhere(items, now);
  AddComparison(items, now);
  // none is on sale
  if (ValuesOf(now.methods).empty()) return;
  kit::Row credits{.key = "credits", .title = Loc("compute_add_credit"), .end = kit::End::Go()};
  credits.press = [this, action = now.action] {
    Act([action](const Plans::Controller& c) { c.open(urnet::SidecarComputeSheetCredits, action); });
  };
  items.push_back({.key = "credits", .part = kit::Group{{std::move(credits)}}});
}

void PlanSheet::AddComparison(Items& items, const Snapshot& now) {
  // the network's own plan, where it is none of those above
  const PlanRow* own = PlanOf(now, now.current_plan);
  kit::Row compare{.key = "compare", .title = Loc("compute_tier_compare"), .whole = true};
  if (own && !own->compute) compare.supporting = FactsLine({PlanName(*own), Loc("compute_plan_yours")});
  compare.end = kit::End::Act({.label = compares_ ? Loc("bot_run_show_less") : Loc("bot_run_show_more"), .run = [this] {
                                 compares_ = !compares_;
                                 Draw();
                               }});
  items.push_back({.key = "compare", .part = kit::Group{{std::move(compare)}}});
  if (!compares_) return;
  std::vector<hstring> names;
  for (const PlanRow& plan : ValuesOf(now.choices)) names.push_back(PlanName(plan));
  kit::Facts facts{{{Loc("compute_tier_community_pro"), Loc("compute_tier_local")},
                    {FactsLine(names), Loc("compute_tier_includes")}}};
  if (const PlanRow* pro = PlanOf(now, "network_pro"); pro && HasStorage(*pro)) {
    facts.facts.push_back({PlanName(*pro), StorageOf(*pro)});
  }
  if (const PlanRow* team = PlanOf(now, "team")) {
    facts.facts.push_back({PlanName(*team), WithStorage(Loc("compute_tier_team"), *team)});
  }
  // a price that isn't known is 0, and isn't said
  if (0 < now.enclave_month_nano_usd) {
    facts.facts.push_back({Loc("compute_service_enclaves"), PerMonth(now.enclave_month_nano_usd)});
  }
  if (0 < now.search_nano_usd) {
    facts.facts.push_back({Loc("compute_service_web_search"), ExactText(now.search_nano_usd)});
  }
  if (0 < now.storage_gb_month_nano_usd) {
    const hstring each = Say("compute_tier_per_gigabyte", ExactIn(now.storage_gb_month_nano_usd));
    facts.facts.push_back({Loc("account_storage"), Say("compute_per_month", InSentence(each))});
  }
  items.push_back({.key = "compared", .part = std::move(facts)});
  items.push_back({.key = "compared-all", .part = kit::Note{Loc("compute_tier_shared")}});
}

// T64: the plan in force and the next one. Once that is paid for it is the network's own,
// and why it was offered is over.
void PlanSheet::AddUpgrade(Items& items, const Snapshot& now) {
  const PlanRow* own = PlanOf(now, now.current_plan);
  const PlanRow* next = PlanOf(now, now.chosen_plan);
  if (!next) return;
  if (own && own->compute && own->plan != next->plan) {
    items.push_back({.key = "spent",
                     .part = kit::Note{Say("compute_next_spent", own->compute_credits, InSentence(next->name),
                                           next->compute_credits)}});
  }
  kit::Group plans;
  const auto add = [&plans](const PlanRow& plan, bool isNext) {
    const bool isPriced = plan.price_state != urnet::SidecarComputePriceMissing;
    kit::Row row{.key = "plan-" + plan.plan, .title = PlanName(plan), .whole = true};
    row.supporting = FactsLine({plan.current ? Loc("compute_plan_yours") : hstring{},
                                plan.compute ? Say("compute_tier_monthly", plan.compute_credits) : hstring{},
                                isPriced ? hstring{} : PriceWords(plan)});
    row.supporting = WithStorage(row.supporting, plan);
    if (isPriced) row.end = kit::End::Value(PriceWords(plan));
    row.selected = isNext && !plan.current;
    plans.rows.push_back(std::move(row));
  };
  if (own && own->plan != next->plan) add(*own, false);
  add(*next, true);
  items.push_back({.key = "plans", .part = std::move(plans)});
  if (HasStorage(*next) || (own && HasStorage(*own))) {
    items.push_back({.key = "storage-beyond", .part = kit::Note{Loc("plan_storage_beyond")}});
  }
  if (0 < now.change_nano_usd) {
    items.push_back({.key = "prorated", .part = kit::Note{Say("compute_tier_prorated", ExactIn(now.change_nano_usd))}});
  }
  AddElsewhere(items, now);
}

// The second choice beside a plan of another store: to change it there.
void PlanSheet::AddElsewhere(Items& items, const Snapshot& now) {
  if (!now.takes_over) return;
  const hstring words = MarketWords(now.takes_over->market);
  if (words.empty()) return;
  kit::Row row{.key = "elsewhere", .title = NameText(now.takes_over->name), .whole = true, .supporting = words};
  row.end = kit::End::Go();
  row.press = [this, market = now.takes_over->market] { context_.plans->ManageRenewal(market); };
  items.push_back({.key = "elsewhere", .part = kit::Group{{std::move(row)}}});
}

// T65 once a plan is in force: when the month starts again, and where the plan is changed.
void PlanSheet::AddInForce(Items& items, const Snapshot& now) {
  const PlanRow* own = PlanOf(now, now.current_plan);
  if (!own) return;
  kit::Group plan{{{.key = "own", .title = Say("compute_tier_monthly", own->compute_credits), .whole = true}}};
  if (0 < now.paid_end_millis) {
    plan.rows[0].supporting = Say("compute_tier_renews", InSentence(DayText(now.paid_end_millis)));
  }
  if (!now.paid_device_name.empty()) {
    plan.rows.push_back({.key = "device",
                         .title = Say("compute_monthly_device", InSentence(NameText(now.paid_device_name))),
                         .whole = true});
  }
  if (const hstring words = MarketWords(now.paid_market); !words.empty()) {
    kit::Row market{.key = "market", .title = words, .whole = true, .end = kit::End::Go()};
    market.press = [this, id = now.paid_market] { context_.plans->ManageRenewal(id); };
    plan.rows.push_back(std::move(market));
  }
  items.push_back({.key = "own", .part = std::move(plan)});
}

// A payment that waits, was made or may have been, with nothing to choose or buy beside it:
// what it is for, who can help, another choice in the place of one that waits, and paying a
// second time. Both of those only the person asks for.
void PlanSheet::AddPayment(Items& items, const Snapshot& now) {
  const Purchase& purchase = PurchaseOf(now);
  if (now.invoice) AddInvoice(items, *now.invoice);
  kit::Group group;
  if (const PlanRow* plan = PlanOf(now, purchase.plan)) {
    group.rows.push_back({.key = "bought",
                          .title = PlanName(*plan),
                          .whole = true,
                          .supporting = FactsLine({plan->current ? Loc("compute_plan_yours") : hstring{},
                                                   plan->compute ? Say("compute_tier_monthly", plan->compute_credits)
                                                                 : hstring{}})});
  } else if (0 < purchase.credits && purchase.state != urnet::SidecarComputePurchaseDone) {
    // once it came it is the balance as it is now: another member may have bought it
    group.rows.push_back({.key = "bought",
                          .title = Loc("compute_add_credit"),
                          .end = kit::End::Value(ExactText(NanoOfCredits(purchase.credits)))});
  }
  if (purchase.has_balance) {
    group.rows.push_back({.key = "balance",
                          .title = Loc("balance"),
                          .end = kit::End::Value(kit::MoneyText(purchase.balance_nano_usd, kit::MoneyForm::Balance))});
  }
  if (purchase.state == urnet::SidecarComputePurchaseFailed && purchase.money_moved == urnet::SidecarComputeMoneyYes) {
    group.rows.push_back({.key = "support", .title = Loc("support"), .end = kit::End::Go(), .press = [this] {
                            Leave([follow = context_.follow] { follow(Section::Support, {}); });
                          }});
  }
  // it looks first whether the payment is in
  if (!purchase.choose_another.empty()) {
    const bool looks = purchase.choose_another == urnet::SidecarComputeButtonBusy;
    const hstring title = Loc(0 < purchase.credits ? "compute_pay_other_credit" : "compute_pay_other_plan");
    kit::Row other{.key = "another", .title = title, .whole = true};
    other.end = looks ? kit::End::Busy(title) : kit::End::Go();
    if (!looks) {
      other.press = [this, id = purchase.purchase_id] {
        Act([id](const Plans::Controller& c) { c.chooseAnother(id); });
      };
    }
    group.rows.push_back(std::move(other));
  }
  if (purchase.can_pay_again) {
    kit::Row again{.key = "again", .title = Loc("compute_pay_again"), .whole = true};
    again.supporting = Loc("compute_pay_again_note");
    again.end = kit::End::Go();
    again.press = [this, id = purchase.purchase_id] {
      Act([id](const Plans::Controller& c) { c.payAgain(id); });
    };
    group.rows.push_back(std::move(again));
  }
  if (!group.rows.empty()) items.push_back({.key = "payment", .part = std::move(group)});
}

// ---- credits -----------------------------------------------------------------------

void PlanSheet::StepCredits(int direction) {
  const Snapshot* now = context_.plans->now();
  if (!now) return;
  Act([credits = now->credits + direction * now->credits_step](const Plans::Controller& c) { c.setCredits(credits); });
}

// T65: how many credits, and the way to pay.
void PlanSheet::AddCredits(Items& items, const Snapshot& now) {
  const std::vector<std::string>& methods = ValuesOf(now.methods);
  if (!methods.empty()) {
    items.push_back(StepperItem("credits-amount", {.figure = ExactText(NanoOfCredits(now.credits)),
                                                   .words = Say("compute_tier_credits", now.credits),
                                                   .canLess = now.credits_min <= now.credits - now.credits_step,
                                                   .canMore = now.credits + now.credits_step <= now.credits_max,
                                                   .step = [this](int direction) { StepCredits(direction); }}));
    if (now.credits_lowered) {
      items.push_back({.key = "lowered",
                       .part = kit::Note{Say("compute_credits_lowered", ExactIn(NanoOfCredits(now.credits_max)))}});
    }
  }
  if (1 < methods.size()) {
    kit::Choice choice{.name = Loc("pay_method_label"), .chosenKey = now.credits_method};
    for (const std::string& method : methods) choice.options.push_back({method, hstring{PaymentMethodName(method)}});
    choice.chosen = [this](const std::string& method) {
      Act([method](const Plans::Controller& c) { c.setMethod(method); });
    };
    items.push_back({.key = "method-title", .part = kit::SectionTitle{Loc("pay_method_label")}});
    items.push_back({.key = "method", .part = std::move(choice)});
  }
  items.push_back({.key = "lapse", .part = kit::Note{Loc("compute_tier_expiry")}});
}

kit::Action PlanSheet::CopyOf(const hstring& label, const hstring& text) {
  return {.label = label, .run = [this, text] { CopyAndSay(context_, text); }};
}

// A coin's invoice exactly as it was given: each part copies, and none is rounded.
void PlanSheet::AddInvoice(Items& items, const urnet::SidecarComputeInvoice& invoice) {
  items.push_back({.key = "warning", .part = kit::Words{NameText(invoice.network_warning)}});
  // an address that expired takes no more payments
  if (!invoice.expired) {
    items.push_back({.key = "code",
                     .part = kit::Custom{.make = [] { return MakePayCode(); },
                                         .update = [text = invoice.qr_text](const kit::FrameworkElement& code) {
                                           DrawPayCode(code, text);
                                         }}});
  }
  kit::Group parts;
  const auto add = [&](const char* id, const hstring& label, const std::string& shown, const std::string& copied) {
    if (copied.empty()) return;
    kit::Row row{.key = id, .title = label, .whole = true};
    row.supporting = LeftToRight(std::wstring{winrt::to_hstring(shown)});
    if (!invoice.expired) row.end = kit::End::Act(CopyOf(Loc("crypto_invoice_copy"), winrt::to_hstring(copied)));
    parts.rows.push_back(std::move(row));
  };
  add("exactly", Loc("crypto_invoice_send_exactly"), invoice.amount + " " + UpperOf(invoice.asset), invoice.amount);
  add("address", Loc("crypto_invoice_to_address"), invoice.address, invoice.address);
  add("memo", Loc("crypto_invoice_memo"), invoice.memo, invoice.memo);
  if (!invoice.wallet_uri.empty() && !invoice.expired) {
    parts.rows.push_back({.key = "wallet",
                          .title = Loc("crypto_invoice_open_wallet"),
                          .end = kit::End::Go(),
                          .press = [uri = invoice.wallet_uri] { OpenWallet(uri); }});
  }
  items.push_back({.key = "invoice", .part = std::move(parts)});
  if (invoice.expired) {
    items.push_back({.key = "expired", .part = kit::Note{Loc("crypto_invoice_quote_expired")}});
    return;
  }
  expiresMillis_ = invoice.expires_millis;
  items.push_back({.key = "expires",
                   .part = kit::Custom{.make = [] { return kit::MakeText(L"KitDetailTextStyle"); },
                                       .update = [this](const kit::FrameworkElement& element) {
                                         timeLeft_ = element.as<controls::TextBlock>();
                                         timeLeft_.TextWrapping(xaml::TextWrapping::Wrap);
                                         ShowTimeLeft();
                                         clock_.Start();
                                       }}});
}

// No live words: a screen reader would say each second.
void PlanSheet::ShowTimeLeft() {
  if (!timeLeft_) return;
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  const int64_t left = expiresMillis_ - std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
  const hstring time = kit::OwnDigits(cryptopay::FormatCountdown(left / 1'000));
  kit::SetText(timeLeft_, Say("crypto_invoice_expires_in", InSentence(time)));
}

// ---- what stays in view ------------------------------------------------------------

// A start that was refused before anything was made or paid: what helps, beside why.
void PlanSheet::AddWayOn(Items& foot, const Snapshot& now) {
  const bool credit = now.launch->error_id == urnet::SidecarComputeErrorCreditFirst;
  if (!credit && now.launch->error_id != urnet::SidecarComputeErrorDeviceLimit) return;
  const char* sheet = credit ? urnet::SidecarComputeSheetCredits : urnet::SidecarComputeSheetPlans;
  foot.push_back({.key = "way-on",
                  .part = kit::Actions{{{.label = credit ? Loc("compute_add_credit") : Loc("compute_tier_plans"),
                                         .run = [this, sheet, action = now.action] {
                                           Act([sheet, action](const Plans::Controller& c) { c.open(sheet, action); });
                                         }}}}});
}

void PlanSheet::AddFoot(SheetParts& sheet, const Snapshot& now) {
  const Purchase& purchase = PurchaseOf(now);
  const urnet::SidecarComputeButton& button = ButtonOf(now);
  const bool isReady = button.state == urnet::SidecarComputeButtonReady;
  const bool isBusy =
      button.state == urnet::SidecarComputeButtonBusy || button.reason == urnet::SidecarComputeReasonLoading;
  Items& foot = sheet.foot;
  const auto note = [&foot](const char* id, const hstring& words) {
    if (!words.empty()) foot.push_back({.key = id, .part = kit::Note{words}});
  };
  const auto next = [this, offer = button.offer_id] {
    Act([offer](const Plans::Controller& c) { c.proceed(offer); });
  };

  const Said said = StatusOf(now);
  AddTold(foot, "money", said.money, true);
  AddTold(foot, "why", said.why, said.money.empty() || said.isPlain);
  if (now.launch) AddWayOn(foot, now);
  // the list of sellers says why it is empty
  const bool isSaid = now.launch && !now.launch->terms && !button.reason.empty() &&
                      button.reason == now.launch->sellers_reason;
  if (!button.act.empty() && !isReady && !isBusy && !isSaid) note("reason", ReasonWords(button.reason));
  if (button.act == urnet::SidecarComputeActPlan && now.takes_over) {
    note("takes-over", TakesOverWords(*now.takes_over));
  }
  if (button.charges_now) note("charge-now", Loc("compute_tier_charge_now"));
  // why a guest is asked for a sign-in, before the press that asks
  if (button.sign_in_first) note("guest", Loc("compute_pay_guest"));
  // and why the account's own is asked for, where no device buys by itself
  if (button.account_sign_in_first) note("account", Loc("compute_buy_sign_in"));

  sheet.canLeave = now.can_dismiss;
  const bool looksAgain = button.act == urnet::SidecarComputeActCheck;
  if (looksAgain && purchase.money_moved == urnet::SidecarComputeMoneyYes) {
    note("charged", Loc("compute_pay_no_second_charge"));
  }
  if ((looksAgain || !purchase.choose_another.empty()) && !purchase.check_error_id.empty()) {
    AddSaid(foot, "check-failed", ErrorWords(purchase.check_error_id, Loc("compute_pay_check_failed")),
            kit::Tone::Neutral);
  }
  if (looksAgain) {
    // Nothing is left to do here, so Done leads, and looking again only reads.
    foot.push_back({.key = "check",
                    .part = kit::Actions{{{.label = Loc("compute_pay_check"),
                                           .run = next,
                                           .enabled = isReady,
                                           .busy = button.state == urnet::SidecarComputeButtonBusy}}}});
    sheet.action = {.label = Loc("done"), .run = [this] { Leave(); }, .enabled = now.can_dismiss};
    sheet.leave = sheet.action.label;
    return;
  }
  if (!purchase.url.empty()) {
    foot.push_back(
        {.key = "link", .part = kit::Actions{{CopyOf(Loc("vless_copy_link"), winrt::to_hstring(purchase.url))}}});
  }
  sheet.leave = IsSettled(now) ? Loc("done") : Loc("not_now");
  if (button.act.empty()) return;
  sheet.action = {.label = ButtonWords(now.sheet, button), .run = next, .enabled = isReady, .busy = isBusy};
  // a start waits until all of what it starts was in view
  if (button.act != urnet::SidecarComputeActStart || !now.launch) return;
  sheet.action.agrees = true;
  sheet.asked = TermsKey(*now.launch);
}

}  // namespace urnw::sidecar::compute
