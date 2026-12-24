// The connect page's pill stack (owner, 2026-12-21; mmm
// design/pro-quality-speed-pill.html), as this page draws it. Every status
// pill of the connect screen sits in one stack at the top right of the
// rightmost pane on screen: square corners, aligned right, one shared right
// edge, 6 apart, under the slow internet pill (SlowInternetPill.h), which keeps
// its own rule above it.
//
// Which pills show, in which order, with which words, tag, icons and
// accessible name, and the mode switch's next window type and toast, are the
// sdk's (connect_pill_stack_view_controller.go: urnet::connectPillStackFor,
// connectPillNextWindowType, connectPillToastKeyFor), the same on every
// platform. This header holds only what the page does with the list: the rows
// it draws and how each looks, where the stack sits, and which toast shows.
// The sdk names each key; the page shows a key only when this build knows it,
// and never the bare id: a pill whose words it does not know is not drawn,
// an unknown tag or toast shows nothing, and an unknown accessible name reads
// the pill's words. Being literals of the app, the lists below are what
// tests/catalog_lookup_test.go reads as keys this app looks up.
//
// Pure, with no sdk header and no Windows dependency, so
// tools/connect-pill-stack-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace urnw::pillstack {

// The sdk's spellings (ConnectPillKind*, ConnectPillIcon*, ConnectPillTone*),
// here so this header needs no sdk header; ConnectPage.cpp's static_asserts and
// tests/connect_pill_stack_test.go hold them to urnetwork_sdk.hpp.
inline constexpr const char* kKindMode = "mode";
inline constexpr const char* kKindSystemStop = "system_stop";
inline constexpr const char* kKindKillSwitch = "kill_switch";
inline constexpr const char* kKindPostQuantum = "post_quantum";
inline constexpr const char* kIconNone = "";
inline constexpr const char* kIconQuality = "quality";
inline constexpr const char* kIconSpeed = "speed";
inline constexpr const char* kIconSwap = "swap";
inline constexpr const char* kIconPostQuantum = "post_quantum";
inline constexpr const char* kToneControl = "control";
inline constexpr const char* kToneStatus = "status";
inline constexpr const char* kToneNotice = "notice";

// The words of a pill (ConnectPill.LabelKey). On windows the sdk never names
// android's system stop words.
inline constexpr const char* kLabelKeys[] = {
    "connect_pill_quality",
    "connect_pill_speed",
    "connect_pill_post_quantum",
    "kill_switch_notice",
    "system_stop_notice_outside_app",
};

// The tag after the words (ConnectPill.TagKey): Auto.
inline constexpr const char* kTagKeys[] = {
    "window_type_auto",
};

// What a screen reader says for a whole pill (ConnectPill.AccessibilityLabelKey).
inline constexpr const char* kAccessibilityKeys[] = {
    "connect_pill_auto_accessibility",
    "connect_pill_speed_accessibility",
    "connect_pill_post_quantum",
    "kill_switch_notice",
    "system_stop_notice_outside_app_accessibility",
};

// The words of the mode switch's toast (connectPillToastKeyFor).
inline constexpr const char* kToastKeys[] = {
    "connect_pill_toast_speed",
    "connect_pill_toast_auto",
};

// `id` is one of `keys`.
template <size_t N>
inline bool Knows(const char* const (&keys)[N], std::string_view id) {
  if (id.empty()) return false;
  for (const char* known : keys) {
    if (id == known) return true;
  }
  return false;
}

// One pill of the sdk's list (urnet::ConnectPill) in plain values. Every member
// has a default, so an initializer that names only some of them builds without a
// warning on gcc as it does on clang.
struct Pill {
  std::string kind{};
  bool visible = false;
  std::string labelKey{};
  std::string tagKey{};
  std::string iconId{};
  std::string trailingIconId{};
  std::string accessibilityLabelKey{};
  bool tappable = false;
  std::string tone{};
};

// How a row looks (ConnectPill.Tone).
enum class Look {
  // the mode pill: a button on the card fill in a hairline outline, the text
  // colour, at least 44 tall
  Control,
  // the post-quantum pill: a readout on the card fill in a hairline outline,
  // smaller muted words, at least 32 tall
  Status,
  // the kill switch and system stop notices: amber words in the slow pill's
  // frame (ConnectPage.cpp kKillSwitchNotice*)
  Notice,
};

// The icons the page draws (ConnectPill.IconId, TrailingIconId), each one of
// the mock's 24 unit line drawings (IconPath).
enum class Icon {
  None,
  // a gem, in the Quality colour
  Quality,
  // a bolt, in the Speed colour
  Speed,
  // two arrows, muted
  Swap,
  // a lock, muted
  Lock,
};

// One row the page draws, top to bottom.
struct Row {
  std::string kind;
  Look look = Look::Status;
  Icon leading = Icon::None;
  Icon trailing = Icon::None;
  std::string labelKey;
  // "" for no tag
  std::string tagKey;
  // the label's key when the sdk's is not one this build knows
  std::string accessibilityKey;
  // a button: a click switches the mode
  bool tappable = false;

  bool operator==(const Row&) const = default;
};

inline Look LookFor(std::string_view tone) {
  if (tone == kToneControl) return Look::Control;
  if (tone == kToneNotice) return Look::Notice;
  return Look::Status;
}

inline Icon IconFor(std::string_view iconId) {
  if (iconId == kIconQuality) return Icon::Quality;
  if (iconId == kIconSpeed) return Icon::Speed;
  if (iconId == kIconSwap) return Icon::Swap;
  if (iconId == kIconPostQuantum) return Icon::Lock;
  return Icon::None;
}

