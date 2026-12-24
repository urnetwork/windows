// What the Convert to TAO sheet decides before it touches a XAML object
// (BittensorConvertSheet.cpp): which argument each of the sdk's texts takes,
// what the button does, when a figure is a placeholder, and when the field's
// text is the sdk's to replace.
//
// The sdk decides the conversion itself (urnet::BittensorConvertViewController):
// it parses the amount, prices it, sends it once and follows it across a
// restart. The app draws the snapshot; it computes no amount.
//
// Pure and header-only, so tools/bittensor-convert-tests.cpp runs it on any
// host. The ids mirror the sdk's (urnet::BittensorConvert*).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace urnw::btconvert {

// ---- the snapshot, as plain values ---------------------------------------------------

struct Snapshot {
  int64_t version = 0;
  std::string screen;
  std::string titleId;
  std::string bodyId;
  std::string amountText;
  int64_t amountGeneration = 0;
  bool canEdit = false;
  bool canUseMax = false;
  std::string balanceText;
  std::string taoBalanceText;
  std::string priceText;
  std::string receiveText;
  std::string minimumText;
  std::string feeText;
  bool estimating = false;
  std::string feeNoteId;
  std::string remainderNoteId;
  std::string remainderText;
  std::string errorId;
  std::string errorText;
  std::string action;
  std::string actionLabelId;
  bool actionEnabled = false;
  bool busy = false;
  std::string soldText;
  std::string receivedText;
  std::string fundsDisclaimer;
};

namespace read {
// the generated struct has a plain member or an optional one, by the Go tag
template <class T>
inline T Value(T const& value) {
  return value;
}
template <class T>
inline T Value(std::optional<T> const& value) {
  return value.value_or(T{});
}
}  // namespace read

// The generated struct's fields (urnet::BittensorConvertSnapshot).
template <class Sdk>
inline Snapshot From(Sdk const& s) {
  Snapshot out;
  out.version = read::Value(s.version);
  out.screen = read::Value(s.screen);
  out.titleId = read::Value(s.title_id);
  out.bodyId = read::Value(s.body_id);
  out.amountText = read::Value(s.amount_text);
  out.amountGeneration = read::Value(s.amount_generation);
  out.canEdit = read::Value(s.can_edit);
  out.canUseMax = read::Value(s.can_use_max);
  out.balanceText = read::Value(s.balance_text);
  out.taoBalanceText = read::Value(s.tao_balance_text);
  out.priceText = read::Value(s.price_text);
  out.receiveText = read::Value(s.receive_text);
  out.minimumText = read::Value(s.minimum_text);
  out.feeText = read::Value(s.fee_text);
  out.estimating = read::Value(s.estimating);
  out.feeNoteId = read::Value(s.fee_note_id);
  out.remainderNoteId = read::Value(s.remainder_note_id);
  out.remainderText = read::Value(s.remainder_text);
  out.errorId = read::Value(s.error_id);
  out.errorText = read::Value(s.error_text);
  out.action = read::Value(s.action);
  out.actionLabelId = read::Value(s.action_label_id);
  out.actionEnabled = read::Value(s.action_enabled);
  out.busy = read::Value(s.busy);
  out.soldText = read::Value(s.sold_text);
  out.receivedText = read::Value(s.received_text);
  out.fundsDisclaimer = read::Value(s.funds_disclaimer);
  return out;
}

// ---- the texts -----------------------------------------------------------------------

enum class Arg {
  None,
  Fee,        // {amount}: feeText
  Remainder,  // {amount}: remainderText
  Error,      // {amount}: errorText
  Converted,  // {sold}, {received}
};

struct TextRow {
  std::string_view key;
  Arg arg = Arg::None;
};

// Every key the sdk names in a snapshot.
inline constexpr TextRow kTexts[] = {
    // titles
    {"bittensor_convert_title"},
    {"bittensor_key_no_longer_here"},
    {"bittensor_convert_sending_title"},
    {"bittensor_convert_waiting_title"},
    {"bittensor_convert_done_title"},
    {"bittensor_convert_failed_title"},
    {"bittensor_convert_unknown_title"},
    // bodies
    {"bittensor_convert_body"},
    {"bittensor_key_deleted_body"},
    {"bittensor_convert_sending_body"},
    {"bittensor_convert_waiting_body"},
    {"bittensor_convert_done_body", Arg::Converted},
    {"bittensor_convert_unknown_body"},
    // notes
    {"bittensor_convert_fee_in_alpha", Arg::Fee},
    {"bittensor_convert_remainder", Arg::Remainder},
    // errors
    {"bittensor_convert_error_update"},
    {"bittensor_convert_error_nothing"},
    {"bittensor_convert_error_too_little"},
    {"bittensor_convert_error_amount_low", Arg::Error},
    {"bittensor_convert_error_amount_high", Arg::Error},
    {"bittensor_convert_error_amount"},
    {"bittensor_convert_error_impact"},
    {"bittensor_convert_error_price"},
    {"bittensor_convert_error_pending"},
    {"bittensor_convert_error_refused"},
    {"bittensor_convert_error_expired"},
    {"bittensor_convert_error_failed"},
    {"bittensor_key_failure_keychain"},
    {"bittensor_convert_error_chain"},
    // the button
    {"bittensor_convert_confirm"},
    {"try_again"},
    {"continue_txt"},
    {"done"},
};

