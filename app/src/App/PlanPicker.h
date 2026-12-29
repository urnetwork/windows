// The plan picker the onboarding welcome page and the upgrade sheet share:
// the yearly plan in the Pro-gold dress (the billed price, the monthly
// equivalent under it, the free trial line, the halo) selected by default,
// the monthly plan plain below it with no trial. No badge on either card
// (owner, 2026-12-19: "No badge at all": no saving and no Best value pill).
// ONE implementation, so the two surfaces cannot drift in order, default,
// copy or the CTA label rule (yearly -> "Start free
// trial", monthly -> "Subscribe": only the yearly plan carries the trial, and
// only while the server states one, PriceTierView::yearlyTrialDays). Under the
// cards, while the yearly plan is selected, the line about that trial: one per
// account and per card, or that this account already had its one
// (PriceTierView::trialNoteKey).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include "OfferCard.h"  // PlanCardTexts
#include "PricePresentation.h"
#include "Theme.h"

namespace urnw {

class PlanPicker {
 public:
  // Builds the plans block (the halo, the yearly card, the monthly card) and
  // returns it for the host to place.
  winrt::Microsoft::UI::Xaml::Controls::Grid Build();
  bool Yearly() const { return state_->yearly; }
  // Select a plan programmatically: repaints, does NOT fire onSelect (the
  // host sets its own CTA label from CtaLabel).
  void Select(bool yearly);
  void SetEnabled(bool enabled);
  // The CTA label for a selection: only the yearly plan carries the trial,
  // and only a trial the server states (trialDays, 0 for none).
  static winrt::hstring CtaLabel(bool yearly, int64_t trialDays);
  // The yearly plan's trial the cards print, in days (SetPrices; 0 for none).
  int64_t TrialDays() const { return state_->trialDays; }
  // Reprints both cards from the price tier and, while it is active, the
  // welcome offer (the yearly card becomes the offer card: first-year price,
  // then the regular price, the trial line while the tier states a trial).
  // Called by the host from the balance store's feed; the picker starts on
  // the standard tier, with no trial until the server states one.
  void SetPrices(const PriceTierView& tier, const OfferView& offer);
  void SetTexts(const PlanCardTexts& texts);
  // A coin is the payment method (crypto-pay CONTRACT §6.1: no coin sells
  // monthly): the monthly card greys out, reads pay_method_card_only_monthly
  // and takes no taps, and the selection moves to yearly (repaints, does NOT
  // fire onSelect: the host sets its own CTA). false gives Card's cards back.
  void SetCardOnlyMonthly(bool cardOnly);
  // No trial or renewal wording while a coin is selected (crypto-pay §6.1:
  // a coin buys one year once): false takes the trial line and the offer's
  // renewal price off the yearly card (cryptopay::YearlyCardSlots), keeping
  // their room so the cards keep their height. The price stays.
  void SetCardTermsShown(bool shown);
  // The halo behind the yearly card, for a host that pulses it (onboarding).
  winrt::Microsoft::UI::Xaml::Shapes::Rectangle Halo() const { return state_->halo; }
  // The halo's pulse (opacity 0.6 <-> 1.0 over 2.2 s, forever): one definition,
  // so every host that shows the picker breathes the same way. The host owns
  // the storyboard: Begin() once the halo is loaded, Stop() when it hides.
  winrt::Microsoft::UI::Xaml::Media::Animation::Storyboard HaloPulse() const;

  // Fired on a tap, after the selection changed.
  std::function<void(bool yearly)> onSelect;

 private:
  // The XAML handlers capture this weakly: a card tapped after its host is
  // gone must not touch freed memory.
  struct State {
    bool yearly = true;
    winrt::Microsoft::UI::Xaml::Controls::Border yearlyCard{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border monthlyCard{nullptr};
    winrt::Microsoft::UI::Xaml::Shapes::Ellipse yearlyDot{nullptr};
    winrt::Microsoft::UI::Xaml::Shapes::Ellipse monthlyDot{nullptr};
    winrt::Microsoft::UI::Xaml::Shapes::Rectangle halo{nullptr};
    // the selection pink laid over the gold halo and ground while the yearly
    // card is selected, so the selection language survives the gold dress
    winrt::Microsoft::UI::Xaml::Shapes::Rectangle haloSelected{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border yearlyTint{nullptr};
    // the card lines SetTexts reprints, the yearly card's four text blocks
    // top to bottom (cryptopay::YearlyCardSlots says which line each prints:
    // a coin's card moves the equivalent up into the secondary's block); the
    // reserved copies size the monthly card like the yearly one
    winrt::Microsoft::UI::Xaml::Controls::TextBlock yearlyPrice{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock yearlySecondary{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock yearlyEquivalent{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock yearlyTrial{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock monthlyPrice{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock monthlyLine{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock trialNote{nullptr};
    std::vector<winrt::Microsoft::UI::Xaml::Controls::TextBlock> reserved;
    std::function<void(bool yearly)>* onSelect = nullptr;
    // the texts SetTexts last printed, printed again when the method changes
    PlanCardTexts texts;
    bool cardOnlyMonthly = false;  // SetCardOnlyMonthly
    bool cardTermsShown = true;    // SetCardTermsShown
    bool enabled = true;           // SetEnabled
    int64_t trialDays = 0;         // SetPrices: the tier's yearly trial
  };
  static winrt::Microsoft::UI::Xaml::Controls::Border BuildCard(std::shared_ptr<State> const& state,
                                                                bool yearly);
  static void Apply(State const& state);
  // the cards' lines from state.texts, with the coin's overrides
  static void Print(State const& state);
  // the line about the yearly plan's trial: not beside the monthly plan or a coin
  static void ApplyTrialNote(State const& state);
  // the cards take taps while enabled, and the monthly one only for Card
  static void ApplyHitTest(State const& state);

  std::shared_ptr<State> state_ = std::make_shared<State>();
  // fills the pink halo again at a change of theme: a gradient's stops do not
  // follow the theme by themselves (Build)
  theme::Subscription themeSubscription_;
};

}  // namespace urnw
