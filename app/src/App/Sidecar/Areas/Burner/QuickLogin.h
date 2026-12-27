// Find a login: a small window over any program, that a shortcut or Burner settings opens.
// The person types a few letters and copies a user name, a password or a one-time code, or
// has it typed into the window that was in front as they pressed the shortcut. A password
// and a code take this computer's unlock each time, whose prompt is the daemon's own
// (DESIGN.md §15.8).
//
// What is copied stays out of the clipboard's history and off the person's other devices,
// and goes off the clipboard when its time is over or the app ends, if it is still there.
// What is typed goes into that one window: where another came to the front meanwhile,
// nothing is typed. The window is in no picture of the screen, and nothing here is logged.
//
// One for as long as the app runs, there and with its shortcut only while this computer has
// the person's sidecar. UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>

#include "Sidecar/Areas/Burner/QuickLoginPlatform.h"
#include "Sidecar/Areas/Burner/QuickLoginRules.h"
#include "Sidecar/Host/SidecarHost.h"

namespace urnw::sidecar::burner {

class QuickLogin {
 public:
  explicit QuickLogin(SidecarHost& host);
  ~QuickLogin();
  QuickLogin(const QuickLogin&) = delete;
  QuickLogin& operator=(const QuickLogin&) = delete;

  // The app's own, null before it is there and once the app ends.
  static QuickLogin* Current();

  // The host's state or its sidecar changed.
  void OnHost();
  // Windows locked the session: the window goes.
  void OnLocked();
  // Whether there is something to look in now.
  bool isOn() const { return on_; }
  // The window, over what is in front now.
  void Open();

  // ---- the shortcut ----
  // Those that the person can choose, the one that opens the window, null for none, and
  // whether another program has it.
  std::vector<const quick::Shortcut*> shortcuts() const;
  const quick::Shortcut* shortcut() const;
  bool shortcutTaken() const { return taken_; }
  // By its id, or quick::kNoShortcut.
  void SetShortcut(const std::string& id);

 private:
  class Window;

  void Register();
  void ClearLater(int64_t seconds);

  SidecarHost& host_;
  std::string kept_;
  bool on_ = false;
  bool taken_ = false;
  quick::HiddenWindow hidden_;
  // on hidden_, so it goes first
  quick::QuickClipboard clipboard_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer clearing_{nullptr};
  std::unique_ptr<Window> window_;
};

}  // namespace urnw::sidecar::burner
