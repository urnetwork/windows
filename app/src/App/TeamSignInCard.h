// "Continue with your Team's sign-in" beside the person's own ways to sign in, on the page
// with the address and on the password and new-account pages after it: the button, what the
// browser waits for, and why it didn't work. LoginPage has one, which moves with the step.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "TeamSignInFlow.h"

namespace urnw {

class TeamSignInCard {
 public:
  struct Acts {
    // the button, and the browser's page once more
    std::function<void()> open;
    std::function<void()> leave;
  };
  explicit TeamSignInCard(Acts acts);

  // Draws `view` in `host`, an empty panel of the step in view, and takes it from the last.
  // Nothing shows where the address has no Team's sign-in, and at the link, which is the
  // person's own ways again.
  void Show(const winrt::Microsoft::UI::Xaml::Controls::Panel& host, const teamsignin::View& view);
  void Hide();

 private:
  winrt::Microsoft::UI::Xaml::Controls::Panel host_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel root_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock error_;
  winrt::Microsoft::UI::Xaml::Controls::Button button_;
  winrt::Microsoft::UI::Xaml::Controls::ProgressRing ring_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock label_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel browser_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock waits_;
  winrt::Microsoft::UI::Xaml::Controls::Button again_;
  winrt::Microsoft::UI::Xaml::Controls::Button leave_;
};

}  // namespace urnw