// The rows to draw: the visible pills, in the sdk's order. While the can't-reach
// banner is open (`noticesHeld`) the notices hide with the slow pill, as the
// kill switch notice always has: the banner at the top of the window is the
// more severe state.
inline std::vector<Row> RowsFor(const std::vector<Pill>& pills, bool noticesHeld) {
  std::vector<Row> rows;
  for (const Pill& pill : pills) {
    if (!pill.visible) continue;
    const Look look = LookFor(pill.tone);
    if (noticesHeld && look == Look::Notice) continue;
    // never the bare id
    if (!Knows(kLabelKeys, pill.labelKey)) continue;
    Row row;
    row.kind = pill.kind;
    row.look = look;
    row.leading = IconFor(pill.iconId);
    row.trailing = IconFor(pill.trailingIconId);
    row.labelKey = pill.labelKey;
    row.tagKey = Knows(kTagKeys, pill.tagKey) ? pill.tagKey : std::string();
    row.accessibilityKey =
        Knows(kAccessibilityKeys, pill.accessibilityLabelKey) ? pill.accessibilityLabelKey : pill.labelKey;
    row.tappable = pill.tappable;
    rows.push_back(std::move(row));
  }
  return rows;
}

// Where the stack sits: in the slow pill's slot in the rightmost pane's 40 px
// header while the pill is not up and the stack is one readout the header
// holds (a notice is 30 tall, the post-quantum pill 32), as the kill switch
// notice sat; otherwise under the header, under the pill, at the header's
// right padding. The 44 px mode pill never fits the header.
inline bool InHeaderSlot(const std::vector<Row>& rows, bool slowPillUp) {
  return !slowPillUp && rows.size() == 1 && rows.front().look != Look::Control;
}

// The stack's frame (the mock's .stack, .pill and .pq).
inline constexpr double kGap = 6;
// the mode pill: at least 44 tall (a touch target), its parts 8 apart in 12
// from each side; 14 semibold words between an 18 icon and a 14 swap icon, the
// tag 12 medium after a 1 px hairline with 8 before its words
inline constexpr double kControlMinHeight = 44;
inline constexpr double kControlPaddingX = 12;
inline constexpr double kControlSpacing = 8;
inline constexpr double kControlFontSize = 14;
inline constexpr double kControlIconSize = 18;
inline constexpr double kSwapIconSize = 14;
inline constexpr double kTagFontSize = 12;
inline constexpr double kTagPaddingLeft = 8;
// the post-quantum pill: at least 32 tall, a 14 lock 6 before 12 regular words
inline constexpr double kStatusMinHeight = 32;
inline constexpr double kStatusPaddingX = 12;
inline constexpr double kStatusSpacing = 6;
inline constexpr double kStatusFontSize = 12;
inline constexpr double kStatusIconSize = 14;
// the outline of the mode and post-quantum pills and the tag's hairline
inline constexpr double kHairline = 1;

// The toast (the mock's .toast): 20 from the pane's sides and its bottom,
// rounded 14, its 13 px words on 18 px lines, 12 from its top and bottom and
// 14 from its sides.
inline constexpr double kToastMargin = 20;
inline constexpr double kToastRadius = 14;
inline constexpr double kToastPaddingX = 14;
inline constexpr double kToastPaddingY = 12;
inline constexpr double kToastFontSize = 13;
inline constexpr double kToastLineHeight = 18;

// An icon's drawing in a 24 unit box, stroked 2 with round caps and joins (the
// mock's svgs, every command absolute), or nullptr for none.
inline const wchar_t* IconPath(Icon icon) {
  switch (icon) {
    case Icon::Quality:
      return L"M6,3 L18,3 L22,9 L12,21 L2,9 Z M2,9 L22,9 M12,21 L8,9 L12,3 L16,9 Z";
    case Icon::Speed:
      return L"M13,2 L4,14 L11,14 L10,22 L19,10 L12,10 Z";
    case Icon::Swap:
      return L"M7,4 L3,8 L7,12 M3,8 L17,8 M17,20 L21,16 L17,12 M21,16 L7,16";
    case Icon::Lock:
      return L"M7,11 L17,11 A2,2 0 0 1 19,13 L19,19 A2,2 0 0 1 17,21 L7,21 A2,2 0 0 1 5,19 "
             L"L5,13 A2,2 0 0 1 7,11 Z M8,11 L8,7 A4,4 0 0 1 16,7 L16,11";
    case Icon::None:
      break;
  }
  return nullptr;
}

// The mode switch's toast: which words show, and which timer may hide them. A
// host with no controller times each toast itself (urnet::ConnectPillToastMillis):
// each show gets a new id, and only its own timer hides it, so a second click
// that shows the same words shows them again for the whole time.
class Toast {
 public:
  // Shows the words of the toast key the sdk named, nothing for a key this
  // build does not know. The id the timer hides it with.
  uint64_t Show(const std::string& toastKey) {
    key_ = Knows(kToastKeys, toastKey) ? toastKey : std::string();
    return ++id_;
  }
  // The timer of toast `id` ran out: hides its words unless a later show
  // replaced them. Whether the words changed.
  bool End(uint64_t id) {
    if (id != id_ || key_.empty()) return false;
    key_.clear();
    return true;
  }
  // the toast's key, "" while none shows
  const std::string& key() const { return key_; }

 private:
  std::string key_;
  uint64_t id_ = 0;
};

}  // namespace urnw::pillstack
