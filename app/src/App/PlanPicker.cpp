// SPDX-License-Identifier: MPL-2.0
#include "pch.h"
#include "PlanPicker.h"

#include <array>

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include "CryptoPayPresentation.h"  // the coin's copy rule: YearlyCardSlots
#include "Localization.h"
#include "OfferCard.h"
#include "PageContext.h"
#include "Strings.h"
#include "UrColors.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Media;
using namespace winrt::Microsoft::UI::Xaml::Media::Animation;
using winrt::Windows::Foundation::Point;
using ShapeEllipse = winrt::Microsoft::UI::Xaml::Shapes::Ellipse;
using ShapeRectangle = winrt::Microsoft::UI::Xaml::Shapes::Rectangle;
using urnw::pages::Loc;

namespace urnw {
namespace {

constexpr winrt::Windows::UI::Color kTransparent{0, 0, 0, 0};

// The Best value pill's rim: off-white here; white on the light theme's page,
// so it stays a light rim on the gold.
constexpr colors::ThemeColor kPillRim{{0x73, 0xF8, 0xF8, 0xF8}, {0x73, 0xFF, 0xFF, 0xFF}};

// the halos' alpha at their centre
constexpr uint8_t kHaloAlpha = 0x5C;

// The yearly card's trial line: the light Pro gold here; in the light theme a
// gold dark enough to read on the selected card's gold wash and pink tint
// (5.1:1; the shared light gold is 4.2:1 there).
constexpr colors::ThemeColor kTrialText{{255, 0xFF, 0xE0, 0x82}, {255, 0x6A, 0x4A, 0x00}};

// The onboarding flow's text/gold helpers, carried here so the picker is
// self-contained (Onboarding.cpp keeps its own copies for its other pages).
FontFamily FontResource(std::wstring_view key) {
  try {
    auto resources = Application::Current().Resources();
    auto boxed = winrt::box_value(hstring{key});
    if (resources.HasKey(boxed)) return resources.Lookup(boxed).as<FontFamily>();
  } catch (...) {
  }
  return FontFamily{L"Segoe UI"};
}

TextBlock MakeText(hstring const& text, double size, Brush const& brush = nullptr,
                   bool wrap = false) {
  TextBlock block;
  block.Text(text);
  block.FontSize(size);
  if (brush) block.Foreground(brush);
  if (wrap) block.TextWrapping(TextWrapping::Wrap);
  return block;
}

// The pixel face (PP NeueBit) the flow uses for its lead lines.
TextBlock MakeLead(hstring const& text, double size = 22) {
  auto lead = MakeText(text, size, colors::TextBrush(), true);
  lead.FontFamily(FontResource(L"UrWordmarkFontFamily"));
  lead.FontWeight(winrt::Windows::UI::Text::FontWeights::Bold());
  return lead;
}

// Pro gold, top to bottom light -> gold (the Best value pill).
LinearGradientBrush GoldGradient(winrt::Windows::UI::Color light,
                                 winrt::Windows::UI::Color gold) {
  LinearGradientBrush brush;
  brush.StartPoint(Point{0, 0});
  brush.EndPoint(Point{0, 1});
  GradientStop top;
  top.Color(light);
  top.Offset(0);
  brush.GradientStops().Append(top);
  GradientStop bottom;
  bottom.Color(gold);
  bottom.Offset(1);
  brush.GradientStops().Append(bottom);
  return brush;
}

// An even mix of two colours, channel by channel, in each theme: the selected
// yearly card's gold-purple border.
colors::ThemeColor Mix(colors::ThemeColor a, colors::ThemeColor b) {
  auto mix = [](winrt::Windows::UI::Color x, winrt::Windows::UI::Color y) {
    return winrt::Windows::UI::Color{static_cast<uint8_t>((x.A + y.A) / 2), static_cast<uint8_t>((x.R + y.R) / 2),
                                     static_cast<uint8_t>((x.G + y.G) / 2), static_cast<uint8_t>((x.B + y.B) / 2)};
  };
  return colors::ThemeColor{mix(a.dark, b.dark), mix(a.light, b.light)};
}

// A halo's fill: a radial gradient that reaches zero alpha well inside its own
// edge, so it never draws a hard box (measured on Android: a gradient that
// stops at the edge reads as a brown rectangle). Its stops are colors, not
// brushes, so a halo whose color differs by theme is filled again at a change.
RadialGradientBrush HaloFill(winrt::Windows::UI::Color color, uint8_t alpha) {
  RadialGradientBrush brush;
  GradientStop centre;
  centre.Color(colors::WithAlpha(color, alpha));
  centre.Offset(0);
  brush.GradientStops().Append(centre);
  GradientStop mid;
  mid.Color(colors::WithAlpha(color, static_cast<uint8_t>(alpha / 3)));
  mid.Offset(0.55);
  brush.GradientStops().Append(mid);
  GradientStop edge;
  edge.Color(colors::WithAlpha(color, 0));
  edge.Offset(0.92);
  brush.GradientStops().Append(edge);
  return brush;
}

// A soft halo behind a box: a rounded rectangle wearing HaloFill.
ShapeRectangle MakeHalo(winrt::Windows::UI::Color color, uint8_t alpha, double spill) {
  ShapeRectangle halo;
  halo.Margin(Thickness{-spill, -spill, -spill, -spill});
  halo.RadiusX(24);
  halo.RadiusY(24);
  halo.IsHitTestVisible(false);
  halo.Fill(HaloFill(color, alpha));
  return halo;
}

}  // namespace

Border PlanPicker::BuildCard(std::shared_ptr<State> const& state, bool yearly) {
  // the recommended plan wears the Pro-gold dress: halo, gold wash, gold
  // border, the Best value pill; the other card is the plain selectable card
  Border card;
  card.CornerRadius(CornerRadius{12, 12, 12, 12});
  card.BorderThickness(Thickness{2, 2, 2, 2});
  // taller than wide: the plan lines get room to breathe (android
  // PlanOptionContainer went 24 -> 36; the same 1.5x here)
  card.Padding(Thickness{20, 27, 20, 27});
  // a card inside the upgrade sheet
  card.Background(yearly ? colors::MakeBrush(colors::kBackground) : colors::SheetCardBrush());

  Grid row;
  ColumnDefinition c0, c1;
  c0.Width(GridLength{0, GridUnitType::Auto});
  c1.Width(GridLength{1, GridUnitType::Star});
  row.ColumnDefinitions().Append(c0);
  row.ColumnDefinitions().Append(c1);
  row.ColumnSpacing(14);

  ShapeEllipse dot;
  dot.Width(14);
  dot.Height(14);
  dot.StrokeThickness(2);
  dot.VerticalAlignment(VerticalAlignment::Center);
  row.Children().Append(dot);

  // The prices come from the server's price tier (SetPrices, fed by the
  // balance store); the trial line is the yearly plan's only. The yearly
  // card's lines set the height; the monthly card lays the same lines out
  // invisibly (never read aloud) so both cards are equal height at any text
  // scale, and centers its visible lines in that space so they sit level
  // with the dot (android SubscriptionOptions).
  auto makeLines = [state](bool visible) {
    StackPanel lines;
    lines.Spacing(2);
    auto price = MakeLead(hstring{}, 22);
    auto secondary = MakeText(hstring{}, 13, colors::MutedBrush());
    auto equivalent = MakeText(hstring{}, 13, colors::MutedBrush());
    auto trial = MakeText(hstring{}, 13, colors::MakeBrush(kTrialText));
    lines.Children().Append(price);
    lines.Children().Append(secondary);
    lines.Children().Append(equivalent);
    lines.Children().Append(trial);
    if (visible) {
      state->yearlyPrice = price;
      state->yearlySecondary = secondary;
      state->yearlyEquivalent = equivalent;
      state->yearlyTrial = trial;
    } else {
      state->reserved = {price, secondary, equivalent, trial};
      lines.Opacity(0);
      lines.IsHitTestVisible(false);
      winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAccessibilityView(
          lines, winrt::Microsoft::UI::Xaml::Automation::Peers::AccessibilityView::Raw);
    }
    return lines;
  };
  Grid labels;
  labels.VerticalAlignment(VerticalAlignment::Center);
  if (yearly) {
    labels.Children().Append(makeLines(/*visible=*/true));
  } else {
    labels.Children().Append(makeLines(/*visible=*/false));
    StackPanel monthlyLines;
    monthlyLines.Spacing(2);
    monthlyLines.VerticalAlignment(VerticalAlignment::Center);
    state->monthlyPrice = MakeLead(hstring{}, 22);
    monthlyLines.Children().Append(state->monthlyPrice);
    state->monthlyLine = MakeText(hstring{}, 13, colors::MutedBrush());
    monthlyLines.Children().Append(state->monthlyLine);
    labels.Children().Append(monthlyLines);
  }
  Grid::SetColumn(labels, 1);
  row.Children().Append(labels);

  if (yearly) {
    state->yearlyDot = dot;
    // the gold wash inside the ground, under the row: the bright gold in both
    // themes
    Border wash;
    wash.CornerRadius(CornerRadius{10, 10, 10, 10});
    wash.Background(colors::MakeBrush(colors::WithAlpha(colors::kProGoldFill, 0x14)));
    wash.Margin(Thickness{-20, -27, -20, -27});
    wash.IsHitTestVisible(false);
    // a slight purple tint over the gold wash while selected (Apply toggles it)
    Border tint;
    tint.CornerRadius(CornerRadius{10, 10, 10, 10});
    tint.Background(colors::MakeBrush(colors::WithAlpha(colors::kUrPink, 0x1A)));
    tint.Margin(Thickness{-20, -27, -20, -27});
    tint.IsHitTestVisible(false);
    state->yearlyTint = tint;
    Grid dressed;
    dressed.Children().Append(wash);
    dressed.Children().Append(tint);
    dressed.Children().Append(row);
    card.Child(dressed);
  } else {
    state->monthlyDot = dot;
    card.Child(row);
  }

  card.Tapped([weak = std::weak_ptr<State>(state), yearly](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      // monthly is card only while a coin is the method (it takes no hits then)
      if (!yearly && self->cardOnlyMonthly) return;
      self->yearly = yearly;
      Apply(*self);
      if (self->onSelect && *self->onSelect) (*self->onSelect)(yearly);
    }
  });
  return card;
}

