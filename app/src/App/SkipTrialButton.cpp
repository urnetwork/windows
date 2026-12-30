// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "SkipTrialButton.h"

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include "OfferCard.h"  // PaidTodayTerms
#include "PageContext.h"
#include "SettingsSheets.h"  // rows::Lookup
#include "UrColors.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;

namespace automation = winrt::Microsoft::UI::Xaml::Automation;

namespace urnw {

StackPanel SkipTrialButton::Build() {
  root_ = StackPanel();
  root_.Spacing(8);
  pay_ = Button();
  const hstring label = pages::Loc("plan_skip_trial_pay_now");
  // it wraps: some languages need two lines in a narrow window
  TextBlock text;
  text.Text(label);
  text.TextWrapping(TextWrapping::Wrap);
  text.TextAlignment(TextAlignment::Center);
  pay_.Content(text);
  automation::AutomationProperties::SetName(pay_, label);
  pay_.HorizontalAlignment(HorizontalAlignment::Stretch);
  // outlined: the page keeps its one filled button
  if (auto style = rows::Lookup(L"UrSecondaryButtonStyle")) pay_.Style(style);
  automation::AutomationProperties::SetAutomationId(pay_, L"acceptance.upgrade.skip-trial");
  // the host owns this and its elements, so the click never outlives it
  pay_.Click([this](auto const&, auto const&) {
    if (onClick) onClick();
  });
  root_.Children().Append(pay_);
  terms_ = TextBlock();
  terms_.FontSize(12);
  terms_.Foreground(colors::MutedBrush());
  terms_.TextWrapping(TextWrapping::Wrap);
  root_.Children().Append(terms_);
  Apply();
  return root_;
}

void SkipTrialButton::Update(std::string const& button, const PriceTierView& tier, const OfferView& offer) {
  button_ = button;
  if (terms_) terms_.Text(PaidTodayTerms(OfferPageFor(offer, tier)));
  Apply();
}

void SkipTrialButton::SetHeld(bool held) {
  held_ = held;
  Apply();
}

void SkipTrialButton::Apply() {
  if (!root_) return;
  const bool shown = button_ == urnet::StripeSkipTrialButtonShown;
  root_.Visibility(button_ == urnet::StripeSkipTrialButtonNone ? Visibility::Collapsed : Visibility::Visible);
  // the room alone is seen, reached and read aloud by nobody
  root_.Opacity(shown ? 1.0 : 0.0);
  root_.IsHitTestVisible(shown);
  pay_.IsEnabled(shown && !held_);
  using automation::Peers::AccessibilityView;
  automation::AutomationProperties::SetAccessibilityView(
      pay_, shown ? AccessibilityView::Content : AccessibilityView::Raw);
  automation::AutomationProperties::SetAccessibilityView(
      terms_, shown ? AccessibilityView::Content : AccessibilityView::Raw);
}

}  // namespace urnw
