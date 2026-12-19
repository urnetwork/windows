// The device clock is wrong (owner 2026-12-18): when URnetwork measures this
// device's clock more than 5 minutes off, the app says how far off and how to
// fix it (sdk device_clock.go and cant_reach.go, connect platform_clock.go).
//
// Two surfaces show the one message (DeviceClockMessage.h has its words):
//
//   - the prompt, prominently, in place of the "Can't reach URnetwork" prompt
//     (the window's RegionPromptBar): it opens once each time the connect
//     window's stall reason turns to device-clock-wrong (the sdk's
//     DeviceClockWrongOnStall, which the app asks on every stats snapshot),
//     and goes when the reason turns to anything else or the user closes it.
//     The region picker never opens for it: the sdk's CantReachOnStall stays
//     false for a wrong clock, and no connection region helps one;
//   - the banner, less prominently, on the connect page, while a connection is
//     up and WindowStatus.DeviceClockWrong is true.
//
// Both say how far off from WindowStatus.DeviceClockSkewMillis: to the minute,
// positive when the device is ahead. DeviceClockFormat.h words it with
// Windows' own formatter.
//
// Pure and portable, no Windows header: tools/device-clock-tests.cpp runs the
// turns on any host, and `urnetworkd selftest` runs them against the SDK's own
// DeviceClockWrongOnStall.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string_view>

namespace urnw::device_clock {

// the window's stall reason on a device whose clock is wrong (connect
// WindowStallDeviceClockWrong)
inline constexpr std::string_view kStallReason = "device-clock-wrong";

// How far off, in the units the message names: whole days, hours and minutes
// of |skewMillis|, to the nearest minute (the sdk already rounds to it).
struct Parts {
  int64_t days = 0;
  int64_t hours = 0;
  int64_t minutes = 0;

  bool operator==(const Parts&) const = default;
};

constexpr Parts PartsOf(int64_t skewMillis) {
  // |INT64_MIN| does not fit; no clock is that far off
  const uint64_t magnitude = skewMillis < 0 ? 0 - static_cast<uint64_t>(skewMillis)
                                            : static_cast<uint64_t>(skewMillis);
  const uint64_t totalMinutes = (magnitude + 30'000) / 60'000;
  return {.days = static_cast<int64_t>(totalMinutes / (24 * 60)),
          .hours = static_cast<int64_t>(totalMinutes / 60 % 24),
          .minutes = static_cast<int64_t>(totalMinutes % 60)};
}

// One window status snapshot, as the connect page reads it.
struct Snapshot {
  // the sdk's DeviceClockWrongOnStall(previous reason, this reason): the
  // reason has just turned to device-clock-wrong
  bool turned = false;
  // the reason is device-clock-wrong now (DeviceClockWrongOnStall("", reason))
  bool diagnosis = false;
  // a connection is up (the aggregate health reads Connected or Degraded)
  bool connected = false;
  // WindowStatus.DeviceClockWrong and WindowStatus.DeviceClockSkewMillis
  bool clockWrong = false;
  int64_t skewMillis = 0;
};

// What the snapshot shows.
struct Shown {
  // the prompt is open with the clock message
  bool prompt = false;
  // the connect page's banner shows the clock message
  bool banner = false;
  // the skew the message words; never 0 while either shows
  int64_t skewMillis = 0;

  bool operator==(const Shown&) const = default;
};

// The prompt's turns. Not thread-safe: the UI thread's.
class Notice {
 public:
  Shown Note(const Snapshot& snapshot) {
    if (snapshot.skewMillis != 0) skewMillis_ = snapshot.skewMillis;
    // once per turn, as the can't-reach prompt is raised; a turn whose status
    // has no skew yet (the diagnosis and the measure are read at different
    // moments) opens the prompt with the first status that has one
    if (snapshot.turned) pending_ = true;
    if (!snapshot.diagnosis) {
      pending_ = false;
      open_ = false;
    }
    if (pending_ && snapshot.skewMillis != 0) {
      pending_ = false;
      open_ = true;
    }
    Shown shown;
    shown.prompt = open_;
    shown.banner = !open_ && snapshot.connected && snapshot.clockWrong && snapshot.skewMillis != 0;
    if (shown.prompt || shown.banner) shown.skewMillis = skewMillis_;
    return shown;
  }

  // The user closed the prompt: it stays closed until the next turn.
  void Closed() {
    open_ = false;
    pending_ = false;
  }

 private:
  bool pending_ = false;
  bool open_ = false;
  // the latest skew a status carried
  int64_t skewMillis_ = 0;
};

}  // namespace urnw::device_clock
