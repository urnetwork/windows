// The two clocks that tell the computer's sleep (slow::SleepMeter), in
// milliseconds since it started: one counts the time asleep, the other does not.
// Setting the system time moves neither.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace urnw {

inline int64_t CountingMillis() { return static_cast<int64_t>(::GetTickCount64()); }

inline int64_t StoppingMillis() {
  ULONGLONG hundredNanos = 0;
  ::QueryUnbiasedInterruptTime(&hundredNanos);
  return static_cast<int64_t>(hundredNanos / 10'000);
}

}  // namespace urnw
