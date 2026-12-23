// The welcome offer's supporting lines (mmm/onboarding/PLAN.md "in-app offer
// screen"), shared by every surface that prints the offer — the onboarding
// welcome page under the plan picker, the final offer page, and the upgrade
// sheet — so the deadline, the trial timeline and the terms cannot drift
// (the Linux OfferCard, ported):
//
//   Available until <local date, time>        (static: never a countdown)
//   Today     Free trial starts
//   Day 12    Reminder before the charge
//   Day 14    $30 for the year, cancel anytime before
//   14 days free, then $30 for your first year, then $40/year. Cancel anytime.
//
// The compact form (the upgrade sheet) is the deadline line and the terms
// only. All texts come from the store; the numbers from the offer and tier,
// the trial's from the server (PriceTierView::yearlyTrialDays): with no trial
// the timeline, which describes one, is not shown, and the terms are what is
// billed today and the renewal (plan_terms_first_year_billed_today):
//
//   $30 billed today for your first year, then $40/year. Cancel anytime.
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "PricePresentation.h"

namespace urnw {

// The plan cards' texts for a tier and (optionally) the offer, composed from
// the store's strings. One composer, so the picker and the offer page agree.
struct PlanCardTexts {
  winrt::hstring yearlyPrice;       // "$40/year" | "$30 for your first year"
  winrt::hstring yearlySecondary;   // "" | "then $40/year" (no saving: no badge, owner 2026-12-19)
  // yearlySecondary is the offer's renewal price ("then $40/year"), which a
  // coin's card does not print (crypto-pay §6.1)
  bool yearlySecondaryRenews = false;
  winrt::hstring yearlyEquivalent;  // "≈ $3.34/month · billed once a year" or ""
  winrt::hstring yearlyTrial;       // "Includes 14 day free trial", "" with no trial
  winrt::hstring trialNote;         // "The free trial needs a card. ...", "" for none
  winrt::hstring monthlyPrice;      // "$5/month"
  winrt::hstring monthlyLine;       // "Billed monthly · cancel anytime"
};
PlanCardTexts ComposePlanCardTexts(const PriceTierView& tier, const OfferView& offer);

// The terms of a yearly plan by card that is charged today, for the price a page
// shows (OfferPageFor): with the welcome offer its first year, then the renewal.
winrt::hstring PaidTodayTerms(const OfferPage& page);

// The offer's deadline as the store's sentence, in the user's locale and
// local time zone ("" when the offer has no usable expiry).
winrt::hstring OfferDeadlineText(const OfferView& offer);
// Seconds until the offer expires (0 when unknown or past).
int64_t OfferExpiresInSeconds(const OfferView& offer);

// The offer lines as a block the host appends; Update reprints them.
class OfferLines {
 public:
  winrt::Microsoft::UI::Xaml::Controls::StackPanel Build(bool compact);
  // Reprints the lines; the trial is the tier's (yearlyTrialDays). With no
  // active offer (OfferPageFor) the lines are the regular year's: no deadline,
  // the yearly price on the charge day, and the yearly plan's terms.
  void Update(const OfferView& offer, const PriceTierView& tier);
  winrt::Microsoft::UI::Xaml::Controls::StackPanel Root() const { return root_; }
  // The trial timeline and the terms describe the card subscription (a trial,
  // then a charge, then renewals); a coin buys one year once (crypto-pay
  // §6.1), so while one is selected they go and only the deadline stays.
  // The timeline also goes while the tier states no trial (Update).
  void SetCardTermsShown(bool shown);

 private:
  winrt::Microsoft::UI::Xaml::Controls::StackPanel root_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock deadline_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel timeline_{nullptr};  // the full form only
  // the timeline's reminder row (only for a trial longer than the reminder's
  // lead) and its two day labels, which Update numbers from the trial
  winrt::Microsoft::UI::Xaml::Controls::Grid reminderRow_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock reminderDay_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock chargeDay_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock chargeLine_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock terms_{nullptr};
  bool cardTermsShown_ = true;  // SetCardTermsShown
  int64_t trialDays_ = 0;       // Update: the tier's yearly trial
};

}  // namespace urnw
