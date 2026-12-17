// The out-of-data upsell and the data and plan alerts (owner, 2026-12-15:
// "When people run out of data, we want them to subscribe first, then if they
// are already subscribed, buy data packs"; the monetize spec's D1 to D4):
//
//   - A free network out of data (the out-of-balance gate, which never holds a
//     Pro plan) is offered Pro first: the welcome offer, issued at that moment
//     from the out_of_data surface when the network never had one, shown while
//     it can be redeemed, and the regular trial otherwise. Never data packs.
//   - A Pro network out of data (the server's data-limit refusal, a paying
//     account's) is offered data: Buy data on ur.io and Redeem a data code.
//   - Low data, free networks only: a fifth or less of the day's free data
//     left. A notice on the connect column with Get Pro, the D2 offer.
//   - Pro ending, a year of Pro that will not renew on its own (a year paid
//     once in a coin, a gift, a manual grant, a yearly window with auto-renew
//     off): a notice from 14 days before its end, with Renew.
//   - Each alert may also post the tray's notification, at most once a UTC
//     day for low data and once per end for Pro ending, while the Settings
//     switch "Data and plan alerts" (on by default) is on and Windows lets the
//     app's notifications show. The switch governs the notifications only;
//     turned off, it also takes down the ones showing.
//   - Every day here is a UTC day (the monetize spec's P10): the notification's
//     once a day, a notice's close, and the alert.*.shown events' once a day.
//
// This app is sold outside any store (an unpackaged MSI and a portable build;
// app/STORE.md is research toward a listing, never a build, and even a listing
// may sell through its own payment system), so the Pro path always links out
// to buy data (D1).
//
// Pure and header-only, free of Windows and sdk headers: tools/data-plan-alerts-
// tests.cpp runs it on any host. The window and the controller only feed it
// facts and show what it decides.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace urnw::planalerts {

// ---- D1: where data is bought -------------------------------------------------

inline constexpr const wchar_t* kBuyDataUrl = L"https://ur.io/buy-data";

// ---- the client events (POST /client/events) ----------------------------------
// The sdk has no constructors for these yet, so ClientEventQueue::AddNamed hands
// them to its queue by name. A server that does not know a name answers it in
// its rejected list, for that event alone: the rest of the batch is stored and
// nothing waits on the answer.

inline constexpr const char* kEventUpsellShown = "upsell.out_of_data.shown";
inline constexpr const char* kEventUpsellTapped = "upsell.out_of_data.tapped";
inline constexpr const char* kEventDataLowShown = "alert.data_low.shown";
inline constexpr const char* kEventProEndingShown = "alert.pro_ending.shown";
// the upsell events' props
inline constexpr const char* kPlanFree = "free";
inline constexpr const char* kPlanPro = "pro";
inline constexpr const char* kOfferWelcome = "welcome";
inline constexpr const char* kOfferTrial = "trial";
inline constexpr const char* kOfferData = "data";

// ---- D2: a free network out of data --------------------------------------------

// The welcome offer's surface for this moment (POST /onboarding/offer/issue
// surface, and the offer page's offer.screen.shown surface). The sdk has no
// constant for it yet. A server before it answers "Unknown surface", which
// reads as no offer: the regular trial.
inline constexpr const char* kOfferSurfaceOutOfData = "out_of_data";

// Whether the welcome offer can be redeemed now: the server answered it active
// and its deadline, which must parse, is still ahead (the sdk's
// OnboardingOffer.IsRedeemableAt: an answer kept past the deadline still reads
// active).
constexpr bool OfferEligible(bool active, std::optional<int64_t> expiresAtUnix, int64_t nowUnix) {
  return active && expiresAtUnix.has_value() && nowUnix < *expiresAtUnix;
}

enum class UpsellRoute {
  // the welcome offer's page
  WelcomeOffer,
  // the network never had the offer: issue it from out_of_data, then route again
  IssueOffer,
  // the regular trial at the regular price (the upgrade sheet)
  Trial,
};

// `issued`: the plan response carried the network's offer, in any state, or an
// issue answered with one. `issueTried`: this app asked to issue it this
// session, answered or not. An offer issued once is never issued again: an
// expired, redeemed, refused or held-out one, or a failed call, is the trial.
constexpr UpsellRoute OutOfDataRoute(bool issued, bool eligible, bool issueTried) {
  if (eligible) return UpsellRoute::WelcomeOffer;
  if (!issued && !issueTried) return UpsellRoute::IssueOffer;
  return UpsellRoute::Trial;
}

