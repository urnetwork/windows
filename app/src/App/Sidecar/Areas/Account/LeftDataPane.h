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

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>

#include "Sdk.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {

using LeftData = urnet::SidecarLeftData;

enum class LeftDataStep { Closed, Asks, Erasing, Failed, Erased };

struct LeftDataQuestion {
  // what was left when it opened
  LeftData left;
  // the ids of the rows to erase, all of them at first
  std::set<std::string> chosen;
};
LeftDataQuestion AskAbout(const LeftData& left);

struct LeftDataActs {
  std::function<void(const std::string& id, bool on)> choose;
  std::function<void()> erase;
};
// The question, its erase and what came of it.
SheetParts LeftDataSheet(LeftDataStep step, const LeftDataQuestion& asked, const LeftDataActs& acts);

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

  // Nobody is signed in, and the sign-in page is what the person sees. Each time it comes
  // to be seen it looks again.
  void Set(bool signedOut, bool seen);
  // The button's press.
  void Ask();

 private:
  void Look();
  void Choose(const std::string& id, bool on);
  void Erase();
  void Erased(const std::optional<urnet::SidecarResult>& result, bool failed);
  void Offer(const LeftData& left);
  void SetStep(LeftDataStep step);
  bool ShowDialog(const winrt::Microsoft::UI::Xaml::Controls::ContentDialog& dialog);
  // `ask` on a daemon of its own, which is nobody's sign-in's, on the worker. Where none
  // opens `without` runs on the UI thread.
  void WithDaemon(std::function<void(const std::shared_ptr<urnet::SidecarDaemon>& daemon)> ask,
                  std::function<void()> without);

  SidecarHost& host_;
  const kit::FrameworkElement over_;
  const Callbacks callbacks_;
  const Loops loops_;
  bool signedOut_ = false;
  bool seen_ = false;
  LeftData left_;
  LeftDataQuestion asked_;
  LeftDataStep step_ = LeftDataStep::Closed;
  // which look is the last: an answer to one before it says nothing any more
  int64_t looks_ = 0;
  SheetSlot sheet_;
  // for an answer that comes after the window went
  const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

}  // namespace urnw::sidecar::account