void PlanPicker::Apply(State const& state) {
  auto apply = [](Border const& card, ShapeEllipse const& dot, bool selected, bool gold) {
    if (!card || !dot) return;
    const auto accent = gold ? colors::ProGoldBrush() : colors::MakeBrush(colors::kUrPink);
    // the selected gold card's border is an even gold-purple mix, so the
    // border carries the selection colour too; the dot keeps the gold accent
    card.BorderBrush(selected ? (gold ? colors::MakeBrush(Mix(colors::kProGold, colors::kUrPink)) : accent)
                     : gold  ? colors::MakeBrush(colors::WithAlpha(colors::kProGold, 0x99))
                             : colors::MutedBrush());
    dot.Stroke(selected ? accent : colors::MutedBrush());
    dot.Fill(selected ? accent : colors::MakeBrush(kTransparent));
  };
  apply(state.yearlyCard, state.yearlyDot, state.yearly, true);
  apply(state.monthlyCard, state.monthlyDot, !state.yearly, false);
  // the pink halo pass and the purple tint show only while yearly is selected
  const auto selectedVisibility = state.yearly ? Visibility::Visible : Visibility::Collapsed;
  if (state.haloSelected) state.haloSelected.Visibility(selectedVisibility);
  if (state.yearlyTint) state.yearlyTint.Visibility(selectedVisibility);
  // monthly is card only while a coin is the method: greyed out
  if (state.monthlyCard) state.monthlyCard.Opacity(state.cardOnlyMonthly ? 0.45 : 1.0);
}

