// Executable spec for what the Account plan card shows for the sdk's plan
// decision (App/PlanView.h; support inbox 4074). In December 2025 the balance
// read failed under database load and the apps showed paying networks Free,
// with the upgrade: the card read Free whenever the plan was not Pro, before
// the server had answered and after a failed read alike. Now Pro and Free are
// the server's answer (Pro also by the stored jwt's claim before it answers),
// and an unknown plan reads Loading, or Something went wrong with Try again
// once a read failed. The upgrade shows for every plan but Pro, an unknown one
// too: a slow or failed read never keeps anyone from paying (owner, 2026-12-22).
// And the balance figures under it show
// their state, Loading or Something went wrong, until a snapshot has landed,
// never "0 B" (monitor alert 213). The decision itself
// (SubscriptionProTracker) is the sdk's, tested there. Run on any host with a
// C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App plan-view-tests.cpp -o /tmp/plan-view-tests && /tmp/plan-view-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>
#include <string_view>

#include "PlanView.h"

using namespace urnw::planview;

namespace {

// failed and run checks, for the summary line
int gFailures = 0;
int gCases = 0;

// Counts one check, and prints `what` when it does not hold.
void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << std::endl;
  }
}

// The sdk's three plan values, a failed read and a value it does not know.
void TestTheSdksPlanValues() {
  Check(PlanViewFor("pro", false) == PlanView::Pro, "the server's Pro, or a Pro claim");
  Check(PlanViewFor("pro", true) == PlanView::Pro, "a Pro claim stays Pro through a failed read");
  Check(PlanViewFor("free", false) == PlanView::Free, "the server's Free");
  Check(PlanViewFor("free", true) == PlanView::Free,
        "the server's Free stands through a later failed read");
  Check(PlanViewFor("unknown", false) == PlanView::Loading, "the first read on its way");
  Check(PlanViewFor("unknown", true) == PlanView::Failed, "a failed read with no answer since");
  Check(PlanViewFor("", false) == PlanView::Loading, "no plan yet is unknown, not Free");
  Check(PlanViewFor("supporter", true) == PlanView::Failed, "a value it does not know is unknown");
}

// The root cause (support inbox 4074): a paying network whose reads fail, and
// one whose first read is on its way, are never shown Free or offered Upgrade.
void TestAPayingNetworkWhoseReadFailsIsNeverFree() {
  // the card before this change: Pro, else Free, with the upgrade
  const auto valueKeyBefore = [](bool isPro, bool guest) -> std::string_view {
    return guest ? "guest" : isPro ? "supporter" : "free";
  };
  // 2025-12-04: the stored jwt still says Free after the purchase, and every
  // balance read fails
  const PlanView failedPlanView = PlanViewFor("unknown", true);
  Check(valueKeyBefore(false, false) == "free", "control: the old card said Free");
  Check(PlanValueKey(failedPlanView, false) != "free", "a failed read is never shown as Free");
  Check(PlanValueKey(failedPlanView, false) == "something_went_wrong", "it says the read failed");
  Check(OffersRetry(failedPlanView, false), "with Try again");
  Check(OffersUpgrade(failedPlanView, false), "and the upgrade: a failed read never hides it");

  const PlanView loadingPlanView = PlanViewFor("unknown", false);
  Check(PlanValueKey(loadingPlanView, false) == "loading", "a read on its way says Loading");
  Check(!OffersRetry(loadingPlanView, false), "with nothing to retry yet");
  Check(OffersUpgrade(loadingPlanView, false), "and the upgrade: buying never waits for a read");
}

// Pro and Free as the server answered: the card's own upgrade is for Free;
// what someone with Pro can buy is the quiet button (SubscriptionState.h).
void TestTheServersAnswer() {
  Check(PlanValueKey(PlanView::Pro, false) == "supporter", "Pro");
  Check(!OffersUpgrade(PlanView::Pro, false), "Pro has no Get Pro");
  Check(!OffersRetry(PlanView::Pro, false), "Pro has nothing to retry");
  Check(PlanValueKey(PlanView::Free, false) == "free", "Free, once the server says so");
  Check(OffersUpgrade(PlanView::Free, false), "Free offers the upgrade");
  Check(!OffersRetry(PlanView::Free, false), "Free has nothing to retry");
}

