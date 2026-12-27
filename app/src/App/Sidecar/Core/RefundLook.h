// What the sheet over T7's credits says of a refund, and what its buttons do, from the
// sdk's snapshot. The amounts, the state and who may ask are the sdk's; nothing here
// adds, compares or decides.
//
// Pure and header-only: tools/sidecar-core-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>

namespace urnw::sidecar {

struct RefundLook {
  // what came of it, over the question
  enum class Said { Nothing, Done, Unknown, Changed, NotRefundable, NotAllowed, Failed };
  enum class Act { None, Refund, Again };

  // false: no sheet
  bool open = false;
  Said said = Said::Nothing;
  // the question with its amounts: what goes back, what stays, and what is left after it
  bool asks = false;
  bool saysStays = false;
  bool saysAfter = false;
  int64_t amountNanoUsd = 0;
  int64_t staysNanoUsd = 0;
  int64_t afterNanoUsd = 0;
  Act act = Act::None;
  bool busy = false;
  // what the button sends: that of the amount on the screen, never one from before
  std::string revision;
  // the sheet is left with Done: there is nothing more to do in it
  bool finished = false;

  bool operator==(const RefundLook&) const = default;
};

// `Refund` is the sdk's SidecarComputeRefund.
template <class Refund>
RefundLook RefundLookOf(const Refund& refund) {
  using Said = RefundLook::Said;
  using Act = RefundLook::Act;
  RefundLook look;
  if (!refund.open) return look;
  look.open = true;
  look.amountNanoUsd = refund.amount_nano_usd;
  if (refund.state == "done") {
    look.said = Said::Done;
    look.finished = true;
    return look;
  }
  const bool isUnknown = refund.state == "unknown";
  const bool isFailed = refund.state == "failed";
  if (isUnknown) {
    // neither made nor failed, until what is read says which
    look.said = Said::Unknown;
  } else if (isFailed) {
    look.said = refund.error_id == "offer_changed"    ? Said::Changed
                : refund.error_id == "not_refundable" ? Said::NotRefundable
                : refund.error_id == "may_not_refund" ? Said::NotAllowed
                                                      : Said::Failed;
  }
  // without it there is nothing to send, and no amount to name
  if (refund.revision.empty()) {
    look.finished = isFailed;
    return look;
  }
  look.asks = true;
  look.staysNanoUsd = refund.stays_nano_usd;
  look.saysStays = 0 < refund.stays_nano_usd;
  look.afterNanoUsd = refund.after_nano_usd;
  look.saysAfter = refund.after_known;
  look.act = isUnknown ? Act::Again : Act::Refund;
  look.busy = refund.state == "sending";
  look.revision = refund.revision;
  return look;
}

}  // namespace urnw::sidecar