// How long an upsell the user asked for waits on the issue's answer before it
// opens the trial (the monetize spec's P2, the same 4 s on every app). The
// answer that comes later still publishes the offer to the plan surfaces; it
// opens nothing more.
inline constexpr int64_t kOfferIssueWaitMillis = 4'000;

// ---- D3: a Pro network out of data --------------------------------------------

// The out-of-data banner offers data (Buy data, Redeem a data code) at a paying
// account's data limit, where it offers no Pro (balance::BannerOffersUpgrade).
constexpr bool BannerOffersData(bool dataLimit) { return dataLimit; }

// Buy data while a tunnel runs or connects (owner, 2026-12-15, the D3
// addendum): at the data limit the tunnel holds all traffic, so ur.io could
// not load. Buy data disconnects first, says so
// (out_of_data_buy_data_disconnect_note), and opens the page once nothing is
// up, or at the cap, whichever comes first; with nothing up it opens at once.
// The kill switch changes nothing here: it blocks this machine only after an
// unexpected drop, and a user's Disconnect lifts it (Service/TunnelController.h),
// so the page loads after this disconnect too (D3 addendum 2 is scoped to the
// platforms where it would not).
// `tunnelUp` is the connect button's own question (ConnectActionIsDisconnect):
// the sdk connecting or connected, or the machine still captured.
constexpr bool BuyDataDisconnectsFirst(bool tunnelUp) { return tunnelUp; }

inline constexpr int64_t kBuyDataPollMillis = 250;
inline constexpr int64_t kBuyDataDisconnectCapMillis = 10'000;

constexpr bool BuyDataOpensNow(bool tunnelUp, int64_t waitedMillis) {
  return !tunnelUp || kBuyDataDisconnectCapMillis <= waitedMillis;
}

// The upsell events' offer prop for a free network.
constexpr const char* FreeOfferProp(bool eligible) { return eligible ? kOfferWelcome : kOfferTrial; }

// ---- D4: low data, free networks only -----------------------------------------

// Low is no more than this part of the day's start balance left.
inline constexpr int64_t kLowDataPercent = 20;

// `start` and `available` are the plan response's start_balance_byte_count and
// balance_byte_count, as the usage bar reads them. Nothing left is the
// out-of-data notice's, not this one's.
constexpr bool DataLow(bool loaded, bool pro, int64_t start, int64_t available) {
  return loaded && !pro && 0 < start && 0 < available && available * 100 <= start * kLowDataPercent;
}

// The sdk's low-data warning (LowDataWarningForBalance, a tenth or 1 GiB left
// on any plan; owner 2026-11-28) shows for a Pro plan only: a free plan's low
// data is this notice's, which comes first at a fifth, so one thing never has
// two notices.
constexpr bool SdkLowDataWarningShows(bool pro) { return pro; }

// The UTC day of `unixSeconds`, as a count of days since the epoch: the
// low-data notification's once-a-day key, how long a closed notice stays
// closed, and the alert.*.shown events' once a day (P10: UTC on every app).
constexpr int64_t UtcDay(int64_t unixSeconds) {
  return 0 <= unixSeconds ? unixSeconds / 86400 : -((-unixSeconds + 86399) / 86400);
}

// The notice shows while the balance is low, unless it was closed today.
constexpr bool DataLowNoticeShows(bool low, std::optional<int64_t> closedDay, int64_t today) {
  return low && closedDay != today;
}

// A notice's alert.*.shown event (alert.data_low.shown, alert.pro_ending.shown)
// counts once a UTC day per kind, for the notice in the window only, never the
// tray's notification (P14): `countedDay` is the day it last counted.
constexpr bool AlertShownCounts(std::optional<int64_t> countedDay, int64_t today) { return countedDay != today; }

// The tray's notification for low data: at most once a UTC day, with the
// switch on and notifications allowed, while the window is out of sight (in
// front, the notice says it).
constexpr bool DataLowNotifies(bool low, bool alertsOn, bool permitted, bool inBackground, int64_t today,
                               std::optional<int64_t> notifiedDay) {
  return low && alertsOn && permitted && inBackground && notifiedDay != today;
}

// ---- D4: Pro ending, a Pro that will not renew ---------------------------------

inline constexpr int64_t kProEndingLeadSeconds = 14 * 86400;

