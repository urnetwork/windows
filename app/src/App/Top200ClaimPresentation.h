// What the one-tap Top 200 claim's screen decides before it touches a XAML
// object (Top200ClaimSheet.cpp, the Earnings tile, the tray's notification):
// which argument each of the sdk's texts takes, what each button does, when the
// tile's own button is the tap, and when the one notification goes out.
//
// The sdk decides the claim itself (urnet::SnFleetClaimViewController): a
// snapshot names the texts, the button and the moment, and the app draws it.
// Nothing here reads a stage or an error code.
//
// Pure and header-only, so tools/top200-claim-tests.cpp runs it on any host.
// The ids mirror the sdk's (urnet::SnFleetClaim*).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace urnw::top200claim {

// ---- the snapshot, as plain values ---------------------------------------------------

struct Snapshot {
  int64_t version = 0;
  bool loaded = false;
  std::string titleId;
  std::string bodyId;
  std::string detailId;
  std::string warningId;
  std::string action;
  std::string actionLabelId;
  bool actionEnabled = false;
  bool tileTaps = false;
  bool busy = false;
  int64_t dateMillis = 0;
  std::string amountText;
  std::string addressText;
  std::string soldText;
  std::string receivedText;
  bool showsProgress = false;
  int64_t chosen = 0;
  int64_t ready = 0;
  int64_t bound = 0;
  int64_t stillToUpdate = 0;
  std::string walletMessage;
  std::string walletAddress;
  std::string walletCommand;
  std::string guideUrl;
  std::string deviceTextId;
  int64_t deviceDateMillis = 0;
  std::string deviceAction;
  std::string deviceActionLabelId;
  bool deviceBusy = false;
  bool remindKnown = false;
  int64_t remindAtMillis = 0;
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

// The generated struct's fields (urnet::SnFleetClaimSnapshot).
template <class Sdk>
inline Snapshot From(Sdk const& s) {
  Snapshot out;
  out.version = read::Value(s.version);
  out.loaded = read::Value(s.loaded);
  out.titleId = read::Value(s.title_id);
  out.bodyId = read::Value(s.body_id);
  out.detailId = read::Value(s.detail_id);
  out.warningId = read::Value(s.warning_id);
  out.action = read::Value(s.action);
  out.actionLabelId = read::Value(s.action_label_id);
  out.actionEnabled = read::Value(s.action_enabled);
  out.tileTaps = read::Value(s.tile_taps);
  out.busy = read::Value(s.busy);
  out.dateMillis = read::Value(s.date_millis);
  out.amountText = read::Value(s.amount_text);
  out.addressText = read::Value(s.address_text);
  out.soldText = read::Value(s.sold_text);
  out.receivedText = read::Value(s.received_text);
  out.showsProgress = read::Value(s.shows_progress);
  out.chosen = read::Value(s.chosen);
  out.ready = read::Value(s.ready);
  out.bound = read::Value(s.bound);
  out.stillToUpdate = read::Value(s.still_to_update);
  out.walletMessage = read::Value(s.wallet_message);
  out.walletAddress = read::Value(s.wallet_address);
  out.walletCommand = read::Value(s.wallet_command);
  out.guideUrl = read::Value(s.guide_url);
  out.deviceTextId = read::Value(s.device_text_id);
  out.deviceDateMillis = read::Value(s.device_date_millis);
  out.deviceAction = read::Value(s.device_action);
  out.deviceActionLabelId = read::Value(s.device_action_label_id);
  out.deviceBusy = read::Value(s.device_busy);
  out.remindKnown = read::Value(s.remind_known);
  out.remindAtMillis = read::Value(s.remind_at_millis);
  out.fundsDisclaimer = read::Value(s.funds_disclaimer);
  return out;
}

// ---- the texts -----------------------------------------------------------------------

// What a text takes: nothing, or one of the snapshot's values.
enum class Arg {
  None,
  Date,           // {date}: dateMillis, as a date and a time
  Amount,         // {amount}: amountText; the text adds TAO
  Convert,        // {sold}, {received}, {amount}
  Progress,       // {ready} of {chosen}, while showsProgress
  Bound,          // a plural on bound
  StillToUpdate,  // a plural on stillToUpdate
  DeviceDate,     // {date}: deviceDateMillis
};

struct TextRow {
  std::string_view key;
  Arg arg = Arg::None;
};

// Every key the sdk names in a snapshot, and the screen's own.
inline constexpr TextRow kTexts[] = {
    // titles
    {"earnings_top200_claiming_soon"},
    {"top200_claim_owner_title"},
    {"top200_claim_no_payout_title"},
    {"top200_claim_not_yet_title"},
    {"claim_your_spot"},
    {"top200_claim_again_title"},
    {"top200_claim_new_key_title"},
    {"top200_claim_wallet_sign_title"},
    {"top200_claim_wallet_register_title"},
    {"top200_claim_window_title"},
    {"top200_claim_cost_title"},
    {"top200_claim_top_up_title"},
    {"top200_claim_convert_all_title"},
    {"top200_claim_needs_device_title"},
    {"top200_claim_converting_title"},
    {"top200_claim_funds_title"},
    {"top200_claim_registering_title"},
    {"top200_claim_choosing_title"},
    {"top200_claim_publishing_title"},
    {"top200_claim_devices_title"},
    {"top200_claim_done_title"},
    {"top200_claim_elsewhere_title"},
    {"top200_claim_failed_title"},
    // bodies
    {"earnings_top200_claiming_soon_body"},
    {"top200_claim_owner_body"},
    {"top200_claim_no_payout_body"},
    {"top200_claim_not_yet_body"},
    {"top200_claim_ready_body"},
    {"top200_claim_again_body"},
    {"top200_claim_new_key_body"},
    {"top200_claim_wallet_sign_body"},
    {"top200_claim_wallet_register_body", Arg::Amount},
    {"top200_claim_window_body", Arg::Date},
    {"top200_claim_cost_body"},
    {"top200_claim_top_up_body"},
    {"top200_claim_convert_all_body", Arg::Convert},
    {"top200_claim_needs_device_update"},
    {"top200_claim_needs_device_online"},
    {"top200_claim_needs_device_stopped"},
    {"top200_claim_converting_body"},
    {"top200_claim_funds_body", Arg::Amount},
    {"top200_claim_registering_body"},
    {"top200_claim_choosing_body"},
    {"top200_claim_publishing_body"},
    {"top200_claim_devices_body", Arg::Progress},
    {"top200_claim_done_body", Arg::Bound},
    {"top200_claim_elsewhere_body"},
    // the bodies of a claim that stopped
    {"bittensor_key_failure_keychain"},
    {"bittensor_error_message_mismatch"},
    {"top200_claim_error_no_store"},
    {"top200_claim_error_server"},
    {"top200_claim_error_chain"},
    {"top200_claim_error_refused"},
    {"top200_claim_error_list"},
    {"top200_claim_error_top_up"},
    {"top200_claim_error_closed"},
    {"top200_claim_error_old_key"},
    // the second paragraph and the warning
    {"top200_claim_ready_cost"},
    {"top200_claim_ready_cost_wallet"},
    {"top200_claim_done_renew"},
    {"leaderboard_protocol_claim_warning"},
    // under any state
    {"top200_claim_still_to_update", Arg::StillToUpdate},
    // the button
    {"bittensor_key_set_up"},
    {"earnings_top200_see_board"},
    {"continue_txt"},
    {"top200_claim_convert_all_confirm"},
    {"bittensor_choose_wallet"},
    {"bittensor_manual_copy_command"},
    {"try_again"},
    // this device's row
    {"top200_claim_device_joining", Arg::DeviceDate},
    {"top200_claim_device_in"},
    {"top200_claim_device_left", Arg::DeviceDate},
    {"top200_claim_device_left_now"},
    {"top200_claim_device_stopped"},
    {"top200_claim_leave_failed"},
    {"top200_claim_leave"},
    {"top200_claim_rejoin"},
    // the Leave dialog
    {"top200_claim_leave_body", Arg::DeviceDate},
};

// A text ready to look up: the key and what it takes. No key for an id this
// build has no text for (a newer sdk's), which draws nothing rather than the
// raw id, and for a text whose value isn't there.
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
      case Arg::Date: there = 0 < snapshot.dateMillis; break;
      case Arg::Amount: there = !snapshot.amountText.empty(); break;
      case Arg::Convert:
        there = !snapshot.soldText.empty() && !snapshot.receivedText.empty() && !snapshot.amountText.empty();
        break;
      case Arg::Progress: there = snapshot.showsProgress; break;
      case Arg::Bound: break;
      case Arg::StillToUpdate: there = 0 < snapshot.stillToUpdate; break;
      case Arg::DeviceDate: there = 0 < snapshot.deviceDateMillis; break;
    }
    if (!there) return {};
    return {std::string(id), row.arg};
  }
  return {};
}