// A text ready to look up. No key for an id this build has no text for (a newer
// sdk's), which draws nothing rather than the raw id, and for a text whose
// value isn't there.
struct Text {
  std::string key;
  Arg arg = Arg::None;

  bool empty() const { return key.empty(); }
};

inline Text TextFor(std::string_view id, Snapshot const& snapshot) {
  if (id.empty()) return {};
  for (TextRow const& row : kTexts) {
    if (row.key != id) continue;
    bool there = true;
    switch (row.arg) {
      case Arg::None: break;
      case Arg::Fee: there = !snapshot.feeText.empty(); break;
      case Arg::Remainder: there = !snapshot.remainderText.empty(); break;
      case Arg::Error: there = !snapshot.errorText.empty(); break;
      case Arg::Converted: there = !snapshot.soldText.empty() && !snapshot.receivedText.empty(); break;
    }
    if (!there) return {};
    return {std::string(id), row.arg};
  }
  return {};
}

// ---- the button ----------------------------------------------------------------------

inline constexpr std::string_view kActionConfirm = "confirm";
inline constexpr std::string_view kActionStartOver = "start_over";
inline constexpr std::string_view kActionRetry = "retry";
inline constexpr std::string_view kActionDone = "done";

enum class Action { None, Confirm, StartOver, Retry, Done };

// An action this build doesn't know has no button.
inline Action ActionFor(std::string_view action) {
  if (action == kActionConfirm) return Action::Confirm;
  if (action == kActionStartOver) return Action::StartOver;
  if (action == kActionRetry) return Action::Retry;
  if (action == kActionDone) return Action::Done;
  return Action::None;
}

// Whether Convert sends what is drawn: the figures the user read, still the
// sdk's. A click over older ones is not a confirmation.
inline bool ConfirmsDrawn(Snapshot const& drawn, Snapshot const& now) {
  return ActionFor(now.action) == Action::Confirm && now.actionEnabled && !now.busy &&
         drawn.amountText == now.amountText && drawn.receiveText == now.receiveText &&
         drawn.minimumText == now.minimumText && drawn.feeText == now.feeText &&
         drawn.priceText == now.priceText && drawn.remainderText == now.remainderText;
}

// ---- the form ------------------------------------------------------------------------

inline constexpr std::string_view kScreenLoading = "loading";
inline constexpr std::string_view kScreenForm = "form";

// The field and the figures belong to the form, which loading already lays out.
inline bool ShowsForm(Snapshot const& snapshot) {
  return snapshot.screen == kScreenLoading || snapshot.screen == kScreenForm;
}

// A figure's row: its text, a placeholder of it while one is on its way, or no
// row at all (the form without an amount).
enum class Figure { Hidden, Placeholder, Shown };

inline Figure BalanceFigure(Snapshot const& snapshot) {
  if (!snapshot.balanceText.empty()) return Figure::Shown;
  return snapshot.screen == kScreenLoading ? Figure::Placeholder : Figure::Hidden;
}

inline Figure EstimateFigure(std::string_view text, Snapshot const& snapshot) {
  if (!text.empty()) return Figure::Shown;
  return snapshot.estimating ? Figure::Placeholder : Figure::Hidden;
}

// The field and what the sdk knows it holds. The user's typing goes to the sdk;
// the sdk's own text (Max, Start over) replaces the field's only when its
// generation changes, never the user's typing with an echo of it.
class AmountField {
 public:
  // The field's text changed. What to hand SetAmount, or nothing: the change was
  // the sheet's own write.
  std::optional<std::string> Typed(std::string const& text) {
    if (text == known_) return std::nullopt;
    known_ = text;
    return text;
  }

  // The snapshot changed. What to write into the field, or nothing.
  std::optional<std::string> Read(Snapshot const& snapshot) {
    if (generation_ && *generation_ == snapshot.amountGeneration) return std::nullopt;
    generation_ = snapshot.amountGeneration;
    if (known_ == snapshot.amountText) return std::nullopt;
    known_ = snapshot.amountText;
    return known_;
  }

 private:
  std::string known_;
  std::optional<int64_t> generation_;
};

}  // namespace urnw::btconvert
