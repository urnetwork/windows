// When a click outside a dialog closes it (mmm/DESIGNSTYLE.md "Dialogs close
// with a click outside or Escape"), as pure rules. WinUI's Tapped already says
// that the click began and ended there with the main button, a finger or a pen,
// and was no drag; what is left is that it is neither the click that opened the
// dialog nor the one that only brought the app to the front. DialogDismiss.cpp
// feeds it the events.
//
// Pure, no Windows dependencies; tools/dialog-dismiss-tests.cpp is the spec.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <limits>

namespace urnw::dismiss {

inline constexpr int64_t kNever = std::numeric_limits<int64_t>::min();

// A press this soon after the app came back to the front is the click that
// brought it there.
inline constexpr int64_t kReturnMillis = 300;

// One open dialog. Times are milliseconds of one monotonic clock.
class OutsideClick {
 public:
  // The dialog appeared. A press within `openingMillis` (the double-click time)
  // belongs to the click that opened it.
  void Shown(int64_t openingMillis, int64_t now) {
    readyAt_ = now + openingMillis;
    pressedAt_ = kNever;
  }

  // A press began outside the dialog.
  void Pressed(int64_t now) { pressedAt_ = now; }

  // It ended there as a click: whether that closes the dialog. `returnedAt` is
  // when the app last came to the front, or kNever.
  bool Tapped(int64_t returnedAt) {
    const int64_t pressedAt = pressedAt_;
    pressedAt_ = kNever;
    if (pressedAt == kNever || pressedAt < readyAt_) return false;
    return returnedAt == kNever || returnedAt + kReturnMillis <= pressedAt;
  }

 private:
  int64_t readyAt_ = 0;
  int64_t pressedAt_ = kNever;
};

}  // namespace urnw::dismiss