// One store's window of Pro (GET /subscription/details, the sdk's
// SubscriptionDetail).
struct ProWindow {
  std::string store;
  // end_time, unix seconds; nullopt when it did not parse
  std::optional<int64_t> endUnix;
  bool autoRenew = false;
  bool autoRenewKnown = false;
  bool cancelAtPeriodEnd = false;
  // cadence: "yearly", "monthly", or "" for one with none (a gift, a grant)
  std::string cadence;
  // in a store's free trial (SubscriptionDetail.trial)
  bool inTrial = false;

  bool operator==(const ProWindow&) const = default;
};

// SubscriptionDetail.cadence for a monthly plan (the sdk's
// SubscriptionCadenceMonthly).
inline constexpr const char* kCadenceMonthly = "monthly";

// The stores whose subscription is managed in the store that bills it (Stripe's
// billing portal, the App Store, Google Play): Renew opens it there (P9).
//
// Renewal unknown (auto_renew_known false) counts as renewing for every store,
// gamma included (P5): the server answers auto_renew false outright for a
// gift, a grant, a coin's year and x402, so unknown only ever comes from a
// store lookup that failed, and a subscription that renews is never told it
// ends on a guess.
//
// A coin's year (solana, monero, zcash, bittensor, bitcoin, ethereum) ends
// with its window's end_time, the end of the 30-day grace after the paid year
// (the plan response's crypto_term.grace_end_time), never the paid year's end
// (owner, 2026-12-15): the server's own Pro ending notices go 14 and 2 days
// before the grace's end, and a renewal starts its new year on the day it is
// paid, so a notice before the paid year's end would have the year renewed
// early and its last days lost. The crypto year's renewal notice shows "from
// term_end_time until grace_end_time, never before" (crypto_pay_controller).
inline bool StoreManagesRenewal(std::string_view store) {
  return store == "stripe" || store == "apple" || store == "google";
}

// A family member's Pro from the organizer's App Store subscription: the
// member is billed nothing, so its lookup answers no renewal, but it renews
// with the organizer's. Never told it ends.
inline bool StoreSharedByFamily(std::string_view store) { return store == "apple_family"; }

// The stores of a year paid once in a coin.
inline bool CoinStore(std::string_view store) {
  return store == "solana" || store == "monero" || store == "zcash" || store == "bittensor" ||
         store == "bitcoin" || store == "ethereum";
}

inline bool WindowRenews(const ProWindow& window) {
  if (StoreSharedByFamily(window.store)) return true;
  if (window.cancelAtPeriodEnd) return false;
  return !window.autoRenewKnown || window.autoRenew;
}

// When a year of Pro that will not renew ends (P21, the rule of every app):
// nullopt when any current window (one that has not ended at `nowUnix`; an
// end that did not parse counts as current) renews, since Pro goes on, or is
// in a store's free trial (the trial's own line speaks for it), and when what
// ends last is a monthly plan (the words are "your year of Pro", P6); else the
// latest end of the current windows and of the crypto term's grace (the plan
// response's crypto_term.grace_end_time, which the caller passes only when it
// can stand alone). A coin's window ends with its grace, as its end_time says.
// On a tie a yearly window decides.
inline std::optional<int64_t> NonRenewingProEnd(const std::vector<ProWindow>& windows,
                                                std::optional<int64_t> cryptoGraceEnd, int64_t nowUnix) {
  // a grace already over is no end to come
  std::optional<int64_t> end = cryptoGraceEnd && nowUnix < *cryptoGraceEnd ? cryptoGraceEnd : std::nullopt;
  // the crypto term is a year
  bool yearly = end.has_value();
  for (const ProWindow& window : windows) {
    // an ended window holds nothing back, renewing or not
    if (window.endUnix && *window.endUnix <= nowUnix) continue;
    if (WindowRenews(window) || window.inTrial) return std::nullopt;
    if (!window.endUnix) continue;
    const bool windowYearly = window.cadence != kCadenceMonthly;
    if (!end || *end < *window.endUnix) {
      end = window.endUnix;
      yearly = windowYearly;
    } else if (*end == *window.endUnix) {
      yearly = yearly || windowYearly;
    }
  }
  if (!yearly) return std::nullopt;
  return end;
}