inline constexpr std::string_view kStillToUpdateKey = "top200_claim_still_to_update";
inline constexpr std::string_view kLeaveBodyKey = "top200_claim_leave_body";

// ---- the buttons ---------------------------------------------------------------------

inline constexpr std::string_view kActionTap = "tap";
inline constexpr std::string_view kActionSetUpPayouts = "set_up_payouts";
inline constexpr std::string_view kActionSeeBoard = "see_board";
inline constexpr std::string_view kActionSignInWallet = "sign_in_wallet";
inline constexpr std::string_view kActionCopyCommand = "copy_command";

enum class Action { None, Tap, SetUpPayouts, SeeBoard, SignInWallet, CopyCommand };

// An action this build doesn't know has no button.
inline Action ActionFor(std::string_view action) {
  if (action == kActionTap) return Action::Tap;
  if (action == kActionSetUpPayouts) return Action::SetUpPayouts;
  if (action == kActionSeeBoard) return Action::SeeBoard;
  if (action == kActionSignInWallet) return Action::SignInWallet;
  if (action == kActionCopyCommand) return Action::CopyCommand;
  return Action::None;
}

inline constexpr std::string_view kDeviceActionLeave = "leave";
inline constexpr std::string_view kDeviceActionRejoin = "rejoin";

enum class DeviceAction { None, Leave, Rejoin };

