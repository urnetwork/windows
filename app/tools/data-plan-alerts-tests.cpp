// Executable spec for the out-of-data upsell and the data and plan alerts
// (App/DataPlanAlerts.h, owner 2026-12-15, the monetize spec's D1 to D4): where
// a free network out of data is sent (the welcome offer, issued first when it
// never was, else the trial), when the low data and Pro ending notices show and
// when their notifications go out, and which Pro does not renew. Run on any
// host with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App data-plan-alerts-tests.cpp -o /tmp/data-plan-alerts-tests && /tmp/data-plan-alerts-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "DataPlanAlerts.h"

using namespace urnw::planalerts;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

constexpr int64_t kDay = 86400;
constexpr int64_t kNow = 1'800'000'000;  // a fixed moment in 2027

// D1: this app is sold outside any store, so it links out to buy data.
void TestBuyDataLinksOut() {
  Check(std::wstring(kBuyDataUrl) == L"https://ur.io/buy-data", "buy data: ur.io/buy-data");
  Check(BannerOffersData(true) && !BannerOffersData(false), "buy data: a data limit's banner, never a free one's");

  // the D3 addendum: a tunnel up at the data limit holds all traffic, so Buy
  // data disconnects first and opens the page once nothing is up, or at the cap
  Check(BuyDataDisconnectsFirst(true), "buy data: disconnects first while a tunnel is up");
  Check(!BuyDataDisconnectsFirst(false), "buy data: with nothing up, the page at once");
  Check(BuyDataOpensNow(false, 0), "buy data: opens once the tunnel is down");
  Check(!BuyDataOpensNow(true, kBuyDataPollMillis), "buy data: waits while the tunnel is still up");
  Check(!BuyDataOpensNow(true, kBuyDataDisconnectCapMillis - 1), "buy data: waits up to the cap");
  Check(BuyDataOpensNow(true, kBuyDataDisconnectCapMillis), "buy data: opens at the cap regardless");
  Check(0 < kBuyDataPollMillis && kBuyDataPollMillis < kBuyDataDisconnectCapMillis,
        "buy data: polls inside the cap");
}