// The Pro that ends (NonRenewingProEnd's end) is a coin's year: its end is a
// coin window's, or the crypto term's grace standing alone. A gift, manual or
// store window that ends later is not, nor one that ends at the same moment:
// on a tie the window that is not a coin's decides, so it keeps its
// notification (as on Linux).
inline bool ProEndIsCoinYear(const std::vector<ProWindow>& windows, std::optional<int64_t> cryptoGraceEnd,
                             std::optional<int64_t> end) {
  if (!end) return false;
  bool coin = cryptoGraceEnd == end;
  for (const ProWindow& window : windows) {
    if (window.endUnix != end) continue;
    if (!CoinStore(window.store)) return false;
    coin = true;
  }
  return coin;
}

// The crypto term stands alone only when the details are read, or the plan's
// store is the coins': an older term beside a renewing subscription is not the
// end of Pro.
constexpr bool CryptoTermStandsAlone(bool detailsRead, bool cryptoStore) { return detailsRead || cryptoStore; }

// Pro ending is due from 14 days before the end until the end, on a Pro plan.
// A coin's year (`coinYear`) is never asked to renew before its paid term
// ends (`termEnd`, the plan response's crypto_term.term_end_time; P8): its 14
// days are the last of its grace, and with no term read there is no crypto
// prompt at all.
constexpr bool ProEndingDue(bool pro, bool guest, std::optional<int64_t> end, bool coinYear,
                            std::optional<int64_t> termEnd, int64_t nowUnix) {
  if (!pro || guest || !end.has_value() || *end <= nowUnix || kProEndingLeadSeconds < *end - nowUnix) {
    return false;
  }
  return !coinYear || (termEnd.has_value() && *termEnd <= nowUnix);
}

// The notice in the window while Pro ending is due, unless it was closed
// today (`closedDay`, a UTC day; P10). One renewal notice per screen (P15):
// the crypto year's own renewal notice (crypto_term_ended_notice) is on
// Account's plan pane, never on Connect, where this notice is, so it holds
// nothing back here.
constexpr bool ProEndingShows(bool due, std::optional<int64_t> closedDay, int64_t today) {
  return due && closedDay != today;
}

// The stores whose Pro ending may post the tray's notification (P7): a gift, a
// manual grant, and a store subscription with auto-renew off (Google Play, the
// App Store, Stripe, and gamma, which renews by default). A coin's year never:
// its renewal notice is never a system notification, and the server emails 14
// and 2 days before its grace ends (mmm/ZCASH-CONTRACT.md §6.2). x402 and any
// store no one has decided on post none. The notice shows for all of them.
inline bool StoreEndNotifies(std::string_view store) {
  return store == "gift" || store == "manual" || store == "google" || store == "apple" || store == "stripe" ||
         store == "gamma";
}

// The Pro that ends at `end` (NonRenewingProEnd's) may post the notification:
// a window that ends then is of a store that notifies. The crypto term's grace
// alone never does.
inline bool ProEndNotifies(const std::vector<ProWindow>& windows, std::optional<int64_t> end) {
  if (!end) return false;
  for (const ProWindow& window : windows) {
    if (window.endUnix == end && StoreEndNotifies(window.store)) return true;
  }
  return false;
}

// The tray's notification for Pro ending: once per end, at the first reading
// inside the 14 days, with the switch on and notifications allowed, for a
// store that notifies (`storeNotifies`, ProEndNotifies); the window in front
// does not hold it back (a Pro plan's balance is read as the window comes
// forward).
constexpr bool ProEndingNotifies(bool due, bool storeNotifies, bool alertsOn, bool permitted, int64_t end,
                                 std::optional<int64_t> notifiedEnd) {
  return due && storeNotifies && alertsOn && permitted && notifiedEnd != end;
}

// Renew on the Pro ending notice (P9): a Pro paid once (a coin's year, a gift,
// a manual grant) and gamma are bought again in the upgrade sheet, as the
// crypto year's Renew; a store subscription switched off (Stripe, the App
// Store, Google Play) is renewed where it is managed, Account's plan pane,
// never with a second purchase beside it.
inline bool RenewBuysAgain(const std::vector<ProWindow>& windows) {
  for (const ProWindow& window : windows) {
    if (StoreManagesRenewal(window.store)) return false;
  }
  return true;
}

// How often a Pro plan's details are read again while the app runs.
inline constexpr int64_t kDetailsRefreshMillis = 12LL * 60 * 60 * 1000;

constexpr bool DetailsDue(bool pro, bool guest, std::optional<int64_t> readAtMillis, int64_t nowMillis) {
  return pro && !guest && (!readAtMillis || kDetailsRefreshMillis <= nowMillis - *readAtMillis);
}

}  // namespace urnw::planalerts
