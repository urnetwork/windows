// What Find a login (QuickLogin.h) works out for itself: the shortcuts that can open it and
// the one that does, which row is chosen, what Enter copies, and what can be typed into
// another program.
//
// WinRT-free: tools/sidecar-quick-login-tests.cpp runs it.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace urnw::sidecar::burner::quick {

// ---- the shortcut --------------------------------------------------------------

struct Shortcut {
  // kept for the person, and the key of the choice
  const char* id;
  // the keys as Windows' own menus write them
  const wchar_t* words;
  bool control;
  bool alt;
  bool shift;
  // Windows' number of the last key: a letter's is its capital's code
  unsigned key;
};

inline constexpr unsigned kSpaceKey = 0x20;

// The first that fits is the one until the person chooses.
inline constexpr std::array<Shortcut, 5> kShortcuts{{
    {"ctrl-alt-l", L"Ctrl+Alt+L", true, true, false, L'L'},
    {"ctrl-alt-p", L"Ctrl+Alt+P", true, true, false, L'P'},
    {"ctrl-shift-l", L"Ctrl+Shift+L", true, false, true, L'L'},
    {"ctrl-alt-space", L"Ctrl+Alt+Space", true, true, false, kSpaceKey},
    {"ctrl-shift-space", L"Ctrl+Shift+Space", true, false, true, kSpaceKey},
}};

// The person turned it off.
inline constexpr std::string_view kNoShortcut = "off";

inline const Shortcut* ShortcutOf(std::string_view id) {
  const auto found = std::find_if(kShortcuts.begin(), kShortcuts.end(), [&](const Shortcut& it) { return it.id == id; });
  return found == kShortcuts.end() ? nullptr : &*found;
}

// Those that the person can choose. Ctrl+Alt is AltGr, and with it a Polish keyboard writes
// ł on L: a shortcut that writes a character on a keyboard of this computer, by `writes`,
// would take that away in every program, so it isn't there. The one that they chose is.
template <class Writes>
std::vector<const Shortcut*> OfferedShortcuts(std::string_view kept, Writes&& writes) {
  std::vector<const Shortcut*> offered;
  for (const Shortcut& shortcut : kShortcuts) {
    if (shortcut.id == kept || !writes(shortcut)) offered.push_back(&shortcut);
  }
  return offered;
}

// The one that opens the window; null for none. `kept` is what the person chose, "" for
// nothing yet, and what a later version wrote counts as nothing.
inline const Shortcut* ShortcutNow(std::string_view kept, const std::vector<const Shortcut*>& offered) {
  if (kept == kNoShortcut) return nullptr;
  if (const Shortcut* own = ShortcutOf(kept)) return own;
  return offered.empty() ? nullptr : offered.front();
}

// ---- the list ------------------------------------------------------------------

// The row chosen after a press of Up or Down among `count` rows: it goes round.
inline size_t Step(size_t chosen, int step, size_t count) {
  if (count == 0) return 0;
  if (count <= chosen) return 0 < step ? 0 : count - 1;
  if (0 < step) return chosen + 1 == count ? 0 : chosen + 1;
  return chosen == 0 ? count - 1 : chosen - 1;
}

// What Enter copies of a login: its password, else its code, else its user name.
enum class Copies { Password, Code, UserName };
inline Copies EnterCopies(bool hasPassword, bool hasCode) {
  return hasPassword ? Copies::Password : hasCode ? Copies::Code : Copies::UserName;
}

// Why no password or code came, by the id of the computer's unlock; null for an id that is
// no unlock's.
inline const char* UnlockRefusalKey(std::string_view id) {
  if (!id.starts_with("UNLOCK_")) return nullptr;
  if (id == "UNLOCK_OTHER_ASKED") return "unlock_other_asked";
  if (id == "UNLOCK_STILL_OPEN") return "unlock_still_open";
  if (id == "UNLOCK_TOO_MANY") return "unlock_too_many";
  if (id == "UNLOCK_CHANGED") return "unlock_changed";
  // "unlock_keys_lost" names the network, which nothing here has read
  if (id == "UNLOCK_KEYS_LOST") return "sidecar_state_unavailable";
  if (id == "UNLOCK_KEYS_LOST_OTHER") return "unlock_keys_lost_other";
  if (id == "UNLOCK_NO_DISPLAY") return "unlock_no_display";
  if (id == "UNLOCK_NOT_SET_UP") return "unlock_not_set_up";
  if (id == "UNLOCK_NEVER_ASKS") return "unlock_never_asks";
  if (id == "UNLOCK_UNSUPPORTED") return "unlock_unsupported";
  return "unlock_failed";
}

// ---- typing --------------------------------------------------------------------

// Whether `text` can be typed as letters. A line break or a tab in it would press Enter or
// leave the field in the other program, with half of it there.
inline bool CanType(std::wstring_view text) {
  return !text.empty() && std::none_of(text.begin(), text.end(), [](wchar_t c) {
    const auto at = static_cast<char32_t>(c);
    return at < 0x20 || (0x7F <= at && at <= 0x9F) || at == 0x2028 || at == 0x2029;
  });
}

// When the letters may go out. The person's window has to be in front for a few looks on
// end, with none of their own keys down: Enter, still held from this window, would send
// their form, and Ctrl would turn a letter into a command.
class TypingWait {
 public:
  static constexpr int kSteadyLooks = 3;
  static constexpr int kMostLooks = 50;

  enum class Now { Wait, Type, GiveUp };
  Now Look(bool inFront, bool keysHeld) {
    ++looks_;
    steady_ = inFront && !keysHeld ? steady_ + 1 : 0;
    if (kSteadyLooks <= steady_) return Now::Type;
    return kMostLooks <= looks_ ? Now::GiveUp : Now::Wait;
  }

 private:
  int looks_ = 0;
  int steady_ = 0;
};

}  // namespace urnw::sidecar::burner::quick