// D2: the welcome offer while it can be redeemed, issued first when the network
// never had one, and the regular trial otherwise; one issue a session.
void TestOutOfDataRoute() {
  Check(OfferEligible(true, kNow + 60, kNow), "offer: active and before its deadline");
  Check(!OfferEligible(true, kNow, kNow), "offer: at its deadline it is over");
  Check(!OfferEligible(true, std::nullopt, kNow), "offer: a deadline that did not parse is not eligible");
  Check(!OfferEligible(false, kNow + 60, kNow), "offer: expired, redeemed or refused is not eligible");

  Check(OutOfDataRoute(true, true, false) == UpsellRoute::WelcomeOffer, "route: an eligible offer shows");
  Check(OutOfDataRoute(true, true, true) == UpsellRoute::WelcomeOffer,
        "route: an offer an issue just answered shows");
  Check(OutOfDataRoute(false, false, false) == UpsellRoute::IssueOffer, "route: never issued is issued now");
  Check(OutOfDataRoute(false, false, true) == UpsellRoute::Trial,
        "route: an issue that failed or was refused is the trial, never asked again");
  Check(OutOfDataRoute(true, false, false) == UpsellRoute::Trial,
        "route: an offer issued once and no longer eligible is the trial, never issued again");
  Check(std::string(kOfferSurfaceOutOfData) == "out_of_data", "route: the issue's surface");
  Check(std::string(FreeOfferProp(true)) == "welcome" && std::string(FreeOfferProp(false)) == "trial",
        "route: the events' offer prop");
  // P2: one wait on every app, then the trial
  Check(kOfferIssueWaitMillis == 4'000, "route: the upsell waits 4 s on the issue, then the trial");
}

// D4: low data is a fifth or less of the day's start balance left, on a free
// plan only, with something left (nothing left is the out-of-data banner's).
void TestDataLow() {
  const int64_t start = 1000;
  Check(DataLow(true, false, start, 200), "low: a fifth left is low");
  Check(DataLow(true, false, start, 1), "low: a byte left is low");
  Check(!DataLow(true, false, start, 201), "low: more than a fifth is not");
  Check(!DataLow(true, false, start, 0), "low: nothing left is the out-of-data banner's");
  Check(!DataLow(true, true, start, 100), "low: never a Pro plan's");
  Check(!DataLow(false, false, start, 100), "low: not before the balance loads");
  Check(!DataLow(true, false, 0, 0), "low: no start balance is not low");
  // the sdk's own warning is a Pro plan's alone now
  Check(SdkLowDataWarningShows(true) && !SdkLowDataWarningShows(false), "low: the sdk's warning shows for Pro only");
}

// The notice shows until closed for the day; the notification goes out once a
// UTC day, with the switch on, notifications allowed and the window away.
void TestDataLowOnceADay() {
  const int64_t today = UtcDay(kNow);
  Check(UtcDay(kNow) == kNow / kDay, "day: UTC days");
  Check(UtcDay(-1) == -1, "day: before the epoch counts down");
  // P10: the day turns at 00:00 UTC, wherever the machine is
  const int64_t midnight = (kNow / kDay + 1) * kDay;
  Check(UtcDay(midnight - 1) == today && UtcDay(midnight) == today + 1, "day: turns at UTC midnight");

  // P14: each notice's shown event once a UTC day
  Check(AlertShownCounts(std::nullopt, today), "event: the first showing counts");
  Check(!AlertShownCounts(today, today), "event: once a UTC day");
  Check(AlertShownCounts(today - 1, today), "event: again the next UTC day");

  Check(DataLowNoticeShows(true, std::nullopt, today), "notice: low shows");
  Check(!DataLowNoticeShows(true, today, today), "notice: closed today stays closed");
  Check(DataLowNoticeShows(true, today - 1, today), "notice: closed yesterday shows again");
  Check(!DataLowNoticeShows(false, std::nullopt, today), "notice: not low, no notice");

  Check(DataLowNotifies(true, true, true, true, today, std::nullopt), "notify: low, on, allowed, away");
  Check(!DataLowNotifies(true, true, true, true, today, today), "notify: once a day");
  Check(DataLowNotifies(true, true, true, true, today, today - 1), "notify: again the next day");
  Check(!DataLowNotifies(true, false, true, true, today, std::nullopt), "notify: the switch off governs it");
  Check(!DataLowNotifies(true, true, false, true, today, std::nullopt),
        "notify: never without notifications allowed (nothing is asked)");
  Check(!DataLowNotifies(true, true, true, false, today, std::nullopt), "notify: the window in front says it");
  Check(!DataLowNotifies(false, true, true, true, today, std::nullopt), "notify: not low, no notification");
}

ProWindow Window(std::string store, std::optional<int64_t> end, bool autoRenew, bool known, bool cancel = false,
                 std::string cadence = "yearly", bool inTrial = false) {
  return ProWindow{.store = std::move(store),
                   .endUnix = end,
                   .autoRenew = autoRenew,
                   .autoRenewKnown = known,
                   .cancelAtPeriodEnd = cancel,
                   .cadence = std::move(cadence),
                   .inTrial = inTrial};
}

// D4: Pro ending is a year of Pro that will not renew on its own: a coin's
// year, a gift, a manual grant, or a yearly window with auto-renew off. One
// that renews, or whose renewal is unknown, is never told it ends; neither
// is a monthly plan or a store's free trial (P5, P6).
void TestNonRenewingPro() {
  const int64_t end = kNow + 10 * kDay;
  Check(NonRenewingProEnd({Window("stripe", end, true, true)}, std::nullopt, kNow) == std::nullopt,
        "renew: Stripe renewing goes on");
  Check(NonRenewingProEnd({Window("stripe", end, false, false)}, std::nullopt, kNow) == std::nullopt,
        "renew: a store lookup that failed is taken to renew");
  // P5: unknown is renewing for every store, gamma included
  for (const char* store : {"gamma", "apple", "google", "gift", "manual", "x402"}) {
    Check(NonRenewingProEnd({Window(store, end, false, false)}, std::nullopt, kNow) == std::nullopt,
          std::string("renew: unknown renewal is renewing: ") + store);
  }
  Check(NonRenewingProEnd({Window("gamma", end, false, true)}, std::nullopt, kNow) == end,
        "renew: gamma with auto-renew off ends");
  // P6: a year of Pro only
  Check(NonRenewingProEnd({Window("stripe", end, false, true, false, "monthly")}, std::nullopt, kNow) == std::nullopt,
        "renew: a monthly plan switched off is not a year that ends");
  Check(NonRenewingProEnd({Window("apple", end, false, true, false, "yearly", true)}, std::nullopt, kNow) == std::nullopt,
        "renew: a store's free trial is the trial's line, never Pro ending");
  Check(NonRenewingProEnd({Window("gift", end, false, true, false, ""), Window("apple", end - kDay, false, true,
                                                                               false, "yearly", true)},
                          std::nullopt, kNow) == std::nullopt,
        "renew: any window in a trial holds it back");
  Check(NonRenewingProEnd({Window("gift", end + kDay, false, true, false, ""),
                           Window("stripe", end, false, true, false, "monthly")},
                          std::nullopt, kNow) == end + kDay,
        "renew: a gift's year that ends after a monthly plan ends");
  Check(NonRenewingProEnd({Window("gift", end, false, true, false, ""),
                           Window("stripe", end + kDay, false, true, false, "monthly")},
                          std::nullopt, kNow) == std::nullopt,
        "renew: a monthly plan that ends last is not a year that ends");
  Check(NonRenewingProEnd({Window("stripe", end, false, true, false, "monthly"),
                           Window("manual", end, false, true, false, "")},
                          std::nullopt, kNow) == end,
        "renew: on a tie a year decides");
  Check(NonRenewingProEnd({Window("stripe", end, false, true, false, "monthly")}, end, kNow) == end,
        "renew: on a tie with the crypto term's grace, the term's year decides");
  Check(NonRenewingProEnd({Window("stripe", end, true, true, true)}, std::nullopt, kNow) == end,
        "renew: Stripe canceled at the period's end ends");
  Check(NonRenewingProEnd({Window("apple", end, false, true)}, std::nullopt, kNow) == end,
        "renew: the App Store with auto-renew off ends");
  Check(NonRenewingProEnd({Window("apple_family", end, false, true)}, std::nullopt, kNow) == std::nullopt,
        "renew: a family member's Pro renews with the organizer's");
  Check(NonRenewingProEnd({Window("manual", end, false, true)}, std::nullopt, kNow) == end, "renew: a manual grant ends");
  Check(NonRenewingProEnd({Window("gift", end, false, true, false, "")}, std::nullopt, kNow) == end,
        "renew: a gift is paid once");
  // a coin's year ends with its grace, its window's end_time (the paid year
  // ended 30 days before it): the server's notices go 14 and 2 days before it
  const int64_t graceEnd = kNow + 10 * kDay;
  Check(NonRenewingProEnd({Window("solana", graceEnd, false, true)}, std::nullopt, kNow) == graceEnd,
        "renew: USDC on Solana ends with its grace, not its paid year");
  Check(NonRenewingProEnd({Window("monero", graceEnd, false, true)}, graceEnd, kNow) == graceEnd,
        "renew: a coin's window and its term's grace end together");
  Check(NonRenewingProEnd({}, graceEnd, kNow) == graceEnd, "renew: the crypto term's grace alone");
  Check(NonRenewingProEnd({Window("stripe", end, true, true)}, graceEnd, kNow) == std::nullopt,
        "renew: an older crypto term beside a renewing subscription is not the end");
  Check(NonRenewingProEnd({Window("gift", end, false, true), Window("manual", end + kDay, false, true)},
                          std::nullopt, kNow) == end + kDay,
        "renew: Pro ends with its last window");
  // P21: any current window that renews keeps Pro on, whichever ends last
  for (const std::vector<ProWindow>& windows :
       {std::vector<ProWindow>{Window("gift", end, false, true, false, ""), Window("stripe", end - kDay, true, true)},
        std::vector<ProWindow>{Window("apple", end - kDay, true, true), Window("gift", end, false, true, false, "")},
        std::vector<ProWindow>{Window("gift", end + 300 * kDay, false, true, false, ""),
                               Window("google", end, false, false)}}) {
    Check(NonRenewingProEnd(windows, std::nullopt, kNow) == std::nullopt,
          "renew: a gift year beside a renewing subscription is not the end of Pro");
  }
  // an ended window holds nothing back, renewing or not
  Check(NonRenewingProEnd({Window("stripe", kNow - kDay, true, true), Window("gift", end, false, true, false, "")},
                          std::nullopt, kNow) == end,
        "renew: a renewing window that already ended does not hide a current gift's end");
  Check(NonRenewingProEnd({Window("gift", kNow, false, true, false, "")}, std::nullopt, kNow) == std::nullopt,
        "renew: a window ended now is over");
  Check(NonRenewingProEnd({Window("stripe", std::nullopt, true, true), Window("gift", end, false, true, false, "")},
                          std::nullopt, kNow) == std::nullopt,
        "renew: a renewing window whose end did not parse counts as current");
  Check(NonRenewingProEnd({}, kNow - kDay, kNow) == std::nullopt, "renew: a crypto grace already over is no end");
  Check(CryptoTermStandsAlone(true, false) && CryptoTermStandsAlone(false, true) &&
            !CryptoTermStandsAlone(false, false),
        "renew: the term stands alone once the details are read, or on the coins' store");
  Check(RenewBuysAgain({Window("gift", end, false, true)}) && RenewBuysAgain({}),
        "renew: a Pro paid once is bought again");
  Check(!RenewBuysAgain({Window("stripe", end, true, true, true)}),
        "renew: a store subscription switched off is renewed where it is managed");
  // P9: Stripe, the App Store and Google Play are managed there; gamma, a
  // grant and a coin's year are bought again
  for (const char* store : {"apple", "google"}) {
    Check(!RenewBuysAgain({Window(store, end, false, true)}), std::string("renew: managed in the store: ") + store);
  }
  for (const char* store : {"gamma", "manual", "zcash"}) {
    Check(RenewBuysAgain({Window(store, end, false, true)}), std::string("renew: bought again: ") + store);
  }
}

// Due from 14 days before the end until the end (a coin's year not before its
// paid term ends); the notice while due, unless closed today; the
// notification once per end, for the stores that notify.
void TestProEnding() {
  Check(ProEndingDue(true, false, kNow + 14 * kDay, false, std::nullopt, kNow), "ending: 14 days before");
  Check(!ProEndingDue(true, false, kNow + 14 * kDay + 1, false, std::nullopt, kNow),
        "ending: not before the 14 days");
  Check(!ProEndingDue(true, false, kNow, false, std::nullopt, kNow), "ending: over at the end");
  Check(!ProEndingDue(false, false, kNow + kDay, false, std::nullopt, kNow), "ending: a Pro plan's only");
  Check(!ProEndingDue(true, true, kNow + kDay, false, std::nullopt, kNow), "ending: never a guest's");
  Check(!ProEndingDue(true, false, std::nullopt, false, std::nullopt, kNow), "ending: no end, no notice");
  // a coin's year (P8): never before its paid term ends, and with no term read
  // no crypto prompt at all
  const int64_t termEnd = kNow - 20 * kDay;
  const int64_t graceEnd = termEnd + 30 * kDay;
  Check(ProEndingDue(true, false, graceEnd, true, termEnd, kNow), "ending: a coin's in its grace's last 14 days");
  Check(!ProEndingDue(true, false, graceEnd, true, std::nullopt, kNow),
        "ending: a coin's year with no crypto term read prompts nothing");
  // a short grace, or a late read: inside the 14 days but before the paid
  // term's end
  const int64_t lateTermEnd = kNow + 2 * kDay;
  Check(!ProEndingDue(true, false, kNow + 10 * kDay, true, lateTermEnd, kNow),
        "ending: never before a coin's paid term ends");
  Check(ProEndingDue(true, false, kNow + 10 * kDay, true, lateTermEnd, lateTermEnd),
        "ending: a coin's from its paid term's end");
  Check(ProEndingDue(true, false, kNow + 10 * kDay, false, lateTermEnd, kNow),
        "ending: a gift's or a store's is not held to a crypto term");

  // P10, P15: the notice while due, unless closed this UTC day; the crypto
  // year's own notice is on another screen and holds nothing back
  const int64_t today = UtcDay(kNow);
  Check(ProEndingShows(true, std::nullopt, today), "ending: the notice while due");
  Check(!ProEndingShows(true, today, today), "ending: closed today stays closed");
  Check(ProEndingShows(true, today - 1, today), "ending: closed yesterday shows again");
  Check(!ProEndingShows(false, std::nullopt, today), "ending: not before it is due");

  const int64_t end = kNow + 10 * kDay;
  Check(ProEndingNotifies(true, true, true, true, end, std::nullopt), "ending: notifies once");
  Check(!ProEndingNotifies(true, true, true, true, end, end), "ending: not twice for one end");
  Check(ProEndingNotifies(true, true, true, true, end + 365 * kDay, end), "ending: a new end notifies again");
  Check(!ProEndingNotifies(true, true, false, true, end, std::nullopt), "ending: the switch off governs it");
  Check(!ProEndingNotifies(true, true, true, false, end, std::nullopt),
        "ending: never without notifications allowed");
  Check(!ProEndingNotifies(false, true, true, true, end, std::nullopt), "ending: no notice, no notification");
  Check(!ProEndingNotifies(true, false, true, true, end, std::nullopt),
        "ending: never a store that does not notify");

  // P7: which stores' ends notify: gift, manual, the stores and gamma; never
  // a coin's year (the server emails 14 and 2 days before its grace ends),
  // x402, or one no one has decided on
  for (const char* store : {"gift", "manual", "google", "apple", "stripe", "gamma"}) {
    Check(ProEndNotifies({Window(store, end, false, true)}, end), std::string("notify: ") + store);
  }
  for (const char* store : {"solana", "zcash", "monero", "bitcoin", "x402", "coinbase", ""}) {
    Check(!ProEndNotifies({Window(store, end, false, true)}, end), std::string("notify: never ") + store);
  }
  Check(!ProEndNotifies({}, end), "notify: never the crypto term's grace alone");
  Check(ProEndNotifies({Window("zcash", end, false, true), Window("gift", end, false, true)}, end),
        "notify: a gift that ends with a coin's year keeps its notification");
  Check(!ProEndNotifies({Window("gift", end - kDay, false, true), Window("x402", end, false, true)}, end),
        "notify: whose end it is decides, not an earlier window's");
  Check(!ProEndNotifies({Window("gift", end, false, true)}, std::nullopt), "notify: no end, nothing");

  // whose end it is: a coin's year, held to its paid term (P8), or a gift, a
  // manual grant or a store with auto-renew off, which are not
  const int64_t coinEnd = kNow + 10 * kDay;
  const std::vector<ProWindow> coin{Window("solana", coinEnd, false, true)};
  Check(ProEndIsCoinYear(coin, std::nullopt, NonRenewingProEnd(coin, std::nullopt, kNow)), "whose: a coin's window");
  Check(ProEndIsCoinYear({}, coinEnd, NonRenewingProEnd({}, coinEnd, kNow)), "whose: the crypto term's grace alone");
  for (const char* store : {"gift", "manual"}) {
    const std::vector<ProWindow> once{Window(store, coinEnd, false, true)};
    Check(!ProEndIsCoinYear(once, std::nullopt, NonRenewingProEnd(once, std::nullopt, kNow)),
          std::string("whose: not a coin's year: ") + store);
  }
  const std::vector<ProWindow> off{Window("stripe", coinEnd, false, true)};
  Check(!ProEndIsCoinYear(off, std::nullopt, NonRenewingProEnd(off, std::nullopt, kNow)),
        "whose: a store with auto-renew off is not a coin's year");
  const std::vector<ProWindow> giftLater{Window("zcash", coinEnd, false, true),
                                         Window("gift", coinEnd + 30 * kDay, false, true)};
  Check(!ProEndIsCoinYear(giftLater, coinEnd, NonRenewingProEnd(giftLater, coinEnd, kNow)),
        "whose: a gift that ends after a coin's year is the gift's");
  const std::vector<ProWindow> coinLater{Window("gift", coinEnd, false, true),
                                         Window("bitcoin", coinEnd + 30 * kDay, false, true)};
  Check(ProEndIsCoinYear(coinLater, std::nullopt, NonRenewingProEnd(coinLater, std::nullopt, kNow)),
        "whose: a coin's year that ends after a gift is the coin's");
  Check(!ProEndIsCoinYear(coin, std::nullopt, std::nullopt), "whose: no end, no one's");
  // a tie: the window that is not a coin's decides, in either order, and over
  // the crypto term's grace too
  const std::vector<ProWindow> tieCoinFirst{Window("monero", coinEnd, false, true),
                                            Window("gift", coinEnd, false, true)};
  const std::vector<ProWindow> tieGiftFirst{Window("gift", coinEnd, false, true),
                                            Window("monero", coinEnd, false, true)};
  Check(!ProEndIsCoinYear(tieCoinFirst, coinEnd, NonRenewingProEnd(tieCoinFirst, coinEnd, kNow)) &&
            !ProEndIsCoinYear(tieGiftFirst, coinEnd, NonRenewingProEnd(tieGiftFirst, coinEnd, kNow)),
        "whose: a gift that ends with a coin's year is the gift's");
  const std::vector<ProWindow> manualAtGrace{Window("manual", coinEnd, false, true)};
  Check(!ProEndIsCoinYear(manualAtGrace, coinEnd, NonRenewingProEnd(manualAtGrace, coinEnd, kNow)),
        "whose: a manual grant that ends with the crypto term's grace is the grant's");

  Check(DetailsDue(true, false, std::nullopt, 0), "details: read once a session for Pro");
  Check(!DetailsDue(true, false, 1000, 1000 + kDetailsRefreshMillis - 1), "details: not again within 12 hours");
  Check(DetailsDue(true, false, 1000, 1000 + kDetailsRefreshMillis), "details: again after 12 hours");
  Check(!DetailsDue(false, false, std::nullopt, 0) && !DetailsDue(true, true, std::nullopt, 0),
        "details: never for a free plan or a guest");
}

}  // namespace

int main() {
  TestBuyDataLinksOut();
  TestOutOfDataRoute();
  TestDataLow();
  TestDataLowOnceADay();
  TestNonRenewingPro();
  TestProEnding();
  std::cout << (gCases - gFailures) << "/" << gCases << " data and plan alert checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
