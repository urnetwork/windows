// How the redeem sheet answers a balance-code redeem. What the redeem did is
// the sdk's (owner 2026-12-08: "Fix now, through the SDK"):
// urnet::Api::redeemBalanceCodeAndClassify sends the code as typed, reads the
// network's redeemed-code list when the redeem did not credit, and answers a
// classification (sdk balance_code_redeem.go). The server sends ONE payload
// ("Unknown balance code.") for a code that never existed and for a data code
// this network already redeemed, refuses a code that is already redeemed (a
// gift, whoever redeemed it) with its code, and a lost response may hide a
// redeem that committed: the sdk reads all three, and the sheet draws its
// outcome, each in the reader's language: an invalid code is
// invalid_balance_code, never the server's English, and another network's
// code (redeemed_elsewhere) says so (balance_code_redeemed_elsewhere_message),
// never that the data is on the balance.
//
// A redeemed outcome is the data a data code added, or a gift code's year of
// Pro (the classification's pro): "A year of Pro is yours."
// (gift_pro_redeemed), or the day a year queued after a paid Pro period starts
// (gift_pro_redeemed_queued). A gift this network already holds, found on its
// list after a lost answer, has the year the list gives, queued too. The
// redeemed-code list says "A year of Pro" (balance_code_pro_year) for a gift,
// never "+0 B".
//
// A year from a discounted gift pack (2 or more bought at the lower price) is
// refused on the account that bought the pack, and on an account that got the
// welcome offer (owner, 2026-11-30: "No self-redeem of discounted gifts").
// Nothing is used up, and the code can go to someone else: the sdk answers
// own_gift or welcome_offer, and the sheet says why in the reader's language
// (gift_redeem_error_own_gift, gift_redeem_error_welcome_offer), never the
// invalid-code line.
//
// Dependency-free so tools/balance-code-redeem-tests.cpp runs it without the SDK.
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>

namespace urnw {

enum class BalanceCodeRedeemNotice {
  Redeemed,           // the data or the gift's year is this network's: the success state
  AlreadyRedeemed,    // a data code this network already has (or the list did not load)
  RedeemedElsewhere,  // another network redeemed the code (in practice a gift)
  Invalid,            // the server refused it and this network never redeemed it
  Unknown,          // no answer: the redeem may have committed, check the balance
  OwnGift,          // a discounted gift pack's year on the account that bought it
  WelcomeOffer,     // a discounted gift pack's year on an account that got the welcome offer
};

// The discounted gift pack's two refusals, and another network's code
// (BalanceSheets.cpp asserts they are the sdk's
// urnet::BalanceCodeRedeemOutcomeOwnGift, ...WelcomeOffer and
// ...RedeemedElsewhere).
inline constexpr const char* kBalanceCodeRedeemOutcomeOwnGift = "own_gift";
inline constexpr const char* kBalanceCodeRedeemOutcomeWelcomeOffer = "welcome_offer";
inline constexpr const char* kBalanceCodeRedeemOutcomeRedeemedElsewhere = "redeemed_elsewhere";

// the SDK's BalanceCodeRedeemOutcome* values
inline BalanceCodeRedeemNotice BalanceCodeRedeemNoticeFor(const std::string& outcome) {
  if (outcome == "redeemed") return BalanceCodeRedeemNotice::Redeemed;
  if (outcome == "already_redeemed") return BalanceCodeRedeemNotice::AlreadyRedeemed;
  if (outcome == kBalanceCodeRedeemOutcomeRedeemedElsewhere) {
    return BalanceCodeRedeemNotice::RedeemedElsewhere;
  }
  if (outcome == "invalid") return BalanceCodeRedeemNotice::Invalid;
  if (outcome == kBalanceCodeRedeemOutcomeOwnGift) return BalanceCodeRedeemNotice::OwnGift;
  if (outcome == kBalanceCodeRedeemOutcomeWelcomeOffer) return BalanceCodeRedeemNotice::WelcomeOffer;
  return BalanceCodeRedeemNotice::Unknown;
}

// A redeemed code's kind (RedeemedBalanceCode.kind) for a gift code's year of
// Pro (BalanceSheets.cpp asserts it is the sdk's). Any other kind is data, and
// so is a code without one, from a server that predates gift codes.
inline constexpr const char* kBalanceCodeKindProGift = "pro_gift";  // urnet::BalanceCodeKindProGift

inline bool IsProGiftCode(const std::string& kind) {
  return kind == kBalanceCodeKindProGift;
}

// The gift confirmation's line: the day a year queued after the network's paid
// Pro period starts (gift_pro_redeemed_queued), when the answer says it is
// queued and its start reads as a date, else "A year of Pro is yours."
// (gift_pro_redeemed).
inline bool ShowsQueuedGiftLine(bool queued, bool startDateRead) {
  return queued && startDateRead;
}

}  // namespace urnw
