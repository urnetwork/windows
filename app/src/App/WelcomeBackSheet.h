// The in-app re-engagement's welcome back (owner's go, 2026-11-30): the sheet
// on the first start after 30 days without a connection. The sdk decides when
// it shows and records what the user did there (ReengageInApp.h); this is its
// words and buttons.
//
// What changed since the last connection that applies to this device (the
// sdk's items, in its order), or that the connection is ready; a Connect
// button; and the five optional one-tap answers to "Why did you stop?" in the
// sdk's order, each sent as it is tapped and then thanked for. Something else
// also opens the feedback page, which closes the sheet.
//
// A ContentDialog on the brand sheet surface, built in code and held by the
// window while it shows, in the single-sheet gate
// (MainWindow::ShowWelcomeBackSheet). The sdk hears that it showed from its
// Opened event, so a sheet that never opened records nothing; what its close
// meant is settled once ShowAsync returns (Settle), from the result every
// dismissal returns: a hide to the tray never raises CloseButtonClick. The
// sheet connects nothing itself (the window runs its Connect once it has
// closed), and nothing here disconnects.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <string>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "ReengageInApp.h"

namespace urnw {

class WelcomeBackSheet : public std::enable_shared_from_this<WelcomeBackSheet> {
 public:
  // What the window does once the sheet has closed.
  enum class Outcome {
    // the sheet never opened: nothing was shown, nothing to do
    None,
    // Connect: the app's one-tap connect
    Connect,
    // Not now, Esc or a hide to the tray
    Dismissed,
    // Something else: the feedback page
    Feedback,
  };

  static std::shared_ptr<WelcomeBackSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, std::shared_ptr<ReengageInApp> reengage,
      urnet::ReengageWelcomeBack const& welcomeBack);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }

  // The sheet closed with `result`: Connect is recorded as the sheet's connect,
  // anything else as its dismissal. Nothing for a sheet that never opened.
  Outcome Settle(winrt::Microsoft::UI::Xaml::Controls::ContentDialogResult result);

 private:
  explicit WelcomeBackSheet(std::shared_ptr<ReengageInApp> reengage)
      : reengage_(std::move(reengage)) {}

  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root,
             urnet::ReengageWelcomeBack const& welcomeBack);
  void OnOpened();
  // A tap on an answer: sent once, then the thanks in the answers' place.
  void Answer(std::string const& reason);

  std::shared_ptr<ReengageInApp> reengage_;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel answers_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock thanks_{nullptr};
  // the dialog opened, and the sdk was told
  bool shown_ = false;
  bool answered_ = false;
  // Something else was tapped: the feedback page once the sheet has closed
  bool openFeedback_ = false;
};

}  // namespace urnw
