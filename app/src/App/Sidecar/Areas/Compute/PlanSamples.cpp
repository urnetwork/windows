// The plans' sheet (T63 to T67) from values written here, over the balance's page.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string>
#include <utility>

#include "Sidecar/Areas/Compute/Compute.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Plans.h"

namespace urnw::sidecar::compute {

namespace {

using Snapshot = Plans::Snapshot;

constexpr int64_t kDollar = 1'000'000'000;

urnet::SidecarComputePlanRow SamplePlan(const char* id, const char* name, int64_t dollars, int64_t credits) {
  urnet::SidecarComputePlanRow plan;
  plan.plan = id;
  plan.name = name;
  plan.compute = 0 < credits;
  plan.price_state = dollars == 0 ? urnet::SidecarComputePriceFree : urnet::SidecarComputePriceMonth;
  plan.month_nano_usd = dollars * kDollar;
  plan.compute_credits = credits;
  if (plan.plan != "community") plan.storage_byte_count = 10'000'000'000;
  return plan;
}

urnet::SidecarComputeButton SampleButton(const char* act, int64_t nanoUsd = 0) {
  urnet::SidecarComputeButton button;
  button.act = act;
  button.state = urnet::SidecarComputeButtonReady;
  button.offer_id = "sample";
  button.nano_usd = nanoUsd;
  return button;
}

Snapshot SampleSheet(const char* sheet) {
  Snapshot now;
  now.version = 1;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.sheet = sheet;
  now.action = "enclave";
  now.can_dismiss = now.may_buy = now.sales_open = true;
  now.network_plan = now.current_plan = "community";
  now.chosen_plan = "mini";
  const auto mini = SamplePlan("mini", "Compute Mini", 20, 5);
  const auto pro = SamplePlan("pro", "Compute Pro", 50, 30);
  const auto ultra = SamplePlan("ultra", "Compute Ultra", 200, 160);
  now.plans = {SamplePlan("community", "Community", 0, 0),
               SamplePlan("network_pro", "Pro", 5, 0),
               mini,
               pro,
               ultra,
               SamplePlan("team", "Team", 30, 0)};
  now.choices = {mini, pro, ultra};
  now.enclave_month_nano_usd = 15 * kDollar;
  now.storage_gb_month_nano_usd = 50'000'000;
  now.search_nano_usd = 5'000'000;
  now.credits = 20;
  now.credits_min = now.credits_step = 5;
  now.credits_max = 100;
  now.credits_method = "card";
  now.methods = {"card", "usdc_solana", "btc", "eth", "sol", "xmr", "zec", "tao"};
  now.button = SampleButton(urnet::SidecarComputeActPlan, 20 * kDollar);
  now.purchase.emplace();
  return now;
}

// The network's own plan is `plan`, and `next` is chosen.
void Own(Snapshot& now, const std::string& plan, const std::string& next) {
  now.network_plan = now.current_plan = plan;
  now.chosen_plan = next;
  for (auto* rows : {&now.plans, &now.choices}) {
    for (auto& row : **rows) {
      row.current = row.plan == plan;
      row.chosen = row.plan == next;
    }
  }
}

Snapshot SampleChoice() {
  Snapshot now = SampleSheet(urnet::SidecarComputeSheetPlans);
  Own(now, "community", "mini");
  return now;
}

Snapshot SampleUpgrade() {
  Snapshot now = SampleSheet(urnet::SidecarComputeSheetUpgrade);
  Own(now, "mini", "pro");
  now.change_nano_usd = 18 * kDollar;
  urnet::SidecarComputeOtherPlan other;
  other.plan = "mini";
  other.name = "Compute Mini";
  other.market = "google_play";
  other.renewal = urnet::SidecarComputeRenewalStopping;
  other.end_millis = 1'768'400'000'000;
  now.takes_over = other;
  now.button = SampleButton(urnet::SidecarComputeActPlan, 50 * kDollar);
  now.button->charges_now = true;
  return now;
}

Snapshot SampleCredits() {
  Snapshot now = SampleSheet(urnet::SidecarComputeSheetCredits);
  now.button = SampleButton(urnet::SidecarComputeActCredits, 20 * kDollar);
  now.button->sign_in_first = true;
  return now;
}

// No device buys on this network: why, before the press, and while its sign-in is asked for.
Snapshot SampleAccountFirst() {
  Snapshot now = SampleUpgrade();
  now.button->account_sign_in_first = true;
  return now;
}

Snapshot SampleAccountSignIn() {
  Snapshot now = SampleUpgrade();
  now.purchase->state = urnet::SidecarComputePurchaseAccountSignIn;
  now.purchase->money_moved = urnet::SidecarComputeMoneyNo;
  now.purchase->error_id = urnet::SidecarComputeErrorSignInAgain;
  now.button = SampleButton(urnet::SidecarComputeActAccountSignIn);
  return now;
}

Snapshot SampleInvoice() {
  Snapshot now = SampleCredits();
  now.credits_method = "btc";
  now.button.reset();
  now.payment_only = true;
  now.purchase->state = urnet::SidecarComputePurchaseInvoice;
  now.purchase->credits = 20;
  now.purchase->choose_another = urnet::SidecarComputeButtonReady;
  urnet::SidecarComputeInvoice invoice;
  invoice.credits = 20;
  invoice.asset = "btc";
  invoice.network = "Bitcoin";
  invoice.network_warning = "Send only Bitcoin on the Bitcoin network to this address.";
  invoice.amount = "0.00020417";
  // of the test network, and nobody's
  invoice.address = "tb1qsampleaddressforapreviewonlyxxxxxxxxxxxxx";
  invoice.wallet_uri = "bitcoin:" + invoice.address + "?amount=" + invoice.amount;
  invoice.qr_text = invoice.wallet_uri;
  invoice.expires_millis = 4'102'444'800'000;
  now.invoice = invoice;
  return now;
}

// A page is open in the browser.
Snapshot SampleBrowser() {
  Snapshot now = SampleCredits();
  now.button = SampleButton(urnet::SidecarComputeActPage);
  now.purchase->state = urnet::SidecarComputePurchaseBrowser;
  now.purchase->credits = 20;
  now.purchase->url = "https://example.com/pay";
  now.payment_only = true;
  now.purchase->choose_another = urnet::SidecarComputeButtonReady;
  return now;
}

// The page of a plan was asked to be left, and whether it was paid couldn't be read.
Snapshot SampleBrowserUnread() {
  Snapshot now = SampleChoice();
  now.payment_only = true;
  now.button = SampleButton(urnet::SidecarComputeActPage);
  now.purchase->state = urnet::SidecarComputePurchaseBrowser;
  now.purchase->plan = "mini";
  now.purchase->url = "https://example.com/pay";
  now.purchase->choose_another = urnet::SidecarComputeButtonReady;
  now.purchase->check_error_id = urnet::SidecarComputeErrorOffline;
  return now;
}

// It was left for another plan, and can still be paid.
Snapshot SamplePageLeft() {
  Snapshot now = SampleChoice();
  now.page_left = true;
  return now;
}

// Its answer was lost, and enough time went by.
Snapshot SampleUnknown() {
  Snapshot now = SampleCredits();
  now.button = SampleButton(urnet::SidecarComputeActCheck);
  auto& purchase = *now.purchase;
  purchase.purchase_id = 1;
  purchase.state = urnet::SidecarComputePurchaseFailed;
  purchase.money_moved = urnet::SidecarComputeMoneyUnknown;
  now.payment_only = true;
  purchase.credits = 20;
  purchase.can_pay_again = purchase.has_balance = true;
  purchase.balance_nano_usd = 1'250'000'000;
  return now;
}

Snapshot SampleTaken() {
  Snapshot now = SampleChoice();
  now.button = SampleButton(urnet::SidecarComputeActCheck);
  now.purchase->state = urnet::SidecarComputePurchaseFailed;
  now.purchase->money_moved = urnet::SidecarComputeMoneyYes;
  now.purchase->error_id = urnet::SidecarComputeErrorPaidNotAccepted;
  now.purchase->check_error_id = urnet::SidecarComputeErrorOffline;
  now.purchase->plan = "mini";
  now.payment_only = true;
  return now;
}

// The plan is on, one of another store still renews, and a second page is still open.
Snapshot SampleDone() {
  Snapshot now = SampleSheet(urnet::SidecarComputeSheetUpgrade);
  Own(now, "pro", "pro");
  now.button.reset();
  now.purchase->state = urnet::SidecarComputePurchaseDone;
  now.purchase->plan = "pro";
  now.purchase->page_open = true;
  now.payment_only = true;
  urnet::SidecarComputeProRenewal renewal;
  renewal.market = "app_store";
  renewal.renew_millis = 1'768'400'000'000;
  now.pro_renewals = {renewal};
  return now;
}

// In force, and paid from another device.
Snapshot SampleInForce() {
  Snapshot now = SampleSheet(urnet::SidecarComputeSheetRenewal);
  Own(now, "pro", "pro");
  now.button.reset();
  now.paid_market = "app_store";
  now.paid_end_millis = 1'768'400'000'000;
  now.paid_device_name = "The laptop in the back office with a long name";
  return now;
}

Snapshot SampleAsk() {
  Snapshot now = SampleSheet(urnet::SidecarComputeSheetRequest);
  now.may_buy = false;
  now.request_name = "mail-indexer";
  now.button = SampleButton(urnet::SidecarComputeActRequest);
  return now;
}

Snapshot SampleStorage() {
  Snapshot now = SampleSheet(urnet::SidecarComputeSheetStorage);
  now.storage_byte_count = 100'000'000'000;
  now.storage_month_nano_usd = 5 * kDollar;
  now.storage_retention_nano_usd = 4'930'000'000;
  now.button.reset();
  return now;
}

// ---- a machine ----

urnet::SidecarComputeSellerRow SampleSeller(const char* provider, const char* name, const char* region, int64_t hour,
                                            int64_t more) {
  urnet::SidecarComputeSellerRow seller;
  seller.key = seller.provider = provider;
  seller.provider_name = name;
  seller.region_claim = region;
  seller.hour_nano_usd = hour;
  seller.more_nano_usd = more;
  return seller;
}

Snapshot SampleEnclave() {
  Snapshot now = SampleSheet(urnet::SidecarComputeSheetTask);
  now.launch.emplace();
  now.launch->read = SampleRead(urnet::SidecarReadContent);
  now.launch->role = "agents";
  now.launch->name = "nightly-checks";
  now.launch->shape = "16 cores, 64 GB";
  now.launch->provider = now.launch->provider_name = "Seller 4";
  now.launch->reserve = true;
  now.launch->reserve_nano_usd = 86'400'000'000;
  now.launch->seller_count = 9;
  now.shapes = {"8 cores, 32 GB", "16 cores, 64 GB"};
  now.sellers = {SampleSeller("Seller 4", "Seller 4", "Finland", 120'000'000, 0),
                 SampleSeller("Seller 11", "Seller 11", "Germany", 134'500'000, 10'440'000'000),
                 SampleSeller("cathedral", "Cathedral", "", 150'000'000, 21'600'000'000)};
  now.sellers->front().chosen = true;
  for (auto& seller : *now.sellers) seller.tier_id = urnet::SidecarModelTierEnterprise;
  urnet::SidecarComputeEnclaveRow running;
  running.enclave_id = "e1";
  running.name = "release-farm";
  running.running = running.tier_off = true;
  running.tier_id = urnet::SidecarModelTierEnterprise;
  running.reserved_until_millis = 1'768'400'000'000;
  running.reserve_left_nano_usd = 4'320'000'000;
  urnet::SidecarComputeEnclaveRow stopped;
  stopped.enclave_id = "e2";
  stopped.name = "old-checks";
  now.enclaves = {running, stopped};
  now.button = SampleButton(urnet::SidecarComputeActReview);
  return now;
}

// A network whose storage is on its own devices rents none here.
Snapshot SampleNoRoom() {
  Snapshot now = SampleEnclave();
  now.launch->provider = now.launch->provider_name = {};
  now.launch->reserve = false;
  now.launch->reserve_nano_usd = now.launch->seller_count = 0;
  now.launch->sellers_reason = urnet::SidecarComputeReasonNoRoom;
  now.sellers.reset();
  now.enclaves.reset();
  now.button = SampleButton(urnet::SidecarComputeActReview);
  now.button->state = urnet::SidecarComputeButtonOff;
  now.button->reason = urnet::SidecarComputeReasonNoRoom;
  return now;
}

// Refused before anything was made or paid: the form stays under why.
Snapshot SampleRefused(const char* errorId, int64_t deviceLimit) {
  Snapshot now = SampleEnclave();
  now.launch->error_id = errorId;
  now.launch->device_limit = deviceLimit;
  return now;
}

Snapshot SampleTerms() {
  Snapshot now = SampleEnclave();
  now.sheet = urnet::SidecarComputeSheetIndexer;
  now.launch->role = "indexer";
  now.launch->state = urnet::SidecarComputeLaunchReview;
  urnet::SidecarComputeLaunchTerms terms;
  terms.name = "mail-indexer";
  terms.role = "indexer";
  terms.shape = "2 cores, 8 GB";
  terms.provider = terms.provider_name = "Seller 4";
  terms.region_claim = "Finland";
  terms.tier_id = urnet::SidecarModelTierEnterprise;
  terms.hour_nano_usd = 8'000'000;
  terms.reserve = true;
  terms.reserve_nano_usd = 5'760'000'000;
  now.launch->terms = terms;
  now.button = SampleButton(urnet::SidecarComputeActStart, 5'760'000'000);
  return now;
}

// The network's mail at Cathedral: who can read it stands above the button.
Snapshot SampleMailTerms() {
  Snapshot now = SampleTerms();
  now.launch->terms->provider = "cathedral";
  now.launch->terms->provider_name = "Cathedral";
  now.launch->terms->region_claim = {};
  now.launch->terms->mail_readers = urnet::SidecarMailReadersCathedral;
  return now;
}

}  // namespace

void AddPlanSamples(Areas& areas) {
  const auto add = [&areas](const char* name, Snapshot sample) {
    const Areas::Preview* page = areas.FindPreview("account.balance");
    Areas::Preview preview = *page;
    preview.plans = std::move(sample);
    areas.AddPreview(name, std::move(preview));
  };
  add("account.plans", SampleChoice());
  add("account.plans-next", SampleUpgrade());
  add("account.plans-credits", SampleCredits());
  add("account.plans-account-first", SampleAccountFirst());
  add("account.plans-account-sign-in", SampleAccountSignIn());
  add("account.plans-invoice", SampleInvoice());
  add("account.plans-browser", SampleBrowser());
  add("account.plans-browser-unread", SampleBrowserUnread());
  add("account.plans-page-left", SamplePageLeft());
  add("account.plans-unknown", SampleUnknown());
  add("account.plans-taken", SampleTaken());
  add("account.plans-done", SampleDone());
  add("account.plans-in-force", SampleInForce());
  add("account.plans-ask", SampleAsk());
  add("account.plans-storage", SampleStorage());
  add("account.enclave", SampleEnclave());
  add("account.enclave-no-room", SampleNoRoom());
  add("account.enclave-terms", SampleTerms());
  add("account.enclave-terms-mail", SampleMailTerms());
  add("account.enclave-credit-first", SampleRefused(urnet::SidecarComputeErrorCreditFirst, 0));
  add("account.enclave-device-limit", SampleRefused(urnet::SidecarComputeErrorDeviceLimit, 4));
}

}  // namespace urnw::sidecar::compute
