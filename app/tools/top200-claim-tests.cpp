// Executable spec for what the one-tap Top 200 claim's screen, tile and
// notification decide (App/Top200ClaimPresentation.h): which value each of the
// sdk's texts takes, what each button does, when a click on the Earnings tile is
// the one tap, and when the one notification goes out.
//
// The WinUI half (the sheet, the tile, the tray) cannot be built off Windows.
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App top200-claim-tests.cpp -o /tmp/top200-claim-tests && /tmp/top200-claim-tests
//
// With URNW_TOP200_CLAIM_TESTS_SDK the mirrored ids and the snapshot's fields are
// compared with the generated SDK header (urnetwork_sdk.hpp); see
// bittensor-key-tests.cpp for its include paths.
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "Top200ClaimPresentation.h"

#if defined(URNW_TOP200_CLAIM_TESTS_SDK)
#include "urnetwork_sdk.hpp"
#endif

using namespace urnw::top200claim;

namespace {

int gFailures = 0;
int gCases = 0;
std::string gCurrentCase;

void Check(bool condition, const std::string& message) {
  if (condition) return;
  ++gFailures;
  std::cout << "  FAIL [" << gCurrentCase << "] " << message << "\n";
}

void Case(const char* name) {
  gCurrentCase = name;
  ++gCases;
}

// The ready row, with the payout key on this device.
Snapshot Ready() {
  Snapshot s;
  s.loaded = true;
  s.titleId = "claim_your_spot";
  s.bodyId = "top200_claim_ready_body";
  s.detailId = "top200_claim_ready_cost";
  s.warningId = "leaderboard_protocol_claim_warning";
  s.action = "tap";
  s.actionLabelId = "claim_your_spot";
  s.actionEnabled = true;
  s.tileTaps = true;
  return s;
}

void TestTexts() {
  Case("every text is drawn with its values, and none without one");
  Snapshot none;
  Snapshot all;
  all.dateMillis = 1'800'000'000'000;
  all.deviceDateMillis = 1'800'000'000'000;
  all.amountText = "0.000512";
  all.soldText = "0.01 SN25α";
  all.receivedText = "0.0001 TAO";
  all.showsProgress = true;
  all.stillToUpdate = 2;
  std::set<std::string_view> keys;
  for (TextRow const& row : kTexts) {
    Check(keys.insert(row.key).second, "one row for " + std::string(row.key));
    const Text text = TextFor(row.key, all);
    Check(text.key == row.key && text.arg == row.arg, "drawn: " + std::string(row.key));
    const bool plain = row.arg == Arg::None || row.arg == Arg::Bound;
    Check(TextFor(row.key, none).empty() != plain, "without its value: " + std::string(row.key));
  }
  Case("an amount sold is named whole or not at all");
  for (int missing = 0; missing < 3; ++missing) {
    Snapshot part = all;
    (missing == 0 ? part.soldText : missing == 1 ? part.receivedText : part.amountText).clear();
    Check(TextFor("top200_claim_convert_all_body", part).empty(), "a value of the sale is missing");
  }
  Case("an id this build has no text for draws nothing");
  Check(TextFor("", all).empty(), "no id");
  Check(TextFor("top200_claim_from_a_newer_sdk", all).empty(), "an unknown id");
}

void TestActions() {
  Case("each action, and no button for one this build doesn't know");
  Check(ActionFor("tap") == Action::Tap && ActionFor("set_up_payouts") == Action::SetUpPayouts &&
            ActionFor("see_board") == Action::SeeBoard && ActionFor("sign_in_wallet") == Action::SignInWallet &&
            ActionFor("copy_command") == Action::CopyCommand,
        "the sdk's five");
  Check(ActionFor("") == Action::None && ActionFor("pay") == Action::None, "anything else");
  Check(DeviceActionFor("leave") == DeviceAction::Leave && DeviceActionFor("rejoin") == DeviceAction::Rejoin &&
            DeviceActionFor("") == DeviceAction::None && DeviceActionFor("wipe") == DeviceAction::None,
        "this device's");
}

void TestButton() {
  Case("the screen's button never taps with a text left out");
  const Snapshot ready = Ready();
  Check(ActionWorks(ready), "all of it is said");
  Snapshot sale = ready;
  sale.bodyId = "top200_claim_convert_all_body";
  Check(!ActionWorks(sale), "a sale without its amounts");
  Snapshot unsaid = ready;
  unsaid.warningId = "top200_claim_from_a_newer_sdk";
  Check(!ActionWorks(unsaid), "a warning this build can't say");
  unsaid.action = "see_board";
  Check(ActionWorks(unsaid), "looking at the board costs nothing");
  Snapshot off = ready;
  off.actionEnabled = false;
  Check(!ActionWorks(off), "the sdk turned it off");
  Snapshot failed = ready;
  failed.bodyId.clear();
  failed.detailId.clear();
  failed.warningId.clear();
  Check(ActionWorks(failed), "Try again, where the sdk names no text");
}

void TestTile() {
  Case("a click on the tile is the one tap only under the words it was read with");
  const Snapshot ready = Ready();
  Check(TileClickTaps(ready, ready), "drawn, and still so");
  Check(!TileClickTaps(std::nullopt, ready), "not drawn yet");
  Check(!TileClickTaps(ready, std::nullopt), "signed out since");

  Snapshot moved = ready;
  moved.detailId = "top200_claim_ready_cost_wallet";
  Check(!TileClickTaps(ready, moved), "the cost changed after it was read");
  moved = ready;
  moved.warningId.clear();
  Check(!TileClickTaps(ready, moved), "the warning changed after it was read");

  Case("the tile never taps where the screen has more to say");
  Snapshot sale = ready;
  sale.tileTaps = false;
  sale.actionLabelId = "top200_claim_convert_all_confirm";
  sale.bodyId = "top200_claim_convert_all_body";
  sale.soldText = "0.01 SN25α";
  sale.receivedText = "0.0001 TAO";
  sale.amountText = "0.0005";
  Check(!TileClickTaps(sale, sale), "a sale of everything is agreed to on its screen");
  Snapshot unsaid = ready;
  unsaid.detailId = "top200_claim_from_a_newer_sdk";
  Check(!TileClickTaps(unsaid, unsaid), "a text this build can't say");
  Snapshot off = ready;
  off.tileTaps = false;
  Check(!TileClickTaps(ready, off), "the sdk took the tap back");
  Check(!TileClickTaps(off, ready), "drawn before the button was the tap");

  Case("the amounts of a sale are part of its words");
  Snapshot more = sale;
  more.soldText = "0.02 SN25α";
  Check(!SameWords(sale, more), "more is sold than was read");
  more = sale;
  more.receivedText = "0.00005 TAO";
  Check(!SameWords(sale, more), "less is received than was read");
  Check(SameWords(sale, sale), "the same");
}

void TestReminder() {
  constexpr int64_t kNow = 1'800'000'000'000;
  constexpr int64_t kHour = 60 * 60 * 1000;
  const Reminder set = ReminderAfter({}, "net", kNow + kHour);

  Case("one notification: set, moved, taken back");
  Check(set == Reminder{"net", kNow + kHour, false}, "set");
  Check(ReminderAfter(set, "net", 0) == Reminder{}, "taken back");
  Check(ReminderAfter(set, "net", kNow + 2 * kHour).atMillis == kNow + 2 * kHour, "moved");
  Check(ReminderAfter(set, "", kNow) == Reminder{}, "no network");
  Check(ReminderAfter(set, "net", kNow + kHour + 12'000) == set, "a block's difference writes nothing");

  Case("the same moment never notifies twice");
  Reminder posted = set;
  posted.posted = true;
  Check(ReminderAfter(posted, "net", posted.atMillis + 60'000).posted, "reckoned again a minute later");
  Check(!ReminderAfter(posted, "net", posted.atMillis + 12 * kHour).posted, "the next step's own moment");
  Check(!ReminderAfter(posted, "other", posted.atMillis + 60'000).posted, "another network's");
  Check(!ReminderWaitMillis(posted, "net", kNow + 5 * kHour, kNow), "one that went out");

  Case("it waits for its moment, and lets the sdk go first");
  Check(ReminderWaitMillis(set, "net", set.atMillis, kNow) == kReminderGraceMillis, "at the moment, the grace");
  Check(ReminderWaitMillis(set, "net", set.atMillis + kReminderGraceMillis, kNow) == 0, "after it, now");
  Check(ReminderWaitMillis(set, "net", kNow, kNow) == kReminderLongestWaitMillis, "never one long wait");
  Check(!ReminderWaitMillis({}, "net", kNow, kNow), "none kept");
  Check(!ReminderWaitMillis(set, "other", set.atMillis + kHour, kNow), "another network's");

  Case("a moment that passed while the app was closed still notifies, once the sdk looked");
  const int64_t opened = set.atMillis + 5 * kHour;
  Check(ReminderWaitMillis(set, "net", opened, opened) == kReminderGraceMillis, "not as the app opens");
  Check(ReminderWaitMillis(set, "net", opened + kReminderGraceMillis, opened) == 0, "a minute after");
}

#if defined(URNW_TOP200_CLAIM_TESTS_SDK)
void TestAgainstSdkHeader() {
  Case("the mirrored ids are the sdk's");
  struct Pair {
    std::string_view mirrored;
    std::string_view sdk;
  };
  for (Pair const& pair : std::vector<Pair>{
           {kActionTap, urnet::SnFleetClaimActionTap},
           {kActionSetUpPayouts, urnet::SnFleetClaimActionSetUpPayouts},
           {kActionSeeBoard, urnet::SnFleetClaimActionSeeBoard},
           {kActionSignInWallet, urnet::SnFleetClaimActionSignInWallet},
           {kActionCopyCommand, urnet::SnFleetClaimActionCopyCommand},
           {kDeviceActionLeave, urnet::SnFleetClaimDeviceActionLeave},
           {kDeviceActionRejoin, urnet::SnFleetClaimDeviceActionRejoin},
           {kReminderTitleKey, urnet::SnFleetClaimReminderTitleId},
           {kReminderBodyKey, urnet::SnFleetClaimReminderBodyId},
       }) {
    Check(pair.mirrored == pair.sdk, std::string(pair.mirrored) + " is " + std::string(pair.sdk));
  }

  Case("the snapshot's fields are the ones read");
  urnet::SnFleetClaimSnapshot sdk;
  sdk.title_id = "claim_your_spot";
  sdk.action_label_id = "claim_your_spot";
  sdk.sold_text = "1 SN25α";
  sdk.tile_taps = true;
  sdk.remind_known = true;
  sdk.remind_at_millis = 7;
  const Snapshot read = From(sdk);
  Check(read.titleId == "claim_your_spot" && read.actionLabelId == "claim_your_spot" && read.soldText == "1 SN25α" &&
            read.tileTaps && read.remindKnown && read.remindAtMillis == 7,
        "they arrive");
}
#endif

}  // namespace

int main() {
  TestTexts();
  TestActions();
  TestButton();
  TestTile();
  TestReminder();
#if defined(URNW_TOP200_CLAIM_TESTS_SDK)
  TestAgainstSdkHeader();
#endif
  std::cout << gCases << " cases, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
