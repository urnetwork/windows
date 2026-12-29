// "Skip the trial and pay now" (owner 2026-12-23): the second button of every
// page that starts the yearly plan's free trial by card, with the line that
// names today's charge under it. A trial needs a card, so this is also the way
// for everyone who pays with something else. The click starts the same checkout
// without the trial (UpgradeSheet::BeginCheckout).
//
// Whether it stands there is the sdk's rule (urnet::stripeSkipTrialButton, asked
// through SubscriptionBalanceStore::SkipTrialButtonFor). While its answer is on
// the way, and with the monthly plan or a coin chosen, its room stays empty, so
// nothing on the page moves. Linux SkipTrialButton parity.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>

#include <urnetwork_sdk.hpp>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "PricePresentation.h"

namespace urnw {

class SkipTrialButton {
 public:
  // The button and its line, for the host to place; empty room until Update.
  // The host sets onClick.
  winrt::Microsoft::UI::Xaml::Controls::StackPanel Build();
  std::function<void()> onClick;

  // `button`: the sdk's answer. `offer` is the welcome offer as the page shows
  // it, whose first-year price is then today's charge.
  void Update(std::string const& button, const PriceTierView& tier, const OfferView& offer);
  // Held while a checkout opens, so two clicks open one.
  void SetHeld(bool held);

 private:
  void Apply();

  std::string button_ = urnet::StripeSkipTrialButtonRoom;
  bool held_ = false;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel root_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button pay_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock terms_{nullptr};
};

}  // namespace urnw
