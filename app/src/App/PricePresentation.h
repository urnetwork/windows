// Price presentation rules (mmm/onboarding/PLAN.md "price presentation"):
// what the plan cards print from the server's price tier, the SDK's price
// equivalent and the network's welcome offer. Pure: no GTK, no SDK, no
// catalog — the callers pass the SDK's numbers in and wrap the results in
// the store's strings, and the unit tests pin the rules.
//
//   * the billed amount is the number ("$40/year"); the per-month equivalent
//     is a sub-line only, ceiling-rounded by the SDK, and only when the SDK
//     says so and the tier is the standard one — the regional $4 tier never
//     shows one
//   * no saving badge: no "Save N%" and no "Best value" on any plan card
//     (owner, 2026-12-19: "No badge at all")
//   * the welcome offer: the first year at percent_off, then the regular
//     price; the deadline is a static local date and time, never a countdown;
//     only while the server answered an active offer, never from defaults
//     (OfferView has none; OfferPageFor)
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

namespace urnw {

inline constexpr const char* kPriceTierStandard = "standard";
inline constexpr const char* kPriceTierRegional = "regional";

// The server's price tier, as the plan cards need it (SubscriptionBalance
// price_tier). Defaults are the standard tier so the cards never print
// nothing before the first fetch.
struct PriceTierView {
  std::string name = kPriceTierStandard;
  double yearly = 40.0;
  double monthly = 5.0;
  std::string currency = "USD";
  // The free trial the yearly plan starts with, in days: the server's, from
  // the Stripe prices as the sdk reads them (urnet::stripeYearlyTrialDays).
  // 0, no trial and no trial words, until they answer and when they state
  // none: the app keeps no trial number of its own.
  int64_t yearlyTrialDays = 0;
  // The line about that trial, a store key (urnet::stripeTrialNoteKey): one per
  // account and per card, or that this account already had its one. "" for none.
  std::string trialNoteKey;
};

// urnet_compute_price_equivalent's answer, as the cards need it (its saving
// percent is never shown: no badge).
struct PriceEquivalentView {
  double monthlyEquivalent = 0;
  bool showEquivalent = false;
};

// The network's welcome offer, as the cards need it (SubscriptionBalance
// onboarding_offer / POST /onboarding/offer/issue). Its numbers are the
// server's offer's, and there are none until it sends one: no default is an
// offer, so nothing can print one the network was never given (owner
// 2026-12-21, "Fix desktop first": the last onboarding page printed these
// defaults, 25% off and $30, to networks with no offer, and charged $40).
struct OfferView {
  bool active = false;
  int64_t percentOff = 0;
  int64_t monthsFree = 0;
  double firstYear = 0;
  double regularYear = 0;
  std::string currency = "USD";
  std::string expiresAt;  // RFC 3339, as the server sent it
};

// A money amount in the tier's currency: whole amounts without decimals
// ("$40"), anything else with two ("$3.34", "$0.50"). USD is the default
// presentation everywhere (Stripe charges in USD; the store apps let the
// stores convert), so only the dollar sign is special-cased; any other code
// prints after the amount ("4 EUR").
inline std::string FormatMoney(double amount, const std::string& currency) {
  const double rounded = std::round(amount * 100.0) / 100.0;
  char buf[64];
  const bool whole = std::fabs(rounded - std::round(rounded)) < 0.005;
  if (whole) {
    std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(std::llround(rounded)));
  } else {
    std::snprintf(buf, sizeof(buf), "%.2f", rounded);
  }
  if (currency.empty() || currency == "USD") return std::string("$") + buf;
  return std::string(buf) + " " + currency;
}

// The per-month sub-line under the yearly price is shown only when the SDK
// computed one worth showing and the tier is the standard one.
inline bool ShowMonthlyEquivalent(const PriceTierView& tier, const PriceEquivalentView& eq) {
  return eq.showEquivalent && tier.name != kPriceTierRegional && 0 < eq.monthlyEquivalent;
}

// The offer's first-year amount from the tier when the server did not send
// one (the picker before the issue call answers): percent_off of the yearly
// price, to the cent.
inline double OfferFirstYear(double yearly, int64_t percentOff) {
  return std::round(yearly * (100.0 - static_cast<double>(percentOff))) / 100.0;
}

// The onboarding's last page, the welcome offer page, as the plan response or
// the issue call left the network's offer: the offer's eyebrow, percent off,
// first-year price with its renewal under it, deadline and button only while
// the server answered an active offer. Otherwise the regular year, as
// android's IntroductionOffer and ur.io /app show it: Get Pro, the yearly
// plan's billed price first (the monthly equivalent under it), the regular
// trial's timeline, terms and button. An issue call that answers no offer
// (created false, as for a network in a country no offer goes to, or one whose
// country is unknown) leaves the page on the regular year.
struct OfferPage {
  // the offer's own lines; false is the regular year
  bool offer = false;
  // the headline's and the button's percent off, 0 with no offer
  int64_t percentOff = 0;
  // the card's billed price and the timeline's charge: the offer's first
  // year, or the regular year
  double firstCharge = 0;
  // the offer's renewal under its first year ("then $40/year"), 0 with no offer
  double renewal = 0;
  std::string currency;
};

inline OfferPage OfferPageFor(const OfferView& offer, const PriceTierView& tier) {
  OfferPage page;
  page.firstCharge = tier.yearly;
  page.currency = tier.currency;
  if (!offer.active) return page;
  page.offer = true;
  page.percentOff = offer.percentOff;
  page.firstCharge = offer.firstYear;
  page.renewal = 0 < offer.regularYear ? offer.regularYear : tier.yearly;
  if (!offer.currency.empty()) page.currency = offer.currency;
  return page;
}

// Whether the yes to the question before a year paid without its refused trial
// (urnet::StripePayNowQuestion) still counts: `asked` is the question it was given to,
// `now` the same one at the price the page has by then. No yes to one price, or to one
// offer, is a yes to another.
template <typename Question>
bool PayNowYesCounts(const std::optional<Question>& asked, const std::optional<Question>& now) {
  return asked && now && asked->price_usd == now->price_usd && asked->renewal_usd == now->renewal_usd &&
         asked->first_year == now->first_year;
}

// The store's plan ids and the event vocabulary for a picker selection.
inline const char* PlanName(bool yearly) { return yearly ? "yearly" : "monthly"; }
inline const char* PlanProduct(bool yearly) { return yearly ? "pro_yearly" : "pro_monthly"; }

}  // namespace urnw