void PlanPicker::ApplyHitTest(State const& state) {
  if (state.yearlyCard) state.yearlyCard.IsHitTestVisible(state.enabled);
  if (state.monthlyCard) state.monthlyCard.IsHitTestVisible(state.enabled && !state.cardOnlyMonthly);
}

Grid PlanPicker::Build() {
  state_->onSelect = &onSelect;

  // the plans: room for the halo and the pill is the host's margin to give
  Grid plans;
  // the gold glow is the bright gold in both themes
  auto halo = MakeHalo(colors::kProGoldFill, kHaloAlpha, 28);
  halo.VerticalAlignment(VerticalAlignment::Top);
  plans.Children().Append(halo);
  state_->halo = halo;
  // the same halo in the selection pink, laid over the gold one at the same
  // alpha while the yearly card is selected: the glow reads as gold and
  // purple mixed instead of only the dot changing
  auto haloSelected = MakeHalo(colors::kUrPink, kHaloAlpha, 28);
  haloSelected.VerticalAlignment(VerticalAlignment::Top);
  plans.Children().Append(haloSelected);
  state_->haloSelected = haloSelected;
  // the pink is the theme's: the pass is filled again at a change of theme
  themeSubscription_ = theme::Subscribe([weak = std::weak_ptr<State>(state_)] {
    if (auto self = weak.lock()) {
      if (self->haloSelected) self->haloSelected.Fill(HaloFill(colors::kUrPink, kHaloAlpha));
    }
  });

  StackPanel cards;
  cards.Spacing(16);
  state_->yearlyCard = BuildCard(state_, /*yearly=*/true);
  Grid recommended;
  recommended.Children().Append(state_->yearlyCard);
  Border pill;
  pill.CornerRadius(CornerRadius{16, 16, 16, 16});
  pill.Padding(Thickness{16, 6, 16, 6});
  pill.HorizontalAlignment(HorizontalAlignment::Right);
  pill.VerticalAlignment(VerticalAlignment::Top);
  pill.Margin(Thickness{0, -16, 12, 0});
  // a fill under the ink: the bright golds in both themes
  pill.Background(GoldGradient(colors::kProGoldLightFill, colors::kProGoldFill));
  pill.BorderThickness(Thickness{1, 1, 1, 1});
  pill.BorderBrush(colors::MakeBrush(kPillRim));
  auto pillText = MakeLead(Loc("best_value"), 20);
  pillText.Foreground(colors::MakeBrush(colors::kInverseText));
  pill.Child(pillText);
  recommended.Children().Append(pill);
  cards.Children().Append(recommended);
  state_->monthlyCard = BuildCard(state_, /*yearly=*/false);
  cards.Children().Append(state_->monthlyCard);
  plans.Children().Append(cards);

  // halo height follows the yearly card
  state_->yearlyCard.SizeChanged([halo, haloSelected](auto const&, SizeChangedEventArgs const& e) {
    halo.Height(e.NewSize().Height + 56);
    haloSelected.Height(e.NewSize().Height + 56);
  });

  Apply(*state_);
  SetPrices(PriceTierView{}, OfferView{});
  return plans;
}

