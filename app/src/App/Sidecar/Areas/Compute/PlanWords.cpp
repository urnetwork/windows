// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Compute/PlanWords.h"

#include <string_view>

namespace urnw::sidecar::compute {

namespace {

constexpr int64_t kNanoOfDollar = 1'000'000'000;

}  // namespace

// ---- money -------------------------------------------------------------------------

hstring ExactText(int64_t nanoUsd) { return kit::MoneyText(nanoUsd, kit::MoneyForm::Exact); }

std::wstring ExactIn(int64_t nanoUsd) { return InSentence(ExactText(nanoUsd)); }

hstring PerMonth(int64_t nanoUsd) { return Say("compute_per_month", ExactIn(nanoUsd)); }

hstring PerHour(int64_t nanoUsd) { return Say("compute_tier_per_hour", ExactIn(nanoUsd)); }

int64_t NanoOfCredits(int64_t credits) { return credits * kNanoOfDollar; }

// ---- a payment ---------------------------------------------------------------------

PlanSays SaysOf(const urnet::SidecarComputePurchase& purchase) {
  const std::string& state = purchase.state;
  if (state == urnet::SidecarComputePurchaseSignIn) return {.why = Loc("compute_pay_guest")};
  if (state == urnet::SidecarComputePurchaseAccountSignIn) {
    // no money moved, and not a word of any
    const hstring why = Loc("compute_buy_sign_in");
    if (purchase.error_id != urnet::SidecarComputeErrorSignInAgain) return {.why = why};
    return {.why = Loc("api_error_sign_in_again") + L"\n" + why};
  }
  if (state == urnet::SidecarComputePurchaseBrowser) {
    return {.why = ErrorWords(purchase.error_id, Loc("compute_pay_in_browser"))};
  }
  if (state == urnet::SidecarComputePurchaseStorePending) return {.why = Loc("compute_pay_waiting_store")};
  if (state == urnet::SidecarComputePurchaseCrediting) {
    if (purchase.error_id == urnet::SidecarComputeErrorPaidOtherNetwork) {
      return {.money = Loc("compute_pay_paid_other_network")};
    }
    if (purchase.error_id == urnet::SidecarComputeErrorPaidNotAccepted) {
      return {.money = Loc("compute_pay_paid_not_accepted")};
    }
    return {.money = Loc("compute_pay_adding")};
  }
  if (state == urnet::SidecarComputePurchaseNotPaid) return {.money = Loc("compute_pay_not_charged")};
  if (state != urnet::SidecarComputePurchaseFailed) return {};
  if (purchase.money_moved == urnet::SidecarComputeMoneyYes) {
    return {.money = purchase.error_id == urnet::SidecarComputeErrorPaidOtherNetwork
                         ? Loc("compute_pay_paid_other_network")
                         : Loc("compute_pay_paid_not_accepted")};
  }
  if (purchase.money_moved == urnet::SidecarComputeMoneyUnknown) {
    // it is long enough ago to pay again, and still no one can tell
    return {.money = purchase.can_pay_again ? Loc("compute_pay_unknown_still") : Loc("compute_pay_unknown")};
  }
  return {.money = Loc("compute_pay_not_charged"), .why = ErrorWords(purchase.error_id, Loc("compute_pay_failed"))};
}

hstring ErrorWords(const std::string& errorId, const hstring& other) {
  if (errorId == urnet::SidecarComputeErrorOfferChanged) return Loc("compute_pay_offer_changed");
  if (errorId == urnet::SidecarComputeErrorOffline) return Loc("compute_pay_offline");
  if (errorId == urnet::SidecarComputeErrorBusy) return Loc("compute_redeem_rate_limited");
  if (errorId == urnet::SidecarComputeErrorMayNotBuy) return Loc("compute_may_not_buy");
  if (errorId == urnet::SidecarComputeErrorSalesClosed) return Loc("compute_sales_closed");
  if (errorId == urnet::SidecarComputeErrorPlansClosed) return Loc("compute_plans_closed");
  if (errorId == urnet::SidecarComputeErrorOwnStorage) return Loc("plan_own_storage");
  if (errorId == urnet::SidecarComputeErrorTierOff) return Loc("model_tiers_enclave_off");
  if (errorId == urnet::SidecarComputeErrorOtherStore) return Loc("compute_plan_change_there");
  if (errorId == urnet::SidecarComputeErrorCurrentPlan) return Loc("compute_plan_yours_already");
  if (errorId == urnet::SidecarComputeErrorPlanPayer) return Loc("compute_change_payer");
  if (errorId == urnet::SidecarComputeErrorPlanPaid) return Loc("compute_pay_plan_paid");
  if (errorId == urnet::SidecarComputeErrorBalanceCap) return Loc("compute_redeem_balance_cap");
  if (errorId == urnet::SidecarComputeErrorDailyLimit) return Loc("compute_pay_daily_limit");
  if (errorId == urnet::SidecarComputeErrorGuest) return Loc("compute_pay_guest");
  if (errorId == urnet::SidecarComputeErrorGuestUnknown) return Loc("compute_pay_guest_unknown");
  if (errorId == urnet::SidecarComputeErrorNoBrowser) return Loc("compute_pay_no_browser");
  if (errorId == urnet::SidecarComputeErrorNotKept) return Loc("compute_pay_not_kept");
  if (errorId == urnet::SidecarComputeErrorStore) return Loc("compute_pay_store_failed");
  if (errorId == urnet::SidecarComputeErrorStoreMissing) return Loc("compute_pay_store_missing");
  if (errorId == urnet::SidecarComputeErrorStorePending) return Loc("compute_pay_store_busy");
  if (errorId == urnet::SidecarComputeErrorStoreOtherNetwork) return Loc("compute_pay_store_other_network");
  if (errorId == urnet::SidecarComputeErrorStoreOtherAccount) return Loc("compute_pay_store_other_account");
  if (errorId == urnet::SidecarComputeErrorStoreTwoPlans) return Loc("compute_pay_store_two");
  if (errorId == urnet::SidecarComputeErrorTermsChanged) return Loc("compute_launch_changed");
  if (errorId == urnet::SidecarComputeErrorCreditFirst) return Loc("compute_launch_credit_first");
  if (errorId == urnet::SidecarComputeErrorHold) return Loc("compute_hold_refused");
  return other;
}

hstring ReasonWords(const std::string& reason) {
  if (reason == urnet::SidecarComputeReasonMayNotBuy) return Loc("compute_may_not_buy");
  if (reason == urnet::SidecarComputeReasonSalesClosed || reason == urnet::SidecarComputeReasonNoCredits) {
    return Loc("compute_sales_closed");
  }
  // no date, and nothing to press for it
  if (reason == urnet::SidecarComputeReasonPlansClosed) return Loc("compute_plans_closed");
  if (reason == urnet::SidecarComputeReasonOwnStorage) return Loc("plan_own_storage");
  if (reason == urnet::SidecarComputeReasonCurrentPlan) return Loc("compute_plan_yours_already");
  if (reason == urnet::SidecarComputeReasonSmallerPlan) return Loc("compute_plan_larger_only");
  if (reason == urnet::SidecarComputeReasonBetaBuild) return Loc("compute_plan_test_build");
  if (reason == urnet::SidecarComputeReasonNotSoldHere || reason == urnet::SidecarComputeReasonNoPlan) {
    return Loc("compute_plan_not_here");
  }
  if (reason == urnet::SidecarComputeReasonStoreMissing) return Loc("compute_pay_store_missing");
  if (reason == urnet::SidecarComputeReasonNameNeeded) return Loc("compute_launch_name_needed");
  if (reason == urnet::SidecarComputeReasonChooseSeller) return Loc("compute_launch_seller");
  if (reason == urnet::SidecarComputeReasonNoSellers) return Loc("compute_launch_no_sellers");
  if (reason == urnet::SidecarComputeReasonNoRoom) return Loc("compute_launch_no_room");
  // loading shows on the button, a missing price on the plan's row, and a purchase or a
  // sent request says its own
  return {};
}

// ---- a plan that renews elsewhere --------------------------------------------------

hstring TakesOverWords(const urnet::SidecarComputeOtherPlan& plan) {
  const std::wstring name = InSentence(plan.name);
  const std::wstring date = InSentence(DayText(plan.end_millis));
  if (plan.renewal == urnet::SidecarComputeRenewalOn) return Say("compute_takes_over_app_store", name, date);
  if (plan.renewal != urnet::SidecarComputeRenewalOff) {
    if (plan.market == "google_play") return Say("compute_takes_over_google_play", name, date);
    if (plan.market == "stripe") return Say("compute_takes_over_stripe", name, date);
  }
  return Say("compute_takes_over_ended", name, date);
}

hstring MarketWords(const std::string& market) {
  if (market == "app_store") return Loc("compute_monthly_app_store");
  if (market == "google_play") return Loc("compute_monthly_google_play");
  if (market == "stripe") return Loc("compute_monthly_stripe");
  return {};
}

hstring PlanDayWords(int64_t millis, bool ends) {
  if (millis == 0) return {};
  return Say(ends ? "site_sub_ends_on" : "compute_tier_renews", InSentence(DayText(millis)));
}

hstring ProRenewalWords(const urnet::SidecarComputeProRenewal& renewal) {
  const std::wstring date = InSentence(DayText(renewal.renew_millis));
  if (renewal.market == "app_store") return Say("delete_account_subscription_app_store", date);
  if (renewal.market == "google_play") return Say("delete_account_subscription_google_play", date);
  return Say("delete_account_subscription_stripe", date);
}

// ---- a plan ------------------------------------------------------------------------

hstring PlanName(const urnet::SidecarComputePlanRow& plan) { return NameText(plan.name); }

hstring PriceWords(const urnet::SidecarComputePlanRow& plan) {
  if (plan.price_state == urnet::SidecarComputePriceFree) return Loc("free");
  if (plan.price_state == urnet::SidecarComputePriceMissing) return Loc("compute_plan_no_price");
  if (!plan.store_price.empty()) return Say("compute_per_month", InSentence(plan.store_price));
  return PerMonth(plan.month_nano_usd);
}

hstring ForWords(const std::string& action) {
  if (action == "model") return Loc("compute_for_models");
  if (action == "storage") return Loc("compute_for_storage");
  if (action == "search") return Loc("compute_for_web_search");
  return Loc("compute_for_enclaves");
}

hstring ButtonWords(const std::string& sheet, const urnet::SidecarComputeButton& button) {
  const std::string& act = button.act;
  const hstring price = !button.store_price.empty() ? NameText(button.store_price)
                        : button.nano_usd == 0      ? hstring{}
                                                    : ExactText(button.nano_usd);
  if (act == urnet::SidecarComputeActStart) {
    return price.empty() ? Loc("compute_launch_start") : Say("compute_launch_start_reserve", InSentence(price));
  }
  if (act == urnet::SidecarComputeActPlan) {
    const hstring words = sheet == urnet::SidecarComputeSheetUpgrade ? Loc("upgrade_now") : Loc("continue_txt");
    return price.empty() ? words : FactsLine({words, Say("compute_per_month", InSentence(price))});
  }
  if (act == urnet::SidecarComputeActCredits) {
    return price.empty() ? Loc("continue_txt") : FactsLine({Loc("continue_txt"), price});
  }
  if (act == urnet::SidecarComputeActQuote) return Loc("crypto_invoice_refresh_quote");
  if (act == urnet::SidecarComputeActRequest) return Loc("compute_request_send");
  if (act == urnet::SidecarComputeActSignIn) return Loc("add_sign_in_method");
  if (act == urnet::SidecarComputeActAccountSignIn) return Loc("sign_in");
  if (act == urnet::SidecarComputeActPage) return Loc("compute_pay_open_page");
  if (act == urnet::SidecarComputeActRetry) return Loc("retry");
  return Loc("continue_txt");
}

// ---- a machine ---------------------------------------------------------------------

hstring ClaimWords(const std::string& region) {
  return region.empty() ? hstring{} : Say("compute_holder_claim", InSentence(region));
}

hstring EnclaveWhyWords(const std::string& whyFormId) {
  if (whyFormId == urnet::SidecarBridgeFormPrice) return Loc("bridge_enclave_price");
  if (whyFormId == urnet::SidecarBridgeFormDisclosure) return Loc("bridge_enclave_disclosure");
  if (whyFormId == urnet::SidecarBridgeFormNoMachine) return Loc("bridge_enclave_no_machine");
  if (whyFormId == urnet::SidecarBridgeFormBalance) return Loc("bridge_enclave_balance");
  if (whyFormId == urnet::SidecarBridgeFormTier) return Loc("bridge_enclave_tier");
  return {};
}

hstring HolderWords(const std::string& provider) {
  return provider == kCathedral ? Loc("compute_holder_cathedral") : Loc("compute_holder_notice");
}

hstring CloudWords(const std::string& line) {
  if (line == urnet::SidecarComputeCloudChecked) return Loc("compute_cloud_checked");
  if (line == urnet::SidecarComputeCloudPartlyChecked) return Loc("compute_cloud_partly_checked");
  return Loc("cloud_region_holder");
}

}  // namespace urnw::sidecar::compute
