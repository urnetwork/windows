// What earlier sign-ins left on this computer, and its erase, on the screen where nobody is
// signed in: the person may have no way back to it. The sign-in page has a quiet button
// where something is left. Its question names each network there is something of, so that
// nobody loses a second one by an answer about the first, and says what is lost.
//
// The erase stands behind the question's red button alone: nothing here starts it by
// itself, and no link, notification, agent or other device does. It needs no sign-in, no
// passkey and no network. Neither a size, a name nor an id is logged.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>

#include "Sdk.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {

struct LeftDataActs {
  std::function<void(const std::string& id, bool on)> choose;
  std::function<void()> erase;
};
// The question, its erase and what came of it, for a snapshot that has one of them.
SheetParts LeftDataSheet(const urnet::SidecarLeftDataSnapshot& now, const LeftDataActs& acts);

class LeftDataPane {
 public:
  struct Callbacks {
    // whether the sign-in page has the button
    std::function<void(bool offers)> offers;
    // one dialog at a time shows in the window
    std::function<bool()> sheetOpen;
    std::function<void(bool open)> setSheetOpen;
  };
  LeftDataPane(SidecarHost& host, kit::FrameworkElement over, Callbacks callbacks);
  ~LeftDataPane();

  LeftDataPane(const LeftDataPane&) = delete;
  LeftDataPane& operator=(const LeftDataPane&) = delete;

  // Nobody is signed in, and the sign-in page is what the person sees. The sdk looks again
  // each time it comes to be seen.
  void Set(bool signedOut, bool seen);
  // The button's press.
  void Ask();

 private:
  using Snapshot = urnet::SidecarLeftDataSnapshot;
  using Controller = urnet::SidecarLeftDataViewController;

  // Null while there is nothing to say.
  void Draw(const Snapshot* now);
  bool ShowDialog(const winrt::Microsoft::UI::Xaml::Controls::ContentDialog& dialog);

  SidecarHost& host_;
  const kit::FrameworkElement over_;
  const Callbacks callbacks_;
  bool signedOut_ = false;
  bool open_ = false;
  SheetSlot sheet_;
  // last, so it closes while what it draws still stands
  ControllerHolder<Controller, Snapshot> holder_;
};

}  // namespace urnw::sidecar::account
