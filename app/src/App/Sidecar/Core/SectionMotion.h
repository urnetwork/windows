// How Bot's spiral and Burner's wheel move while there is work, and how they come to rest
// (sidecar/DESIGN-ICON.md 2 and 3; the formulas are those of the approved page). Movement
// means that work is happening now, so both stop when it does, each at a place of rest:
// the spiral with its open end where it always is, the wheel with a face on top.
//
// Time is in seconds, of any clock that only goes forward. UI thread only.
// Pure and header-only: tools/sidecar-core-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>

namespace urnw::sidecar {

struct SectionMotionSettings {
  // degrees a second, a turn in 4 s
  double spinSpeed = 90;
  // how fast it gets there: within a second
  double spinGain = 4;
  // from one drawing to the other
  double fadeSeconds = 0.6;
  // from one face to the next, and how much of that it moves
  double faceSeconds = 1.5;
  double faceMoves = 0.55;
};

inline constexpr SectionMotionSettings kSectionMotion{};

inline double EaseInOut(double v) {
  v = std::clamp(v, 0.0, 1.0);
  return v * v * (3 - 2 * v);
}

// Bot's angle, in degrees clockwise. What turns the picture is the compositor: it gets the
// way from here on, and nothing runs in the app meanwhile.
class SpiralClock {
 public:
  bool working() const { return working_; }

  void SetWorking(bool working, double now) {
    if (working_ == working) return;
    // from where it is, at the speed it has
    const double angle = AngleAt(now);
    speed_ = SpeedAt(now);
    angle_ = std::fmod(angle, 360);
    since_ = now;
    working_ = working;
    if (!working_) speed_ = angle_ == 0 ? 0 : std::clamp(speed_, 0.3 * kSectionMotion.spinSpeed, kSectionMotion.spinSpeed);
  }

  double AngleAt(double now) const {
    const double t = std::max(0.0, now - since_);
    const SectionMotionSettings& s = kSectionMotion;
    if (working_) return angle_ + s.spinSpeed * t - (s.spinSpeed - speed_) / s.spinGain * (1 - std::exp(-s.spinGain * t));
    if (angle_ == 0) return 0;
    const double steady = SteadySeconds();
    if (t < steady) return angle_ + speed_ * t;
    const double left = (SlowsFrom() + 4) * std::exp(-2 * (t - steady)) - 4;
    return left <= 0 ? 360 : 360 - left;
  }

  double SpeedAt(double now) const {
    const double t = std::max(0.0, now - since_);
    const SectionMotionSettings& s = kSectionMotion;
    if (working_) return s.spinSpeed - (s.spinSpeed - speed_) * std::exp(-s.spinGain * t);
    if (angle_ == 0 || RestsAt() <= now) return 0;
    return t < SteadySeconds() ? speed_ : 2 * (360 - AngleAt(now)) + 8;
  }

  // When it stands still again, with its open end in its place; never while it works.
  double RestsAt() const {
    if (working_) return std::numeric_limits<double>::infinity();
    if (angle_ == 0) return since_;
    return since_ + SteadySeconds() + 0.5 * std::log((SlowsFrom() + 4) / 4);
  }

 private:
  // The degrees that are left as it starts to slow down: from there its speed is 8 a second
  // and 2 more for each of them.
  double SlowsFrom() const { return std::min(360 - angle_, std::max(0.0, (speed_ - 8) / 2)); }
  double SteadySeconds() const { return speed_ <= 0 ? 0 : (360 - angle_ - SlowsFrom()) / speed_; }

  bool working_ = false;
  double since_ = 0;
  double angle_ = 0;
  double speed_ = 0;
};

inline constexpr size_t kFaceCount = 6;

// Burner's wheel: one face at a time comes to the top, and holds.
class WheelClock {
 public:
  bool working() const { return working_; }
  void SetWorking(bool working) {
    working_ = working;
    Rest();
  }

  void Advance(double seconds) {
    const double step = std::max(0.0, seconds) / kSectionMotion.faceSeconds;
    if (working_) {
      at_ = std::fmod(at_ + step, static_cast<double>(kFaceCount));
      return;
    }
    if (at_ == std::floor(at_)) return;
    at_ = std::min(std::floor(at_) + kSectionMotion.faceMoves, at_ + step);
    Rest();
  }

  // The faces that have gone by: a whole number while one holds.
  double turn() const {
    const double whole = std::floor(at_);
    return whole + EaseInOut((at_ - whole) / kSectionMotion.faceMoves);
  }

  // Whether the next moment has another picture.
  bool moves() const {
    const double part = at_ - std::floor(at_);
    return part < kSectionMotion.faceMoves && (working_ || 0 < part);
  }
  // Until a face that holds goes on, while there is work.
  double holdSeconds() const { return (std::floor(at_) + 1 - at_) * kSectionMotion.faceSeconds; }
  // That time is over.
  void EndHold() { at_ = std::fmod(std::floor(at_) + 1, static_cast<double>(kFaceCount)); }

 private:
  // the face that has come to the top stays there
  void Rest() {
    const double whole = std::floor(at_);
    if (!working_ && kSectionMotion.faceMoves <= at_ - whole) at_ = std::fmod(whole + 1, static_cast<double>(kFaceCount));
  }

  bool working_ = false;
  double at_ = 0;
};

// A face of the wheel in the drawings' units, from the box's center with y down. `lit` is the
// solid head's strength, `waiting` the ring's or the dot's.
struct WheelFace {
  double x = 0;
  double y = 0;
  double radius = 0;
  double lit = 0;
  double waiting = 0;
};

inline std::array<WheelFace, kFaceCount> WheelAt(double turn, bool tiny) {
  constexpr double kStep = 2 * std::numbers::pi / kFaceCount;
  std::array<WheelFace, kFaceCount> faces;
  for (size_t i = 0; i < kFaceCount; ++i) {
    const double angle = kStep * (static_cast<double>(i) + turn);
    const double steps = std::acos(std::clamp(std::cos(angle), -1.0, 1.0)) / kStep;
    const double top = EaseInOut(1 - steps);
    const double out = 9.6 + (tiny ? 0.2 : 0.4) * top;
    const double lit = EaseInOut((top - 0.35) / 0.3);
    faces[i] = {.x = out * std::sin(angle),
                .y = 1.1 - out * std::cos(angle),
                .radius = tiny ? 2.5 + 3.7 * top : 3.45 + 1.75 * top,
                .lit = lit,
                .waiting = 0.8 * (1 - lit)};
  }
  return faces;
}

}  // namespace urnw::sidecar