void PlanPicker::SetPrices(const PriceTierView& tier, const OfferView& offer) {
  state_->trialDays = tier.yearlyTrialDays;
  SetTexts(ComposePlanCardTexts(tier, offer));
}

void PlanPicker::SetTexts(const PlanCardTexts& texts) {
  state_->texts = texts;
  Print(*state_);
}

void PlanPicker::Print(State const& state) {
  auto set = [](TextBlock const& block, hstring const& text) {
    if (!block) return;
    block.Text(text);
    block.Visibility(text.empty() ? Visibility::Collapsed : Visibility::Visible);
  };
  const PlanCardTexts& texts = state.texts;
  auto textOf = [&texts](cryptopay::PlanCardLine line) {
    switch (line) {
      case cryptopay::PlanCardLine::Secondary: return texts.yearlySecondary;
      case cryptopay::PlanCardLine::Equivalent: return texts.yearlyEquivalent;
      case cryptopay::PlanCardLine::Trial: return texts.yearlyTrial;
      default: return texts.yearlyPrice;
    }
  };
  // A coin buys one year once: no trial or renewal wording on its card
  // (crypto-pay §6.1). Those lines keep their room, transparent and kept
  // from screen readers, so the cards keep their height as the method
  // changes; the price stays.
  const auto slots = cryptopay::YearlyCardSlots(state.cardTermsShown, texts.yearlySecondaryRenews);
  const std::array<TextBlock, 4> blocks{state.yearlyPrice, state.yearlySecondary,
                                        state.yearlyEquivalent, state.yearlyTrial};
  for (size_t index = 0; index < blocks.size(); ++index) {
    TextBlock const& block = blocks[index];
    if (!block) continue;
    const cryptopay::PlanCardSlot& slot = slots[index];
    set(block, textOf(slot.line));
    block.Opacity(slot.shown ? 1.0 : 0.0);
    winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAccessibilityView(
        block, slot.shown ? winrt::Microsoft::UI::Xaml::Automation::Peers::AccessibilityView::Content
                          : winrt::Microsoft::UI::Xaml::Automation::Peers::AccessibilityView::Raw);
  }
  // the invisible copy that sizes the monthly card like the yearly one
  if (state.reserved.size() == blocks.size()) {
    for (size_t index = 0; index < blocks.size(); ++index) {
      set(state.reserved[index], textOf(slots[index].line));
    }
  }
  // a coin sells no monthly plan
  set(state.monthlyPrice, texts.monthlyPrice);
  set(state.monthlyLine,
      state.cardOnlyMonthly ? Loc("pay_method_card_only_monthly") : texts.monthlyLine);
}

