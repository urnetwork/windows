// Executable spec for the redeem sheet's answer (App/BalanceCodeRedeem.h).
// What a redeem did is the sdk's (urnet::Api::redeemBalanceCodeAndClassify:
// the redeem, the network's redeemed-code list when it did not credit, and
// the classification, pinned by the sdk's Go tests; owner 2026-12-08: "Fix
// now, through the SDK"). The sheet maps the sdk's outcome to a notice: a
// lost answer is never "invalid" (UPGRADE.md D2), a discounted gift pack's
// year refused on its buyer's account or on a welcome-offer account has a
// notice of its own (owner 2026-11-30), so does a code another network
// redeemed (never the data line of a code this network holds), and a
// redeemed code of kind
// "pro_gift" is a gift code's year of Pro, which the list shows instead of
// its 0 bytes.
//
//   c++ -std=c++20 -I ../src/App balance-code-redeem-tests.cpp -o /tmp/balance-code-redeem-tests && /tmp/balance-code-redeem-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>

#include "BalanceCodeRedeem.h"

using urnw::BalanceCodeRedeemNotice;
using urnw::BalanceCodeRedeemNoticeFor;
using urnw::IsProGiftCode;
using urnw::ShowsQueuedGiftLine;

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

}  // namespace

int main() {
  // the sdk's BalanceCodeRedeemOutcome* values
  Check(BalanceCodeRedeemNoticeFor("redeemed") == BalanceCodeRedeemNotice::Redeemed,
        "redeemed is the success state, a gift found on the list included");
  Check(BalanceCodeRedeemNoticeFor("already_redeemed") == BalanceCodeRedeemNotice::AlreadyRedeemed,
        "already_redeemed says the data is on the balance");
  Check(BalanceCodeRedeemNoticeFor("redeemed_elsewhere") == BalanceCodeRedeemNotice::RedeemedElsewhere,
        "redeemed_elsewhere: another network has the code, its own line");
  Check(BalanceCodeRedeemNoticeFor("invalid") == BalanceCodeRedeemNotice::Invalid,
        "invalid is a refusal");
  Check(BalanceCodeRedeemNoticeFor("unknown") == BalanceCodeRedeemNotice::Unknown,
        "unknown keeps the check-your-balance copy");
  Check(BalanceCodeRedeemNoticeFor("") == BalanceCodeRedeemNotice::Unknown,
        "no classification is never success or invalid");
  Check(BalanceCodeRedeemNoticeFor("something_new") == BalanceCodeRedeemNotice::Unknown,
        "an outcome this build does not know is unknown");
  // a discounted gift pack's year refused on its buyer's account or on a
  // welcome-offer account (owner 2026-11-30): each says why, never invalid
  Check(BalanceCodeRedeemNoticeFor("own_gift") == BalanceCodeRedeemNotice::OwnGift,
        "own_gift: the pack's buyer cannot redeem its year");
  Check(BalanceCodeRedeemNoticeFor("welcome_offer") == BalanceCodeRedeemNotice::WelcomeOffer,
        "welcome_offer: a welcome-offer account cannot redeem a discounted year");
  Check(BalanceCodeRedeemNoticeFor("OWN_GIFT") == BalanceCodeRedeemNotice::Unknown,
        "outcomes compare exactly");

  // the sdk's BalanceCodeKind* values
  Check(IsProGiftCode("pro_gift"), "a gift code's row is its year of Pro");
  Check(!IsProGiftCode("data"), "a data code's row is its data");
  Check(!IsProGiftCode(""), "a code from a server before gift codes is data");
  Check(!IsProGiftCode("something_new"), "a kind this build does not know shows its data");

  // the gift confirmation's line
  Check(ShowsQueuedGiftLine(true, true), "a queued year with its start date says when it starts");
  Check(!ShowsQueuedGiftLine(true, false), "a queued year without a readable start: a year of Pro is yours");
  Check(!ShowsQueuedGiftLine(false, true), "a year that starts now: a year of Pro is yours");

  std::cout << (gCases - gFailures) << "/" << gCases << " balance code redeem checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
