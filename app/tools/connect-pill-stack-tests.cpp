// Executable spec for what the connect page does with the sdk's pill stack
// (App/ConnectPillStackPresentation.h): the rows it draws from the sdk's list,
// how each looks, where the stack sits, and which toast shows until when. Which
// pills show and the mode switch are the sdk's (connect_pill_stack_view_controller.go),
// tested there. Run on any host with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App connect-pill-stack-tests.cpp -o /tmp/connect-pill-stack-tests && /tmp/connect-pill-stack-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>
#include <vector>

#include "ConnectPillStackPresentation.h"

using namespace urnw::pillstack;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << std::endl;
  }
}

// The sdk's pills, as connectPillStackFor lists them for a Pro member in Auto
// with the kill switch on while disconnected: all four, the hidden ones too.
Pill ModeAuto() {
  return Pill{.kind = kKindMode,
              .visible = true,
              .labelKey = "connect_pill_quality",
              .tagKey = "window_type_auto",
              .iconId = kIconQuality,
              .trailingIconId = kIconSwap,
              .accessibilityLabelKey = "connect_pill_auto_accessibility",
              .tappable = true,
              .tone = kToneControl};
}

Pill ModeSpeed() {
  return Pill{.kind = kKindMode,
              .visible = true,
              .labelKey = "connect_pill_speed",
              .iconId = kIconSpeed,
              .trailingIconId = kIconSwap,
              .accessibilityLabelKey = "connect_pill_speed_accessibility",
              .tappable = true,
              .tone = kToneControl};
}

Pill SystemStop(bool visible) {
  return Pill{.kind = kKindSystemStop,
              .visible = visible,
              .labelKey = "system_stop_notice_outside_app",
              .accessibilityLabelKey = "system_stop_notice_outside_app_accessibility",
              .tone = kToneNotice};
}

Pill KillSwitch(bool visible) {
  return Pill{.kind = kKindKillSwitch,
              .visible = visible,
              .labelKey = "kill_switch_notice",
              .accessibilityLabelKey = "kill_switch_notice",
              .tone = kToneNotice};
}

Pill PostQuantum(bool visible) {
  return Pill{.kind = kKindPostQuantum,
              .visible = visible,
              .labelKey = "connect_pill_post_quantum",
              .iconId = kIconPostQuantum,
              .accessibilityLabelKey = "connect_pill_post_quantum",
              .tone = kToneStatus};
}

std::vector<std::string> Kinds(const std::vector<Row>& rows) {
  std::vector<std::string> kinds;
  for (const Row& row : rows) kinds.push_back(row.kind);
  return kinds;
}

void TestTheRowsAreTheVisiblePillsInTheSdksOrder() {
  const std::vector<Pill> pills = {ModeAuto(), SystemStop(false), KillSwitch(true), PostQuantum(false)};
  Check(Kinds(RowsFor(pills, false)) == std::vector<std::string>{kKindMode, kKindKillSwitch},
        "the visible pills, in the sdk's order");
  Check(RowsFor({ModeAuto(), SystemStop(false), KillSwitch(false), PostQuantum(false)}, false).size() == 1,
        "a hidden pill draws nothing");
  Check(RowsFor({}, false).empty(), "no list: no rows");
  Check(Kinds(RowsFor({PostQuantum(true), ModeSpeed()}, false)) ==
            std::vector<std::string>{kKindPostQuantum, kKindMode},
        "the page keeps the sdk's order, whatever it is");
}

void TestEachRowLooksAsItsTone() {
  const std::vector<Row> rows =
      RowsFor({ModeAuto(), SystemStop(true), KillSwitch(false), PostQuantum(true)}, false);
  Check(rows.size() == 3, "three visible pills");
  if (rows.size() != 3) return;
  const Row& mode = rows[0];
  Check(mode.look == Look::Control && mode.tappable, "the mode pill is a button");
  Check(mode.leading == Icon::Quality && mode.trailing == Icon::Swap, "Auto: the gem, then the swap");
  Check(mode.labelKey == "connect_pill_quality" && mode.tagKey == "window_type_auto",
        "Auto reads Quality with the Auto tag");
  Check(mode.accessibilityKey == "connect_pill_auto_accessibility", "Auto's one accessible name");
  const Row& stop = rows[1];
  Check(stop.look == Look::Notice && !stop.tappable, "the system stop is a notice, a readout");
  Check(stop.leading == Icon::None && stop.trailing == Icon::None, "a notice has no icon");
  Check(stop.accessibilityKey == "system_stop_notice_outside_app_accessibility",
        "the system stop's longer accessible name");
  const Row& pq = rows[2];
  Check(pq.look == Look::Status && !pq.tappable && pq.leading == Icon::Lock,
        "post-quantum: a readout with the lock");

  const std::vector<Row> speed = RowsFor({ModeSpeed()}, false);
  Check(speed.size() == 1 && speed[0].leading == Icon::Speed && speed[0].tagKey.empty() &&
            speed[0].labelKey == "connect_pill_speed" &&
            speed[0].accessibilityKey == "connect_pill_speed_accessibility",
        "Speed: the bolt, no tag");
  Check(LookFor("a tone from a later sdk") == Look::Status, "an unknown tone draws as a readout");
  Check(IconFor("an icon from a later sdk") == Icon::None, "an unknown icon draws nothing");
}