void PlanPicker::Select(bool yearly) {
  // monthly is card only while a coin is the method
  state_->yearly = yearly || state_->cardOnlyMonthly;
  Apply(*state_);
}

void PlanPicker::SetEnabled(bool enabled) {
  state_->enabled = enabled;
  ApplyHitTest(*state_);
}

void PlanPicker::SetCardOnlyMonthly(bool cardOnly) {
  state_->cardOnlyMonthly = cardOnly;
  if (cardOnly) state_->yearly = true;
  Apply(*state_);
  ApplyHitTest(*state_);
  Print(*state_);
}

void PlanPicker::SetCardTermsShown(bool shown) {
  state_->cardTermsShown = shown;
  Print(*state_);
}

hstring PlanPicker::CtaLabel(bool yearly, int64_t trialDays) {
  return yearly && 0 < trialDays ? Loc("start_free_trial") : Loc("subscribe");
}

Storyboard PlanPicker::HaloPulse() const {
  DoubleAnimation pulse;
  pulse.From(0.6);
  pulse.To(1.0);
  pulse.Duration(Duration{std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(
                              std::chrono::milliseconds(2200)),
                          DurationType::TimeSpan});
  pulse.AutoReverse(true);
  pulse.RepeatBehavior(RepeatBehavior{.Count = 0, .Duration = {}, .Type = RepeatBehaviorType::Forever});
  Storyboard::SetTarget(pulse, state_->halo);
  Storyboard::SetTargetProperty(pulse, L"Opacity");
  Storyboard storyboard;
  storyboard.Children().Append(pulse);
  // the pink pass breathes in step with the gold halo
  DoubleAnimation pulseSelected;
  pulseSelected.From(0.6);
  pulseSelected.To(1.0);
  pulseSelected.Duration(pulse.Duration());
  pulseSelected.AutoReverse(true);
  pulseSelected.RepeatBehavior(pulse.RepeatBehavior());
  Storyboard::SetTarget(pulseSelected, state_->haloSelected);
  Storyboard::SetTargetProperty(pulseSelected, L"Opacity");
  storyboard.Children().Append(pulseSelected);
  return storyboard;
}

}  // namespace urnw
