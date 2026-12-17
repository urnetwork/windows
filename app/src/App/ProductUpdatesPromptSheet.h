// The one-time prompt after the first good week (owner, 2026-11-30) for a
// network with nowhere to send product updates: it points to the
// product-updates email field in account Settings and collects nothing itself.
// The sdk decides whether it shows and settles it for good once it has
// (ReengageInApp.h); this is its words and buttons.
//
// A ContentDialog on the brand sheet surface, built in code and held by the
// window while it shows, in the single-sheet gate after the welcome-back check
// (MainWindow::OfferProductUpdatesPrompt). The sdk hears that it showed from its
// Opened event, so a sheet that never opened records nothing and a later start
// asks again; what its close meant is settled once ShowAsync returns (Settle),
// from the result every dismissal returns: a hide to the tray never raises
// CloseButtonClick. The window opens Settings once the sheet has closed.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "ReengageInApp.h"

namespace urnw {

class ProductUpdatesPromptSheet : public std::enable_shared_from_this<ProductUpdatesPromptSheet> {
 public:
  // What the window does once the sheet has closed.
  enum class Outcome {
    // the sheet never opened: nothing was shown, nothing to do
    None,
    // Open Settings: Settings at the product-updates row
    OpenSettings,
    // Not now, Esc or a hide to the tray
    Dismissed,
  };

  static std::shared_ptr<ProductUpdatesPromptSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, std::shared_ptr<ReengageInApp> reengage);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }

  // The sheet closed with `result`: the primary button is recorded as the
  // prompt's Open Settings, anything else as its dismissal. Nothing for a
  // sheet that never opened.
  Outcome Settle(winrt::Microsoft::UI::Xaml::Controls::ContentDialogResult result);

 private:
  explicit ProductUpdatesPromptSheet(std::shared_ptr<ReengageInApp> reengage)
      : reengage_(std::move(reengage)) {}

  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  void OnOpened();

  std::shared_ptr<ReengageInApp> reengage_;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  // the dialog opened, and the sdk was told
  bool shown_ = false;
};

}  // namespace urnw
