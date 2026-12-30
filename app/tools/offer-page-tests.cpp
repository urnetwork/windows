// Executable spec for the onboarding's last page, the welcome offer page
// (App/PricePresentation.h OfferPageFor; owner 2026-12-21, "Fix desktop
// first"): the offer's eyebrow, percent off, first-year price, renewal,
// deadline and button only while the server answered an active offer; with
// none, the regular year. The page printed OfferView's old defaults, 25% off
// and $30, to networks with no offer while the purchase charged $40; the
// defaults hold no offer now. Runs on any host with a C++20 compiler:
//
//   c++ -std=c++20 -I ../src/App offer-page-tests.cpp -o /tmp/offer-page-tests && /tmp/offer-page-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <format>
#include <iostream>
#include <optional>
#include <string>

#include "PricePresentation.h"

namespace {

int gFailures = 0;
int gCases = 0;
std::string gCurrentCase;

void Fail(const std::string& message) {
  ++gFailures;
  std::cout << "  FAIL [" << gCurrentCase << "] " << message << "\n";
}

void Case(const std::string& name) {
  ++gCases;
  gCurrentCase = name;
}

std::string Describe(const urnw::OfferPage& page) {
  return std::format("offer={} percentOff={} firstCharge={} renewal={} currency={}", page.offer,
                     page.percentOff, page.firstCharge, page.renewal, page.currency);
}

void Expect(const urnw::OfferPage& got, const urnw::OfferPage& want) {
  if (got.offer != want.offer || got.percentOff != want.percentOff ||
      got.firstCharge != want.firstCharge || got.renewal != want.renewal ||
      got.currency != want.currency) {
    Fail("got " + Describe(got) + ", want " + Describe(want));
  }
}

// The server's active offer, as SubscriptionBalanceStore::ApplyOffer keeps it.
urnw::OfferView ActiveOffer() {
  urnw::OfferView offer;
  offer.active = true;
  offer.percentOff = 25;
  offer.monthsFree = 3;
  offer.firstYear = 30;
  offer.regularYear = 40;
  offer.currency = "USD";
  offer.expiresAt = "2026-12-24T12:00:00Z";
  return offer;
}

// urnet::StripePayNowQuestion's price
struct PayNowQuestion {
  double price_usd = 0;
  double renewal_usd = 0;
  bool first_year = false;
};

}  // namespace

int main() {
  using urnw::OfferPage;
  using urnw::OfferPageFor;
  using urnw::OfferView;
  using urnw::PriceTierView;

  PriceTierView standard;  // $40 a year, $5 a month, USD
  standard.yearlyTrialDays = 14;
  PriceTierView regional;
  regional.name = urnw::kPriceTierRegional;
  regional.yearly = 4;
  regional.monthly = 0.5;
  regional.yearlyTrialDays = 14;

  Case("no offer's numbers in the defaults: nothing to print before the server sends one");
  {
    const OfferView none;
    if (none.active || none.percentOff != 0 || none.monthsFree != 0 || none.firstYear != 0 ||
        none.regularYear != 0 || !none.expiresAt.empty()) {
      Fail(std::format("OfferView{{}} holds an offer: active={} percentOff={} monthsFree={} "
                       "firstYear={} regularYear={}",
                       none.active, none.percentOff, none.monthsFree, none.firstYear, none.regularYear));
    }
  }

  Case("no offer (the plan response had none; the issue call answered created false, no offer)");
  Expect(OfferPageFor(OfferView{}, standard),
         OfferPage{.offer = false, .percentOff = 0, .firstCharge = 40, .renewal = 0, .currency = "USD"});

  Case("no offer on the regional tier: its own yearly price");
  Expect(OfferPageFor(OfferView{}, regional),
         OfferPage{.offer = false, .percentOff = 0, .firstCharge = 4, .renewal = 0, .currency = "USD"});

  Case("an offer the server answered, but not active (expired or redeemed): the regular year");
  {
    OfferView expired = ActiveOffer();
    expired.active = false;
    Expect(OfferPageFor(expired, standard),
           OfferPage{.offer = false, .percentOff = 0, .firstCharge = 40, .renewal = 0, .currency = "USD"});
  }

  Case("an active offer: its percent off, its first year, then the regular year");
  Expect(OfferPageFor(ActiveOffer(), standard),
         OfferPage{.offer = true, .percentOff = 25, .firstCharge = 30, .renewal = 40, .currency = "USD"});

  Case("an active offer with no regular price: the tier's renewal, never a default's");
  {
    OfferView offer = ActiveOffer();
    offer.regularYear = 0;
    offer.firstYear = 3;
    Expect(OfferPageFor(offer, regional),
           OfferPage{.offer = true, .percentOff = 25, .firstCharge = 3, .renewal = 4, .currency = "USD"});
  }

  Case("an active offer in its own currency");
  {
    OfferView offer = ActiveOffer();
    offer.currency = "EUR";
    if (OfferPageFor(offer, standard).currency != "EUR") Fail("the offer's currency is not the page's");
  }

  Case("the page's money in the tier's form: the billed yearly price with no offer");
  if (urnw::FormatMoney(OfferPageFor(OfferView{}, standard).firstCharge, "USD") != "$40" ||
      urnw::FormatMoney(OfferPageFor(OfferView{}, regional).firstCharge, "USD") != "$4") {
    Fail("the regular year does not print as $40 and $4");
  }

  Case("a yes to the question before a year paid without its trial: for its own price and offer alone");
  {
    const auto asked = [](const OfferPage& page) {
      const double renewal = page.offer ? page.renewal : page.firstCharge;
      return std::optional(PayNowQuestion{page.firstCharge, renewal, page.firstCharge < renewal});
    };
    const std::optional<PayNowQuestion> none;
    const auto regular = asked(OfferPageFor(OfferView{}, standard));
    const auto offered = asked(OfferPageFor(ActiveOffer(), standard));
    OfferView dearer = ActiveOffer();
    dearer.regularYear = 45;
    if (!urnw::PayNowYesCounts(regular, regular) || !urnw::PayNowYesCounts(offered, offered)) {
      Fail("the price the question named is not agreed");
    }
    if (urnw::PayNowYesCounts(offered, regular)) Fail("$30 with the offer is a yes to $40 without it");
    if (urnw::PayNowYesCounts(regular, offered)) Fail("$40 without the offer is a yes to the offer");
    if (urnw::PayNowYesCounts(regular, asked(OfferPageFor(OfferView{}, regional)))) Fail("$40 is a yes to $4");
    if (urnw::PayNowYesCounts(offered, asked(OfferPageFor(dearer, standard)))) Fail("the later years' price is not in the yes");
    if (urnw::PayNowYesCounts(regular, none)) Fail("a yes counts with nothing to ask any more");
    if (urnw::PayNowYesCounts(none, regular)) Fail("a yes counts without a question");
  }

  std::cout << gCases << " cases, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
