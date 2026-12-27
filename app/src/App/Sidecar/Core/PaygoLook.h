// What the page of pay as you go draws of the sdk's snapshot, over T7 (DESIGN-COMPUTE
// 48.9): its state, what may be done about it here, and what came of a change. The
// amounts, the limits, the roles and what this build may do are the sdk's; nothing here
// parses, compares or decides.
//
// Pure and header-only: tools/sidecar-core-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>

namespace urnw::sidecar {

// None before it was read, and for a state that a later server adds.
enum class PaygoState { None, On, Off, Suspended };

inline PaygoState PaygoStateOf(const std::string& state) {
  if (state == "on") return PaygoState::On;
  if (state == "off") return PaygoState::Off;
  if (state == "suspended") return PaygoState::Suspended;
  return PaygoState::None;
}

// What T7's row says, None for no row. Off is worth a row only where something can be
// said or done about it.
inline PaygoState PaygoRowOf(const std::string& state, bool showsOff) {
  const PaygoState row = PaygoStateOf(state);
  return row == PaygoState::Off && !showsOff ? PaygoState::None : row;
}

// Why the setup finished last on the card company's page isn't used. A reason of a later
// sdk is the general one, which asks to set it up again.
enum class PaygoRefused { None, Changed, Card };

struct PaygoLook {
  enum class Reason { None, Role, SalesClosed };
  enum class PageFailed { None, NoCustomer, Other };

  PaygoState state = PaygoState::None;
  // an invoice waits, and its page can be opened from here
  bool paysInvoice = false;
  bool turnsOn = false;
  bool turnsOff = false;
  // a press of those, or of the invoices, asks for the account's sign-in first
  bool signsInFirst = false;
  // it is changed on ur.io. Without it nothing says so
  bool onWeb = false;
  Reason reason = Reason::None;
  // said once: by the question that waited for that setup, as long as it is there
  PaygoRefused refused = PaygoRefused::None;
  bool opensBilling = false;
  bool billingBusy = false;
  PageFailed pageFailed = PageFailed::None;

  bool operator==(const PaygoLook&) const = default;
};

// Of an error of the question, None for what is another failure.
inline PaygoRefused PaygoRefusedOf(const std::string& errorId) {
  if (errorId == "paygo_setup_card") return PaygoRefused::Card;
  if (errorId == "paygo_setup_changed") return PaygoRefused::Changed;
  return PaygoRefused::None;
}

// `Paygo` is the sdk's SidecarComputePaygo.
template <class Paygo>
PaygoLook PaygoLookOf(const Paygo& paygo) {
  PaygoLook look;
  look.state = PaygoStateOf(paygo.state);
  look.paysInvoice = look.state == PaygoState::Suspended && paygo.can_open_billing;
  look.turnsOn = paygo.can_turn_on;
  look.turnsOff = paygo.can_turn_off;
  look.signsInFirst = paygo.account_sign_in_first;
  look.onWeb = paygo.web_id == "compute";
  if (paygo.reason_id == "may_not_buy") look.reason = PaygoLook::Reason::Role;
  if (paygo.reason_id == "sales_closed") look.reason = PaygoLook::Reason::SalesClosed;
  if (!paygo.setup_refused_id.empty() && !(paygo.ask && PaygoRefusedOf(paygo.ask->error_id) != PaygoRefused::None)) {
    look.refused = PaygoRefusedOf(paygo.setup_refused_id) == PaygoRefused::Card ? PaygoRefused::Card
                                                                                : PaygoRefused::Changed;
  }
  look.opensBilling = paygo.can_open_billing;
  look.billingBusy = paygo.page_state == "sending";
  if (paygo.page_state == "failed") {
    look.pageFailed =
        paygo.page_error_id == "no_customer" ? PaygoLook::PageFailed::NoCustomer : PaygoLook::PageFailed::Other;
  }
  return look;
}

struct PaygoAskLook {
  enum class Kind { None, On, Off };
  enum class Said { Nothing, Opened, Unknown, Failed };
  enum class Limit { None, Threshold, BillAt, Cap };
  enum class LimitWhy { None, Amount, Max, Step, Added, FirstInvoice };

  // the form to turn it on, or the question to turn it off
  Kind kind = Kind::None;
  // it is done: the form or the question goes, and the page says what holds
  bool ends = false;
  // what came of it. Opened is not on, and Unknown is neither off nor failed
  Said said = Said::Nothing;
  // of Said::Failed
  std::string errorId;
  // while it sends, the fields stay as they are and nothing of it can be taken back
  bool busy = false;
  // the one limit that isn't taken, and why
  Limit limit = Limit::None;
  LimitWhy limitWhy = LimitWhy::None;
  int64_t limitNanoUsd = 0;
  // what the button sends: that of what is on the screen, never one from before. "" while
  // there is nothing to send, and then the button is off
  std::string revision;

  bool canSend() const { return !revision.empty() && !busy; }

  bool operator==(const PaygoAskLook&) const = default;
};

// `Ask` is the sdk's SidecarComputePaygoAsk.
template <class Ask>
PaygoAskLook PaygoAskLookOf(const Ask& ask) {
  using Limit = PaygoAskLook::Limit;
  using LimitWhy = PaygoAskLook::LimitWhy;
  PaygoAskLook look;
  if (ask.kind == "on") look.kind = PaygoAskLook::Kind::On;
  if (ask.kind == "off") look.kind = PaygoAskLook::Kind::Off;
  if (look.kind == PaygoAskLook::Kind::None) return look;
  if (ask.state == "done") {
    look.ends = true;
    return look;
  }
  look.busy = ask.state == "sending";
  if (ask.state == "opened") look.said = PaygoAskLook::Said::Opened;
  if (ask.state == "unknown") look.said = PaygoAskLook::Said::Unknown;
  if (ask.state == "failed") {
    look.said = PaygoAskLook::Said::Failed;
    look.errorId = ask.error_id;
  }
  look.revision = ask.revision;
  if (ask.limit_id == "threshold") look.limit = Limit::Threshold;
  if (ask.limit_id == "bill_at") look.limit = Limit::BillAt;
  if (ask.limit_id == "cap") look.limit = Limit::Cap;
  if (look.limit == Limit::None) return look;
  look.limitNanoUsd = ask.limit_nano_usd;
  look.limitWhy = ask.limit_reason_id == "max"             ? LimitWhy::Max
                  : ask.limit_reason_id == "step"          ? LimitWhy::Step
                  : ask.limit_reason_id == "added"         ? LimitWhy::Added
                  : ask.limit_reason_id == "first_invoice" ? LimitWhy::FirstInvoice
                                                           : LimitWhy::Amount;
  return look;
}

}  // namespace urnw::sidecar