inline DeviceAction DeviceActionFor(std::string_view action) {
  if (action == kDeviceActionLeave) return DeviceAction::Leave;
  if (action == kDeviceActionRejoin) return DeviceAction::Rejoin;
  return DeviceAction::None;
}

// Whether this build can say all the snapshot asks it to: a tap costs TAO, and
// never goes with a text of it left out.
inline bool SaysAll(Snapshot const& snapshot) {
  auto said = [&snapshot](std::string const& id) { return id.empty() || !TextFor(id, snapshot).empty(); };
  return said(snapshot.bodyId) && said(snapshot.detailId) && said(snapshot.warningId);
}

// Whether the screen's button works.
inline bool ActionWorks(Snapshot const& snapshot) {
  return snapshot.actionEnabled && (ActionFor(snapshot.action) != Action::Tap || SaysAll(snapshot));
}

// ---- the Earnings tile ---------------------------------------------------------------

// The tile's button is the one tap while the sdk says so (tile_taps); otherwise
// it only opens the screen, whose button says what comes next.
inline bool TileTaps(Snapshot const& snapshot) {
  return snapshot.tileTaps && SaysAll(snapshot);
}

// Whether what is drawn says what `now` would: what a tap costs, or sells, is
// read before the tap, so a click over older words is not one.
inline bool SameWords(Snapshot const& drawn, Snapshot const& now) {
  return drawn.titleId == now.titleId && drawn.bodyId == now.bodyId &&
         drawn.detailId == now.detailId && drawn.warningId == now.warningId &&
         drawn.amountText == now.amountText && drawn.soldText == now.soldText &&
         drawn.receivedText == now.receivedText && drawn.addressText == now.addressText &&
         drawn.dateMillis == now.dateMillis &&
         drawn.action == now.action && drawn.actionLabelId == now.actionLabelId;
}

// Whether a click on the tile's button is the one tap. The screen opens either way.
inline bool TileClickTaps(std::optional<Snapshot> const& drawn, std::optional<Snapshot> const& now) {
  return drawn && now && TileTaps(*drawn) && TileTaps(*now) && SameWords(*drawn, *now);
}

// ---- the one notification ------------------------------------------------------------

inline constexpr std::string_view kReminderTitleKey = "top200_claim_reminder_title";
inline constexpr std::string_view kReminderBodyKey = "top200_claim_reminder_body";

// The notification as the app keeps it, on disk too: Windows delivers none of
// this app's later, so the app waits for the moment itself, across a restart.
struct Reminder {
  std::string networkId;
  int64_t atMillis = 0;
  bool posted = false;

  bool operator==(Reminder const&) const = default;
};

// A moment reckoned again from later blocks: one this near a moment already
// posted for is that same moment, not a second notification.
inline constexpr int64_t kReminderSameMillis = 10 * 60 * 1000;
// Nor does a moment this near the kept one move it, so it isn't written again
// for every block.
inline constexpr int64_t kReminderStillMillis = 30 * 1000;

// What is kept once the sdk says when the claim can go on (remindKnown):
// `atMillis` in place of any earlier moment, 0 none.
inline Reminder ReminderAfter(Reminder const& kept, std::string_view networkId, int64_t atMillis) {
  if (atMillis <= 0 || networkId.empty()) return {};
  Reminder next{std::string(networkId), atMillis, false};
  if (0 < kept.atMillis && kept.networkId == networkId) {
    const int64_t moved = kept.atMillis < atMillis ? atMillis - kept.atMillis : kept.atMillis - atMillis;
    if (moved <= kReminderStillMillis) return kept;
    if (kept.posted && moved <= kReminderSameMillis) next.posted = true;
  }
  return next;
}

// How long after its moment, or after the app opened past it, the notification
// goes out: the sdk looks by itself then, and takes back what it has gone on
// with, so it asks only for a step the app couldn't take alone.
inline constexpr int64_t kReminderGraceMillis = 60 * 1000;
// The longest single wait: a sleep of the machine stops the timer's clock.
inline constexpr int64_t kReminderLongestWaitMillis = 10 * 60 * 1000;

// How long until the app looks again, 0 to post now, nothing for no
// notification: none kept, one already posted, or another network's.
inline std::optional<int64_t> ReminderWaitMillis(Reminder const& kept, std::string_view networkId,
                                                 int64_t nowMillis, int64_t openedAtMillis) {
  if (kept.atMillis <= 0 || kept.posted || networkId.empty() || kept.networkId != networkId) {
    return std::nullopt;
  }
  const int64_t due = (std::max)(kept.atMillis, openedAtMillis) + kReminderGraceMillis;
  if (due <= nowMillis) return 0;
  return (std::min)(due - nowMillis, kReminderLongestWaitMillis);
}

}  // namespace urnw::top200claim
