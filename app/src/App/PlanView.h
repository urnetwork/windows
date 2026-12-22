// What the Account plan card shows for the plan the sdk decides
// (urnet::SubscriptionProTracker: getShownPlan, getLastReadFailed). Pro and
// Free are the server's answer once a balance has loaded (Pro also by the
// stored jwt's claim before it answers). Until the server answers the plan is
// unknown, and the card says so instead of "Free": Loading while the first
// balance read is on its way, Something went wrong with Try again once a read
// failed. Every plan but Pro offers the upgrade, one still being read or whose
// read failed too: buying never waits for a read (owner, 2026-12-22). In December
// 2025 the balance read failed under database load and the apps showed paying
// networks Free with the upgrade (support inbox 4074). The balance figures
// under the plan follow the same decision (FigureFor).
//
// Header-only and WinRT-free: tools/plan-view-tests.cpp runs it.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::planview {

// What the card can show: the server's answer, or the two states of a plan
// it has not answered yet.
enum class PlanView {
  Pro,
  Free,
  // unknown: the first balance read of the session is on its way
  Loading,
  // unknown: a read failed and none has loaded since
  Failed,
};

// The sdk's plan values (urnet::ShownPlanPro, ShownPlanFree,
// ShownPlanUnknown; SubscriptionBalance.cpp asserts they match).
inline constexpr std::string_view kShownPlanPro = "pro";
inline constexpr std::string_view kShownPlanFree = "free";
inline constexpr std::string_view kShownPlanUnknown = "unknown";

// The card's view of the sdk's decision: `shownPlan` is its getShownPlan and
// `lastReadFailed` its getLastReadFailed; any value but Pro and Free is unknown.
constexpr PlanView PlanViewFor(std::string_view shownPlan, bool lastReadFailed) {
  if (shownPlan == kShownPlanPro) return PlanView::Pro;
  if (shownPlan == kShownPlanFree) return PlanView::Free;
  return lastReadFailed ? PlanView::Failed : PlanView::Loading;
}

// What the card's value says, as a localization key: Guest for a guest
// network whatever its plan (its card offers creating an account instead).
constexpr std::string_view PlanValueKey(PlanView planView, bool guest) {
  if (guest) return "guest";
  switch (planView) {
    case PlanView::Pro:
      return "supporter";
    case PlanView::Free:
      return "free";
    case PlanView::Failed:
      return "something_went_wrong";
    case PlanView::Loading:
      break;
  }
  return "loading";
}

// Try again beside the plan value: a read failed and the server has not
// answered since.
constexpr bool OffersRetry(PlanView planView, bool guest) {
  return !guest && planView == PlanView::Failed;
}

// The plan card's Get Pro and the wallet's checkout: every plan but Pro, also
// while the plan is unknown, since a slow or failed read never keeps anyone
// from paying (owner, 2026-12-22). `signsInFirst`: a guest whose payment the
// server refuses (GuestConversion.h GuestSignsInFirst) creates an account
// first. What someone with Pro can buy is the sdk's quiet button beside the
// plan (SubscriptionState.h ShowsBuyMorePro), on the Account plan card alone.
constexpr bool OffersUpgrade(PlanView planView, bool signsInFirst) {
  return !signsInFirst && planView != PlanView::Pro;
}

// Under the usage bar, rows carry the figures: the daily balance, then Used,
// Pending and Available. Before a balance snapshot has landed none of them has
// a figure, so each shows its state instead of an invented "0 B": Loading
// while the read is on its way, and the failure once it failed or ran past its
// deadline (BalanceReadGate.h), with the plan value's Try again. The figures
// printed "0 B" before any balance, and a read whose answer never came back
// kept them there for the session (monitor alert 213, found on linux).
enum class FigureView {
  Figure,     // the snapshot's figure
  Loading,    // no snapshot yet, and the read is on its way
  Failed,     // no snapshot, and the last read failed: Try again
  NoSession,  // no snapshot, and no session to ask with
};

// `lastReadFailed` is the sdk's getLastReadFailed, as for the plan value: a
// read failed, or ran past its deadline, and none has loaded since. A snapshot
// that landed stays the figure through a later failure, as the plan does.
constexpr FigureView FigureFor(bool snapshotLoaded, bool lastReadFailed, bool canCallApi) {
  if (snapshotLoaded) return FigureView::Figure;
  if (!canCallApi) return FigureView::NoSession;
  return lastReadFailed ? FigureView::Failed : FigureView::Loading;
}

// Try again beside the plan value: the plan shows a failed read (OffersRetry),
// or the figures do. A Pro claim reads Pro before the server answers and a
// guest's plan reads Guest, so their failed first read shows only in the
// figures; the one Try again reads the balance again for both.
constexpr bool OffersBalanceRetry(PlanView planView, FigureView figureView, bool guest) {
  return OffersRetry(planView, guest) || figureView == FigureView::Failed;
}

}  // namespace urnw::planview
