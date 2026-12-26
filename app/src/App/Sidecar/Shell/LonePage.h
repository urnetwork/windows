// One of the sidecar's pages that is there without its shell, over everything the window
// shows: the compute balance (T7), opened from its bar while the gate is closed, or over
// the first introduction, which covers the shell. Back takes it away, and what it was
// opened from is there as it was left.
//
// With a shell it takes that one's plans, whose sheet stands over this page too. Without
// one it draws the sheet of the plans it is given, so that what is for sale here is so in
// every state of the app.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Compute/PlanSheet.h"
#include "Sidecar/Core/InSight.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Plans.h"
#include "Sidecar/Shell/Screen.h"
#include "UrComponents.h"

namespace urnw::sidecar {

class LonePage : public std::enable_shared_from_this<LonePage> {
 public:
  struct Callbacks {
    // Back: the page asks to be taken away.
    std::function<void()> back;
    // A link of the page's leads elsewhere, so it asks to be taken away for good.
    std::function<void(Section, std::vector<Route>)> follow;
    // whether there is a shell that such a link opens in
    std::function<bool()> hasShell;
    // the window's single-sheet gate: one ContentDialog at a time
    std::function<bool()> sheetOpen;
    std::function<void(bool open)> setSheetOpen;
  };

  // Opens in `over`, an empty grid that covers the window's content. `drawsSheet`: nobody
  // else shows what `plans` has open.
  static std::shared_ptr<LonePage> Open(SidecarHost& host, winrt::Microsoft::UI::Xaml::Controls::Grid over,
                                        const Areas::Factory& make, std::shared_ptr<Plans> plans, bool drawsSheet,
                                        Callbacks callbacks, const Sight& sight);
  ~LonePage();
  LonePage(const LonePage&) = delete;
  LonePage& operator=(const LonePage&) = delete;

  // Leaves `over` empty, and draws no more. The press that asked for it may be a button of
  // the page's, still in its handler: the page itself goes after that.
  void Leave();
  // For a dialog of the app's in the plan sheet's place.
  void CloseSheet(std::function<void()> then);
  // What the shell's calls of the same names do for its screens.
  void OnHost();
  void SetSight(const Sight& sight);

 private:
  LonePage(SidecarHost& host, winrt::Microsoft::UI::Xaml::Controls::Grid over, std::shared_ptr<Plans> plans,
           Callbacks callbacks);

  void Build(const Areas::Factory& make, bool drawsSheet, const Sight& sight);
  void BuildKeys();
  ScreenContext Context();
  void GoBack();
  bool ShowDialog(const winrt::Microsoft::UI::Xaml::Controls::ContentDialog& dialog);
  winrt::fire_and_forget RunDialog(winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog);

  SidecarHost& host_;
  const winrt::Microsoft::UI::Xaml::Controls::Grid over_;
  const std::shared_ptr<Plans> plans_;
  const Callbacks callbacks_;
  bool left_ = false;
  // all of it, and with it the keys
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  winrt::Microsoft::UI::Xaml::UIElement::PointerPressed_revoker pointerPressed_;
  std::unique_ptr<urnw::kit::Snackbar> told_;
  // the question or the sheet that is open
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog sheet_{nullptr};
  std::unique_ptr<compute::PlanSheet> planSheet_;
  std::shared_ptr<Screen> screen_;
};

}  // namespace urnw::sidecar