// A guest network reads Guest, with no Try again. Where the server refuses its
// payment there is no upgrade either: it creates an account first. A guest that
// can pay has the upgrade as anyone does (GuestConversion.h GuestSignsInFirst).
void TestAGuest() {
  for (const PlanView planView :
       {PlanView::Pro, PlanView::Free, PlanView::Loading, PlanView::Failed}) {
    Check(PlanValueKey(planView, true) == "guest", "a guest reads Guest whatever the plan");
    Check(!OffersUpgrade(planView, /*signsInFirst=*/true), "a guest the server refuses creates an account first");
    Check(OffersUpgrade(planView, /*signsInFirst=*/false) == (planView != PlanView::Pro),
          "one that can pay has the upgrade, whatever the read did");
    Check(!OffersRetry(planView, true), "a guest's card has no Try again");
  }
}

// The figures under the usage bar (Daily Data Balance, Used, Pending,
// Available): the snapshot's figure once one landed, its state before.
void TestAFigureWaitsForItsSnapshot() {
  Check(FigureFor(/*snapshotLoaded=*/true, /*lastReadFailed=*/false, /*canCallApi=*/true) ==
            FigureView::Figure,
        "a landed snapshot is the figure");
  Check(FigureFor(true, false, false) == FigureView::Figure,
        "a landed snapshot stays the figure after the session went");
  Check(FigureFor(true, true, true) == FigureView::Figure,
        "and through a later failed read, as the plan keeps the server's answer");
  Check(FigureFor(false, false, true) == FigureView::Loading, "the first read on its way");
  Check(FigureFor(false, false, false) == FigureView::NoSession, "no session to ask with");
  Check(FigureFor(false, true, false) == FigureView::NoSession,
        "no session, whatever the last read did");
}

// Monitor alert 213 (found on linux, support inbox 8769): the balance read
// failed, or never answered, and the figures had no failed state: here they
// printed "0 B" before any balance, with no error and no Try again. A failed
// read with no snapshot now fails the figures, and Try again beside the plan
// reads the balance again, also where the plan itself shows no failure: a Pro
// claim reads Pro before the server answers, and a guest's plan reads Guest.
void TestAFailedReadFailsTheFigures() {
  // control: the rows before this change had a figure, "0 B", whatever the read
  const auto figureBefore = [](bool /*snapshotLoaded*/, bool /*lastReadFailed*/) -> std::string {
    return "Figure";
  };
  Check(figureBefore(/*snapshotLoaded=*/false, /*lastReadFailed=*/true) == "Figure",
        "control: the old rows printed a figure for a failed read");
  // ...and Try again only where the plan failed
  Check(!OffersRetry(PlanView::Pro, /*guest=*/false),
        "control: a Pro claim's plan offers no Try again of its own");

  // the report: signed in, no snapshot, every read failed or never answered
  const FigureView failed = FigureFor(/*snapshotLoaded=*/false, /*lastReadFailed=*/true,
                                      /*canCallApi=*/true);
  Check(failed == FigureView::Failed, "a failed read with no snapshot fails the figures");
  Check(failed != FigureView::Loading, "and never loads for good");
  Check(OffersBalanceRetry(PlanViewFor("unknown", true), failed, /*guest=*/false),
        "a free network whose plan failed too: one Try again");
  Check(OffersBalanceRetry(PlanView::Pro, failed, /*guest=*/false),
        "a Pro claim before the server answered: Try again for the figures");
  Check(OffersBalanceRetry(PlanView::Failed, failed, /*guest=*/true),
        "a guest: Try again for the figures");

  // the first read on its way, or a snapshot shown: nothing to retry
  const FigureView loading = FigureFor(false, false, true);
  Check(!OffersBalanceRetry(PlanViewFor("unknown", false), loading, false),
        "the first read on its way has nothing to retry");
  Check(!OffersBalanceRetry(PlanView::Pro, loading, false),
        "a Pro claim with its read on its way has nothing to retry");
  Check(!OffersBalanceRetry(PlanView::Free, FigureFor(true, true, true), false),
        "a landed snapshot has nothing to retry");
  Check(!OffersBalanceRetry(PlanView::Pro, FigureFor(true, true, true), true),
        "a guest's landed snapshot has nothing to retry");
  Check(!OffersBalanceRetry(PlanView::Loading, FigureFor(false, true, false), false),
        "no session: nothing to ask with");
}

}  // namespace

// Runs every case, prints the summary, and fails on any failed check.
int main() {
  TestTheSdksPlanValues();
  TestAPayingNetworkWhoseReadFailsIsNeverFree();
  TestTheServersAnswer();
  TestAGuest();
  TestAFigureWaitsForItsSnapshot();
  TestAFailedReadFailsTheFigures();
  std::cout << (gCases - gFailures) << "/" << gCases << " plan view checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