void TestTheBannerHoldsOnlyTheNotices() {
  const std::vector<Pill> pills = {ModeAuto(), SystemStop(false), KillSwitch(true), PostQuantum(false)};
  Check(Kinds(RowsFor(pills, true)) == std::vector<std::string>{kKindMode},
        "the can't-reach banner hides the notices with the slow pill, not the mode pill");
  Check(Kinds(RowsFor({PostQuantum(true)}, true)) == std::vector<std::string>{kKindPostQuantum},
        "nor the post-quantum readout");
}

void TestNeverTheBareId() {
  Pill unknown = ModeAuto();
  unknown.labelKey = "connect_pill_from_a_later_sdk";
  Check(RowsFor({unknown, KillSwitch(true)}, false).size() == 1, "a pill whose words this build lacks is not drawn");
  Pill android = SystemStop(true);
  android.labelKey = "system_stop_notice";
  android.accessibilityLabelKey = "system_stop_notice";
  Check(RowsFor({android}, false).empty(), "android's system stop words are not this app's");
  Pill tag = ModeAuto();
  tag.tagKey = "a_tag_from_a_later_sdk";
  Check(RowsFor({tag}, false).at(0).tagKey.empty(), "an unknown tag shows no tag");
  Pill name = ModeSpeed();
  name.accessibilityLabelKey = "a_name_from_a_later_sdk";
  Check(RowsFor({name}, false).at(0).accessibilityKey == "connect_pill_speed",
        "an unknown accessible name reads the words");
}

void TestWhereTheStackSits() {
  const std::vector<Row> notice = RowsFor({KillSwitch(true)}, false);
  const std::vector<Row> pq = RowsFor({PostQuantum(true)}, false);
  const std::vector<Row> mode = RowsFor({ModeAuto()}, false);
  const std::vector<Row> two = RowsFor({ModeAuto(), KillSwitch(true)}, false);
  Check(InHeaderSlot(notice, false), "a notice alone takes the slow pill's slot while the pill is down");
  Check(InHeaderSlot(pq, false), "so does the post-quantum readout");
  Check(!InHeaderSlot(notice, true), "under the slow pill while it is up");
  Check(!InHeaderSlot(mode, false), "the 44 px mode pill never fits the 40 px header");
  Check(!InHeaderSlot(two, false), "two rows sit under the header");
  Check(kGap == 6 && kControlMinHeight == 44 && kStatusMinHeight == 32, "the mock's gap and heights");
}

void TestIconsAreTheMocks() {
  Check(IconPath(Icon::None) == nullptr, "no icon, no drawing");
  for (const Icon icon : {Icon::Quality, Icon::Speed, Icon::Swap, Icon::Lock}) {
    const wchar_t* path = IconPath(icon);
    Check(path != nullptr && path[0] == L'M', "every icon is a drawing that starts with a move");
  }
}

void TestTheToastTimesItself() {
  Toast toast;
  Check(toast.key().empty(), "no toast at first");
  const uint64_t first = toast.Show("connect_pill_toast_speed");
  Check(toast.key() == "connect_pill_toast_speed", "a switch to Speed shows Speed's words");
  const uint64_t second = toast.Show("connect_pill_toast_auto");
  Check(second != first && toast.key() == "connect_pill_toast_auto", "a second switch replaces the words");
  Check(!toast.End(first), "the first toast's timer leaves the second's words");
  Check(toast.key() == "connect_pill_toast_auto", "they stay");
  Check(toast.End(second) && toast.key().empty(), "the second's own timer hides them");
  Check(!toast.End(second), "once");
  const uint64_t again = toast.Show("connect_pill_toast_auto");
  const uint64_t same = toast.Show("connect_pill_toast_auto");
  Check(!toast.End(again) && toast.key() == "connect_pill_toast_auto",
        "the same words shown again keep the whole time");
  Check(toast.End(same), "until their own timer");
  toast.Show("a_toast_from_a_later_sdk");
  Check(toast.key().empty(), "an unknown toast shows nothing");
  toast.Show("");
  Check(toast.key().empty(), "no key, no toast");
}

}  // namespace

int main() {
  TestTheRowsAreTheVisiblePillsInTheSdksOrder();
  TestEachRowLooksAsItsTone();
  TestTheBannerHoldsOnlyTheNotices();
  TestNeverTheBareId();
  TestWhereTheStackSits();
  TestIconsAreTheMocks();
  TestTheToastTimesItself();
  std::cout << gCases << " cases, " << gFailures << " failures" << std::endl;
  return gFailures == 0 ? 0 : 1;
}
