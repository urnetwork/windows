// What only Windows can do for Find a login (QuickLogin.h): the shortcut that works in every
// program, the window that was in front, typing into it, and a clipboard that keeps nothing.
//
// Nothing here logs a text, a title of a window or the name of a program.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <string_view>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "Sidecar/Areas/Burner/QuickLoginRules.h"

namespace urnw::sidecar::burner::quick {

// Whether these keys write a character on a keyboard that the person has set up.
bool WritesCharacter(const Shortcut& shortcut);

// The shortcut the person chose, "" for nothing yet. Of this Windows user.
std::string KeptShortcut();
void KeepShortcut(std::string_view id);

// A window that nobody sees: the shortcut's, and the clipboard's.
class HiddenWindow {
 public:
  explicit HiddenWindow(std::function<void()> pressed);
  ~HiddenWindow();
  HiddenWindow(const HiddenWindow&) = delete;
  HiddenWindow& operator=(const HiddenWindow&) = delete;

  HWND handle() const { return window_; }
  // Null for none. False where another program has these keys.
  bool SetShortcut(const Shortcut* shortcut);

 private:
  static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wide, LPARAM narrow);

  const std::function<void()> pressed_;
  HWND window_ = nullptr;
  bool registered_ = false;
};

// The window that the person was in as they pressed the shortcut.
class FrontWindow {
 public:
  FrontWindow() = default;
  static FrontWindow Now();

  explicit operator bool() const { return window_ != nullptr; }
  HWND handle() const { return window_; }
  // Another program's, that takes keys from this one: one that runs as administrator
  // doesn't, and Windows wouldn't say so.
  bool CanTypeInto() const { return canType_; }
  // It is there still, the same window of the same process.
  bool IsThere() const;
  bool IsInFront() const { return IsThere() && ::GetForegroundWindow() == window_; }
  void BringBack() const;

 private:
  HWND window_ = nullptr;
  DWORD thread_ = 0;
  DWORD process_ = 0;
  bool canType_ = false;
  // held, so that no other process gets its number
  std::shared_ptr<void> held_;
};

// Whether the person holds a key that would change what is typed, or do something with it.
bool HoldsKeys();
// Types `text` into the window that is in front, in one piece: Windows puts nothing of the
// person's own between its letters. False where it didn't take all of it.
bool TypeText(std::wstring_view text);

// What was copied from here, until its time is over.
class QuickClipboard {
 public:
  // `owner`: a window that puts nothing else there, so what is its own is this copy
  explicit QuickClipboard(HWND owner) : owner_(owner) {}
  ~QuickClipboard() { Clear(); }
  QuickClipboard(const QuickClipboard&) = delete;
  QuickClipboard& operator=(const QuickClipboard&) = delete;

  // A secret goes with the marks that keep it out of the clipboard's history, off the
  // person's other devices and from programs that watch the clipboard; without them it
  // doesn't go at all. False: the clipboard refused it.
  bool Put(std::wstring_view text, bool secret);
  // Takes a secret off again, but not what something else put there since. False where the
  // clipboard is in use: try again.
  bool Clear();

 private:
  const HWND owner_;
  // the last Put was a secret, and nothing took it off
  bool holds_ = false;
};

// Writes zeros over a text before it is let go.
template <class Text>
void Wipe(Text& text) {
  if (!text.empty()) ::SecureZeroMemory(text.data(), text.size() * sizeof(text[0]));
  text.clear();
}

}  // namespace urnw::sidecar::burner::quick
