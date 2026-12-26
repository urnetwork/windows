// One of the sidecar's pages by itself, over everything the window shows: the compute
// balance (T7), opened from its bar on the first introduction, which covers the shell, and
// the repair of a Team's sign-in, for an Owner who may be signed in to nothing. Back takes
// it away, and what it was opened from is there as it was left. The plans are the shell's,
// whose sheet stands over this page too; null for a page that sells nothing.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Core/InSight.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Plans.h"
#include "Sidecar/Shell/Screen.h"
#include "UrComponents.h"

namespace urnw::sidecar {

// Which page it is: its screen's route, and the automation id of all of it.
struct LonePlace {
  Route route{"T7", ""};
  winrt::hstring automationId = L"compute.balance.page";
};

class LonePage : public std::enable_shared_from_this<LonePage> {
 public:
  struct Callbacks {
    // Back: the page asks to be taken away.
    std::function<void()> back;
    // A link of the page's leads elsewhere, so it asks to be taken away for good.
    std::function<void(Section, std::vector<Route>)> follow;
    // the window's single-sheet gate: one ContentDialog at a time
    std::function<bool()> sheetOpen;
    std::function<void(bool open)> setSheetOpen;
  };
  // Opens in `over`, an empty grid that covers the window's content.
  static std::shared_ptr<LonePage> Open(SidecarHost& host, winrt::Microsoft::UI::Xaml::Controls::Grid over,
                                        const Areas::Factory& make, std::shared_ptr<Plans> plans,
                                        Callbacks callbacks, const Sight& sight, LonePlace place = {});
  ~LonePage();
  LonePage(const LonePage&) = delete;
  LonePage& operator=(const LonePage&) = delete;

  // Leaves `over` empty, and draws no more. The press that asked for it may be a button of
  // the page's, still in its handler: the page itself goes after that.
  void Leave();
  // What the shell's calls of the same names do for its screens.
  void OnHost();
  void SetSight(const Sight& sight);

 private:
  LonePage(SidecarHost& host, winrt::Microsoft::UI::Xaml::Controls::Grid over, std::shared_ptr<Plans> plans,
           Callbacks callbacks, LonePlace place);

  void Build(const Areas::Factory& make, const Sight& sight);
  void BuildKeys();
  ScreenContext Context();
  void GoBack();
  bool ShowDialog(const winrt::Microsoft::UI::Xaml::Controls::ContentDialog& dialog);
  winrt::fire_and_forget RunDialog(winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog);

  SidecarHost& host_;
  const winrt::Microsoft::UI::Xaml::Controls::Grid over_;
  const std::shared_ptr<Plans> plans_;
  const Callbacks callbacks_;
  const LonePlace place_;
  bool left_ = false;
  // all of it, and with it the keys
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  winrt::Microsoft::UI::Xaml::UIElement::PointerPressed_revoker pointerPressed_;
  std::unique_ptr<urnw::kit::Snackbar> told_;
  // the question or the sheet that is open
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog sheet_{nullptr};
  std::shared_ptr<Screen> screen_;
};

}  // namespace urnw::sidecar
