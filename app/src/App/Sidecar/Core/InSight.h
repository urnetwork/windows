// The screens on show, a page or a list with a page beside it, and how the window that
// has them stands.
//
// A screen has left when neither place has it any more, or the window is in the tray, and
// only then are its controllers stopped. One that a wider or narrower window takes from
// one place to the other goes on, and so do those of a minimized window: a stop clears
// what a page shows only once, such as a new key, and the reads of a draft.
//
// UI thread only. Header-only: tools/sidecar-core-tests.cpp runs it over the holder.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <utility>

namespace urnw::sidecar {

struct Sight {
  // not in the tray
  bool shown = false;
  bool minimized = false;
  // another window is in front, or the desktop
  bool behind = false;
};

// Whether Windows may show the window in a small picture of its own, over the taskbar or at
// Alt+Tab. It does so with everything on it, also where the window is left out of captures.
inline bool IsAway(const Sight& sight) { return sight.minimized || sight.behind; }

// Whether the shell covers the screens: while the session is locked, and in an away window
// for as long as a secret stands on one that has nothing to hide it behind.
inline bool Covers(const Sight& sight, bool locked, bool showsSecret) {
  return locked || (IsAway(sight) && showsSecret);
}

// Whether a screen draws what its controllers tell it. In a minimized window that waits
// until the window is back, so a long session costs nothing meanwhile. Not on a screen
// with a secret on it, which goes from there at its own time; nor on one that left, which
// loses what the stop cleared.
inline bool DrawsIn(const Sight& sight, bool showsSecret) {
  return !sight.shown || !sight.minimized || showsSecret;
}

template <class Screen>
class InSight {
 public:
  using ScreenPtr = std::shared_ptr<Screen>;

  // The one beside the page; null for none.
  const ScreenPtr& list() const { return list_; }
  const ScreenPtr& page() const { return page_; }

  void Show(ScreenPtr list, ScreenPtr page, const Sight& sight) {
    for (const ScreenPtr& before : {list_, page_}) {
      if (before && before != list && before != page) before->SetSight({});
    }
    list_ = std::move(list);
    page_ = std::move(page);
    SetSight(sight);
  }

  // The window went to the tray, was minimized, or came back.
  void SetSight(const Sight& sight) const {
    for (const ScreenPtr& now : {list_, page_}) {
      if (now) now->SetSight(sight);
    }
  }

  // Windows locked the session, or the window is away: a secret hides behind its Show.
  void HideSecrets() const {
    for (const ScreenPtr& now : {list_, page_}) {
      if (now) now->HideSecret();
    }
  }

  // Whether a secret is on show.
  bool showsSecret() const { return (list_ && list_->showsSecret()) || (page_ && page_->showsSecret()); }

 private:
  ScreenPtr list_;
  ScreenPtr page_;
};

}  // namespace urnw::sidecar
