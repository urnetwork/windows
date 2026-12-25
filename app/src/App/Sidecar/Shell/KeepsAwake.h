// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <windows.h>

namespace urnw::sidecar {

// Windows doesn't put the computer to sleep by itself while this is on: a computer that
// sleeps reads and sends nothing. UI thread only, and one page has it at a time.
class KeepsAwake {
 public:
  KeepsAwake() = default;
  ~KeepsAwake() { Set(false); }
  KeepsAwake(const KeepsAwake&) = delete;
  KeepsAwake& operator=(const KeepsAwake&) = delete;

  void Set(bool on) {
    if (on == on_) return;
    on_ = on;
    ::SetThreadExecutionState(on ? ES_CONTINUOUS | ES_SYSTEM_REQUIRED : ES_CONTINUOUS);
  }

 private:
  bool on_ = false;
};

}  // namespace urnw::sidecar
