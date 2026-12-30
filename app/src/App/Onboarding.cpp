// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Onboarding.h"

#include <algorithm>
#include <chrono>
#include <random>

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include "AppController.h"
#include "ClientEvents.h"
#include <urnetwork_sdk.h>
#include "CryptoInvoice.h"
#include "CryptoPaySdk.h"
#include "Localization.h"
#include "Log.h"
#include "PageContext.h"
#include "ReferralCard.h"
#include "SdkHost.h"
#include "SettingsSheets.h"
#include "StatsFormat.h"
#include "Strings.h"
#include "UrColors.h"
#include "UsageBar.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Media;
using namespace winrt::Microsoft::UI::Xaml::Media::Animation;
using winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::Foundation::Point;
using winrt::Windows::Foundation::Rect;
using winrt::Windows::Foundation::TimeSpan;
using winrt::Windows::Foundation::Uri;
using ShapeEllipse = winrt::Microsoft::UI::Xaml::Shapes::Ellipse;
using ShapeLine = winrt::Microsoft::UI::Xaml::Shapes::Line;
using ShapeRectangle = winrt::Microsoft::UI::Xaml::Shapes::Rectangle;
using urnw::pages::Balance;
using urnw::pages::CryptoInvoice;
using urnw::pages::H;
using urnw::pages::Loc;
using urnw::pages::Sdk;
using urnw::pages::Upper;

namespace urnw {
namespace {

// the walk: 1% -> 94% of the line over 6.5 s, visible from 4% to 88% (the docs
// traveller, react/src/pages/Docs.jsx RouteLine)
constexpr int kTripMillis = 6500;
constexpr double kWalkerDip = 40;
constexpr double kRouteConnectorDip = 72;
constexpr double kHeaderConnectorDip = 34;
constexpr double kRouteHeightDip = 76;
constexpr int kFlightMillis = 520;

constexpr const wchar_t* kPeople[] = {L"ms-appx:///Assets/UrPerson1.png",
                                      L"ms-appx:///Assets/UrPerson2.png",
                                      L"ms-appx:///Assets/UrPerson3.png"};
constexpr const wchar_t* kConnector = L"ms-appx:///Assets/app.ico";

constexpr winrt::Windows::UI::Color kTransparent{0, 0, 0, 0};

// The route's two ends, at their 90% alpha. Light: "you" in the light blue at
// full strength (at 90% it would read under 4.5:1 on the light page), and
// "internet" in the ink.
constexpr colors::ThemeColor kRouteYou{{0xE6, 0xD6, 0xE6, 0xF4}, {255, 0x24, 0x57, 0x85}};
constexpr colors::ThemeColor kRouteInternet = colors::WithAlpha(colors::kText, 0xE6);
// the walker's soft glow: white at 25%, a glow on either page
constexpr colors::ThemeColor kWalkerGlow{{0x40, 0xF8, 0xF8, 0xF8}, {0x40, 0xFF, 0xFF, 0xFF}};

TimeSpan Millis(int millis) {
  return std::chrono::duration_cast<TimeSpan>(std::chrono::milliseconds(millis));
}

Duration MillisDuration(int millis) {
  return Duration{Millis(millis), DurationType::TimeSpan};
}

// A font family from App.xaml by key, or the default when it is missing.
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

// The page title: the brand display face, as on every Android page.
TextBlock MakeTitle(hstring const& text) {
  auto title = MakeText(text, 32, colors::TextBrush(), true);
  title.FontFamily(FontResource(L"UrHeadingFontFamily"));
  return title;
}

// The pixel face (PP NeueBit) the flow uses for its lead lines and bullets.
TextBlock MakeLead(hstring const& text, double size = 22) {
  auto lead = MakeText(text, size, colors::TextBrush(), true);
  lead.FontFamily(FontResource(L"UrWordmarkFontFamily"));
  lead.FontWeight(winrt::Windows::UI::Text::FontWeights::Bold());
  return lead;
}

// A green-dot bullet in the referral page's style: the dot sits on the first
// line, a wrapped bullet stays left-aligned.
StackPanel MakeBullet(hstring const& text) {
  StackPanel row;
  row.Orientation(Orientation::Horizontal);
  row.Spacing(8);
  ShapeEllipse dot;
  dot.Width(8);
  dot.Height(8);
  dot.Fill(colors::MakeBrush(colors::kUrGreen));
  dot.VerticalAlignment(VerticalAlignment::Top);
  dot.Margin(Thickness{0, 8, 0, 0});
  row.Children().Append(dot);
  auto line = MakeLead(text, 20);
  line.MaxWidth(520);
  row.Children().Append(line);
  return row;
}

Button MakeTextButton(hstring const& text, Brush const& foreground) {
  Button button;
  button.Content(winrt::box_value(text));
  button.Background(colors::MakeBrush(kTransparent));
  button.BorderThickness(Thickness{0, 0, 0, 0});
  button.Foreground(foreground);
  button.FontSize(14);
  button.Padding(Thickness{12, 8, 12, 8});
  return button;
}

Button MakePrimaryButton(hstring const& text) {
  Button button;
  button.Content(winrt::box_value(text));
  button.HorizontalAlignment(HorizontalAlignment::Stretch);
  if (auto style = rows::Lookup(L"UrPrimaryButtonStyle")) button.Style(style);
  return button;
}

Button MakeSecondaryButton(hstring const& text) {
  Button button;
  button.Content(winrt::box_value(text));
  button.HorizontalAlignment(HorizontalAlignment::Stretch);
  if (auto style = rows::Lookup(L"UrSecondaryButtonStyle")) button.Style(style);
  return button;
}

// The whole gibibytes for prose ("30 GiB"); anything else in the compact form.
std::wstring FormatDailyAllowance(int64_t byteCount) {
  constexpr int64_t kGib = 1024LL * 1024LL * 1024LL;
  if (0 < byteCount && byteCount % kGib == 0) {
    return std::to_wstring(byteCount / kGib) + L" GiB";
  }
  return Widen(FormatByteCountCompact(byteCount));
}

}  // namespace

std::shared_ptr<Onboarding> Onboarding::Create(Grid host, Actions actions) {
  return std::shared_ptr<Onboarding>(new Onboarding(host, std::move(actions)));
}

// ---- lifecycle ---------------------------------------------------------------

void Onboarding::Show() {
  if (!built_) Build();
  visible_ = true;
  standalone_ = false;
  offerIssued_ = false;
  introOfferShown_ = false;
  planPaywallShown_ = false;
  offerPaywallShown_ = false;
  offerDecisionRecorded_ = false;
  step_ = 0;  // no page yet: the first ShowStep completes nothing
  balance_ = Balance().Current();
  // the in-app offer experiment: the holdout gets the four-page flow with the
  // regular picker and never the issue call
  offerEnabled_ = OfferPageEnabled(balance_.offerVariant);
  RecordOfferDecision();
  if (referralDone_) {
    referralDone_.Content(winrt::box_value(offerEnabled_ ? Loc("next") : Loc("get_connected")));
  }
  ApplyPrices();
  host_.Visibility(Visibility::Visible);
  ShowStep(1);
  if (offerEnabled_) IssueOffer();
}

void Onboarding::ShowOffer() {
  // an email's offer link
  ShowOffer(URNET_PAYWALL_ENTRY_POINT_EMAIL_LINK, "final_screen");
}

void Onboarding::ShowOffer(std::string paywallEntryPoint, std::string offerSurface) {
  if (!built_) Build();
  visible_ = true;
  standalone_ = true;
  standaloneEntryPoint_ = std::move(paywallEntryPoint);
  standaloneSurface_ = std::move(offerSurface);
  offerEnabled_ = true;
  offerIssued_ = true;  // the link's offer already exists: never re-issued
  planPaywallShown_ = false;
  offerPaywallShown_ = false;
  step_ = 0;
  balance_ = Balance().Current();
  ApplyPrices();
  host_.Visibility(Visibility::Visible);
  ShowStep(kOnboardingStepOffer);
}

// Skip is not a way around the offer page: from any earlier page it lands
// there once; only the page's own link finishes the flow (the holdout has no
// offer page, so Skip finishes at once).
void Onboarding::Skip() {
  if (Sdk().eventsReady()) {
    Sdk().events().OnboardingStepSkipped(OnboardingStepName(step_), step_, StepElapsedMs());
  }
  const int target = OnboardingSkipTarget(step_, offerEnabled_);
  if (target == 0) {
    if (actions_.finish) actions_.finish();
  } else {
    ShowStep(target);
  }
}

int64_t Onboarding::StepElapsedMs() const {
  if (stepShownAt_ == std::chrono::steady_clock::time_point{}) return 0;
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() -
                                                               stepShownAt_)
      .count();
}

void Onboarding::ApplyPrices() {
  if (!built_) return;
  const PriceTierView& tier = balance_.tier;
  const OfferView& offer = balance_.offer;
  const bool showOffer = offerEnabled_ && offer.active;
  // the picker: the offer card while the offer is active, the tier otherwise
  OfferView pickerOffer = offer;
  pickerOffer.active = showOffer;
  plans_.SetPrices(tier, pickerOffer);
  if (auto root = welcomeOffer_.Root()) {
    // while a coin is selected only its deadline stays (ApplyMethod)
    root.Visibility(showOffer ? Visibility::Visible : Visibility::Collapsed);
    if (showOffer) welcomeOffer_.Update(offer, tier);
  }
  // the final page (a page the holdout never sees) prints the offer only while
  // the plan response or the issue call answered an active one (owner
  // 2026-12-21, "Fix desktop first"; OfferPageFor): its headline states the
  // offer itself, 25% off the first year ("3 months of Pro, free" read as a
  // longer trial), under the welcome offer eyebrow. With no offer, the regular
  // year under Get Pro, as android's offer page shows it: never an offer's
  // numbers the purchase would not charge.
  const OfferPage page = OfferPageFor(offer, tier);
  if (offerEyebrow_) {
    offerEyebrow_.Text(Upper(Loc("welcome_offer_eyebrow")));
    offerEyebrow_.Visibility(page.offer ? Visibility::Visible : Visibility::Collapsed);
  }
  if (offerHeadline_) {
    if (page.offer) {
      offerHeadline_.Text(hstring{Format("offer_percent_off_first_year", offer.percentOff)});
    } else {
      offerHeadline_.Text(Loc("get_pro"));
    }
  }
  // the card in the plan picker's words (ComposePlanCardTexts): the offer's
  // first year with its renewal under it, or the yearly plan's billed price
  // with the monthly equivalent under it
  const PlanCardTexts card = ComposePlanCardTexts(tier, page.offer ? offer : OfferView{});
  if (offerPrice_) offerPrice_.Text(card.yearlyPrice);
  if (offerThen_) offerThen_.Text(page.offer ? card.yearlySecondary : card.yearlyEquivalent);
  if (offerTrial_) {
    // the server's trial; no trial line while it states none (ApplyMethod)
    offerTrial_.Text(0 < tier.yearlyTrialDays
                         ? hstring{Format("includes_free_trial_days", tier.yearlyTrialDays)}
                         : hstring{});
  }
  offerLines_.Update(offer, tier);
  if (offerTrialNote_) offerTrialNote_.Text(card.trialNote);
  ApplyOfferCta();
  // the payment-method rows from the same snapshot (their coins can come and
  // go with any fetch)
  ApplyMethods();
  // the intro surface's shown event, once the offer is actually on the page
  if (showOffer && step_ == kOnboardingStepWelcome && !introOfferShown_ && Sdk().eventsReady()) {
    introOfferShown_ = true;
    Sdk().events().OfferScreenShown("intro_step", balance_.offerExperimentId,
                                    balance_.offerVariant, tier.name, offer.firstYear,
                                    offer.currency, OfferExpiresInSeconds(offer));
  }
}

void Onboarding::RecordOfferDecision() {
  // the flow's own decision (ShowOffer's email link makes none), once the
  // plan response has given the in-app offer's arm, in either arm; the
  // event's shows prop is the SDK's rule (urnet_welcome_offer_shows), which
  // OfferPageEnabled is for a platform that can always show the offer
  if (offerDecisionRecorded_ || standalone_ || !visible_ || !balance_.loaded) return;
  if (!Sdk().eventsReady()) return;
  offerDecisionRecorded_ = true;
  Sdk().events().OfferScreenEligible("intro_step", balance_.offerExperimentId,
                                     balance_.offerVariant, true);
}

void Onboarding::IssueOffer() {
  if (offerIssued_ || !Sdk().IsLoggedIn()) return;
  offerIssued_ = true;
  urnet::OnboardingOfferIssueArgs args;
  args.surface = "intro_step";
  auto queue = host_.DispatcherQueue();
  auto weak = weak_from_this();
  Sdk().api().onboardingOfferIssue(
      args, [queue, weak](std::optional<urnet::OnboardingOfferIssueResult> result,
                          std::optional<std::string> err) {
        if (err) {
          LogWarn("onboarding: offer issue failed: {}", *err);
          return;
        }
        if (!result || !result->offer) return;
        const urnet::OnboardingOffer offer = *result->offer;
        queue.TryEnqueue([weak, offer] {
          if (auto self = weak.lock()) {
            // the store publishes; OnBalance brings the offer back here
            Balance().SetOffer(offer);
          }
        });
      });
}

void Onboarding::StartCheckout(bool yearly, bool skipTrial) {
  // a coin buys the year (the welcome offer while it is active): no monthly
  const std::string method = method_;
  const bool coin = cryptopay::IsCoin(method);
  if ((yearly || coin) && offerEnabled_ && balance_.offer.active && Sdk().eventsReady()) {
    // the method's store: stripe for Card, the coin's otherwise (§6.1 Events)
    Sdk().events().OfferCtaTapped(PlanName(true), cryptopay::MethodEventStore(method));
  }
  if (actions_.startCheckout) actions_.startCheckout(yearly || coin, method, skipTrial && !coin);
}

// ---- the payment method (crypto-pay §6.1) -------------------------------------

void Onboarding::ApplyMethods() {
  if (!built_) return;
  const std::vector<cryptopay::PaymentTabView> tabs = cryptopay::PaymentTabsFor(
      balance_.cryptoAssets, balance_.cryptoUnavailableAssets, balance_.offer.active);
  const std::string wanted = wantedMethod_.empty() ? CryptoInvoice().PaymentMethod() : wantedMethod_;
  welcomeMethods_.SetTabs(tabs, wanted);
  offerMethods_.SetTabs(tabs, wanted);
  ApplyMethod(welcomeMethods_.Method());
}

void Onboarding::ChooseMethod(std::string const& method) {
  wantedMethod_ = method;
  CryptoInvoice().SetPaymentMethod(method);  // remembered on this device
  // one selection on both pages
  welcomeMethods_.Select(method);
  offerMethods_.Select(method);
  ApplyMethod(welcomeMethods_.Method());
}

void Onboarding::ApplyMethod(std::string const& method) {
  method_ = method;
  const bool coin = cryptopay::IsCoin(method);
  // a coin greys out monthly ("Monthly is card only") and buys the year
  plans_.SetCardOnlyMonthly(cryptopay::MonthlyLocked(method));
  // once: no trial or renewal wording while it is selected (crypto-pay §6.1),
  // on the plan card, under the welcome page's picker and on the offer page's
  // card; the prices and the offer's deadline stay, and the coin's fine print
  // under the button says what it buys
  const bool cardTerms = cryptopay::CardTermsShown(method);
  plans_.SetCardTermsShown(cardTerms);
  welcomeOffer_.SetCardTermsShown(cardTerms);
  offerLines_.SetCardTermsShown(cardTerms);
  // the offer's renewal under its first year goes with the card's terms; the
  // regular year's monthly equivalent stays, as on the plan picker
  // (cryptopay::YearlyCardSlots)
  if (offerThen_) {
    const bool shown = !offerThen_.Text().empty() && (cardTerms || !balance_.offer.active);
    offerThen_.Visibility(shown ? Visibility::Visible : Visibility::Collapsed);
  }
  if (offerTrial_) {
    offerTrial_.Visibility(cardTerms && 0 < balance_.tier.yearlyTrialDays ? Visibility::Visible
                                                                         : Visibility::Collapsed);
  }
  if (offerTrialNote_) {
    offerTrialNote_.Visibility(cardTerms && !balance_.tier.trialNoteKey.empty() ? Visibility::Visible
                                                                               : Visibility::Collapsed);
  }
  ApplyPlanCta(plans_.Yearly());
  ApplyOfferCta();
  ApplySkipTrial();
  const Visibility coinOnly = coin ? Visibility::Visible : Visibility::Collapsed;
  if (welcomeFinePrint_) welcomeFinePrint_.Visibility(coinOnly);
  if (offerFinePrint_) offerFinePrint_.Visibility(coinOnly);
}

void Onboarding::ApplySkipTrial() {
  const bool card = !cryptopay::IsCoin(method_);
  // the plan page's picker shows the holdout no offer (ApplyPrices)
  OfferView pickerOffer = balance_.offer;
  pickerOffer.active = offerEnabled_ && balance_.offer.active;
  welcomeSkipTrial_.Update(Balance().SkipTrialButtonFor(plans_.Yearly(), card), balance_.tier, pickerOffer);
  offerSkipTrial_.Update(Balance().SkipTrialButtonFor(true, card), balance_.tier, balance_.offer);
}

void Onboarding::ApplyOfferCta() {
  if (!offerCta_) return;
  if (cryptopay::IsCoin(method_)) {
    offerCta_.Content(winrt::box_value(hstring{Format("crypto_pay_button", PaymentMethodName(method_))}));
    return;
  }
  // the trial only while the server states one
  if (balance_.tier.yearlyTrialDays <= 0) {
    offerCta_.Content(winrt::box_value(Loc("subscribe")));
    return;
  }
  // the offer's button only with an active offer (OfferPageFor); the
  // regular trial's otherwise
  if (!OfferPageFor(balance_.offer, balance_.tier).offer) {
    offerCta_.Content(winrt::box_value(Loc("start_free_trial")));
    return;
  }
  const OfferView& offer = balance_.offer;
  offerCta_.Content(winrt::box_value(
      hstring{Format("offer_cta_start_trial_percent_off", offer.percentOff)}));
}

void Onboarding::Hide() {
  visible_ = false;
  StopTrip();
  if (flight_) flight_.Stop();
  if (haloStoryboard_) haloStoryboard_.Stop();
  host_.Visibility(Visibility::Collapsed);
}

void Onboarding::ShowBandwidthPreview() {
  if (!built_) Build();
  visible_ = true;
  offerEnabled_ = false;
  step_ = 0;
  host_.Visibility(Visibility::Visible);
  ShowStep(2);
}

void Onboarding::OnBalance(BalanceSnapshot const& snapshot) {
  balance_ = snapshot;
  if (!built_) return;
  ApplyBandwidth();
  ApplyReferral();
  // the experiment assignment can land after the first paint (the balance
  // store fetches in the background): take the holdout out of the offer
  if (offerEnabled_ && !standalone_ && !OfferPageEnabled(balance_.offerVariant)) {
    offerEnabled_ = false;
    if (referralDone_) referralDone_.Content(winrt::box_value(Loc("get_connected")));
    ApplyTopBar();
  }
  RecordOfferDecision();
  if (offerEnabled_ && !offerIssued_) IssueOffer();
  ApplyPrices();
}

// ---- shell -------------------------------------------------------------------

void Onboarding::Build() {
  built_ = true;
  animations_ = winrt::Windows::UI::ViewManagement::UISettings().AnimationsEnabled();
  // what does not follow the theme by itself, again at each change (Theme.h)
  themeChanged_ = theme::Subscribe([weak = weak_from_this()] {
    if (auto self = weak.lock()) self->ApplyTheme();
  });

  host_.Children().Clear();
  host_.RowDefinitions().Clear();
  RowDefinition topRow;
  topRow.Height(GridLength{0, GridUnitType::Auto});
  host_.RowDefinitions().Append(topRow);
  RowDefinition pageRow;
  pageRow.Height(GridLength{1, GridUnitType::Star});
  host_.RowDefinitions().Append(pageRow);

  // the top bar: back | [connector] bubbles | Skip
  Grid topBar;
  topBar.Height(56);
  topBar.Padding(Thickness{8, 0, 8, 0});
  ColumnDefinition left, centre, right;
  left.Width(GridLength{48, GridUnitType::Pixel});
  centre.Width(GridLength{1, GridUnitType::Star});
  right.Width(GridLength{0, GridUnitType::Auto});
  topBar.ColumnDefinitions().Append(left);
  topBar.ColumnDefinitions().Append(centre);
  topBar.ColumnDefinitions().Append(right);

  backButton_ = Button();
  backButton_.Background(colors::MakeBrush(kTransparent));
  backButton_.BorderThickness(Thickness{0, 0, 0, 0});
  backButton_.Width(40);
  backButton_.Height(40);
  backButton_.VerticalAlignment(VerticalAlignment::Center);
  FontIcon backIcon;
  backIcon.Glyph(L"\xE76B");
  backIcon.FontSize(14);
  backButton_.Content(backIcon);
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(backButton_, Loc("back"));
  backButton_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      if (1 < self->step_) self->ShowStep(self->step_ - 1);
    }
  });
  topBar.Children().Append(backButton_);

  StackPanel middle;
  middle.Orientation(Orientation::Horizontal);
  middle.Spacing(8);
  middle.HorizontalAlignment(HorizontalAlignment::Center);
  middle.VerticalAlignment(VerticalAlignment::Center);
  headerSlot_ = Border();
  headerSlot_.Width(kHeaderConnectorDip);
  headerSlot_.Height(kHeaderConnectorDip);
  // the bar draws the mark here while it rests in the header, so it moves with
  // the bar whatever moves the bar
  headerConnector_ = Image();
  headerConnector_.Source(BitmapImage{Uri{kConnector}});
  headerConnector_.Width(kHeaderConnectorDip);
  headerConnector_.Height(kHeaderConnectorDip);
  headerConnector_.Visibility(Visibility::Collapsed);
  headerSlot_.Child(headerConnector_);
  middle.Children().Append(headerSlot_);
  bubbles_ = StackPanel();
  bubbles_.Orientation(Orientation::Horizontal);
  bubbles_.Spacing(8);
  bubbles_.VerticalAlignment(VerticalAlignment::Center);
  middle.Children().Append(bubbles_);
  Grid::SetColumn(middle, 1);
  topBar.Children().Append(middle);

  // a small muted Skip: leaves the whole flow, so nobody feels captive
  skipButton_ = MakeTextButton(Loc("skip"), colors::MutedBrush());
  skipButton_.VerticalAlignment(VerticalAlignment::Center);
  skipButton_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Skip();
  });
  Grid::SetColumn(skipButton_, 2);
  topBar.Children().Append(skipButton_);
  host_.Children().Append(topBar);

  // the page column
  scroll_ = ScrollViewer();
  scroll_.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
  Grid::SetRow(scroll_, 1);
  pageHost_ = ContentControl();
  pageHost_.HorizontalContentAlignment(HorizontalAlignment::Stretch);
  pageHost_.VerticalContentAlignment(VerticalAlignment::Stretch);
  pageHost_.HorizontalAlignment(HorizontalAlignment::Center);
  pageHost_.MaxWidth(560);
  pageHost_.Margin(Thickness{24, 8, 24, 24});
  scroll_.Content(pageHost_);
  host_.Children().Append(scroll_);

  // the connector in flight, above everything
  flightCanvas_ = Canvas();
  flightCanvas_.IsHitTestVisible(false);
  Grid::SetRowSpan(flightCanvas_, 2);
  flyer_ = Image();
  flyer_.Source(BitmapImage{Uri{kConnector}});
  flyer_.Visibility(Visibility::Collapsed);
  flightCanvas_.Children().Append(flyer_);
  host_.Children().Append(flightCanvas_);
  host_.SizeChanged([weak = weak_from_this()](auto const&, auto const&) {
    // a flight's target moved: land it now, in the slot, which follows the layout
    if (auto self = weak.lock(); self && self->inFlight_) self->LandConnector();
  });

  welcome_ = BuildWelcome();
  bandwidth_ = BuildBandwidth();
  providing_ = BuildProviding();
  referral_ = BuildReferral();
  offer_ = BuildOffer();
}

void Onboarding::ShowStep(int step) {
  const int previous = step_;
  step_ = std::clamp(step, 1, StepCount());
  // the step events: the page we leave completed (the forward path only;
  // Skip emits its own event first), the page we land on shown
  if (Sdk().eventsReady()) {
    if (0 < previous && previous < step_) {
      Sdk().events().OnboardingStepCompleted(OnboardingStepName(previous), previous,
                                             StepElapsedMs());
    }
    Sdk().events().OnboardingStepShown(OnboardingStepName(step_), step_, 0);
  }
  stepShownAt_ = std::chrono::steady_clock::now();

  // the connector: measure where it is leaving from before the page changes
  const bool leavingRoute = previous == 1 && step_ != 1 && visible_;
  const bool returningToRoute = previous != 1 && step_ == 1 && visible_ && connectorInHeader_;
  Rect from{};
  if (leavingRoute && heroSlot_) from = SlotRect(heroSlot_);
  if (returningToRoute && headerSlot_) from = SlotRect(headerSlot_);

  if (previous == 1 && step_ != 1) StopTrip();

  StackPanel page{nullptr};
  switch (step_) {
    case kOnboardingStepWelcome: page = welcome_; break;
    case kOnboardingStepBandwidth: page = bandwidth_; break;
    case kOnboardingStepProvide: page = providing_; break;
    case kOnboardingStepOffer: page = offer_; break;
    default: page = referral_; break;
  }
  pageHost_.Content(page);
  scroll_.ChangeView(nullptr, winrt::Windows::Foundation::IReference<double>{0.0}, nullptr, true);
  ApplyTopBar();
  if (step_ == kOnboardingStepBandwidth) ApplyBandwidth();
  if (step_ == kOnboardingStepReferral) ApplyReferral();
  // the paywall impressions, once per presentation: the plan page is the
  // onboarding's first paywall, the offer page its last (or, on its own, where
  // an email's offer link lands)
  if (step_ == kOnboardingStepWelcome && !planPaywallShown_ && Sdk().eventsReady()) {
    planPaywallShown_ = true;
    Sdk().events().PaywallShown(URNET_PAYWALL_ENTRY_POINT_ONBOARDING_PLAN, "", balance_.offer.active);
  }
  if (step_ == kOnboardingStepOffer && !offerPaywallShown_ && Sdk().eventsReady()) {
    offerPaywallShown_ = true;
    Sdk().events().PaywallShown(standalone_ ? standaloneEntryPoint_
                                            : std::string(URNET_PAYWALL_ENTRY_POINT_ONBOARDING_OFFER),
                                "", balance_.offer.active);
  }
  if (step_ == kOnboardingStepOffer) {
    ApplyPrices();
    if (Sdk().eventsReady()) {
      // the price the page shows: the offer's first year, or with no offer
      // the regular year and no expiry (android's offer page)
      const OfferPage offerPage = OfferPageFor(balance_.offer, balance_.tier);
      Sdk().events().OfferScreenShown(standalone_ ? standaloneSurface_ : std::string("final_screen"),
                                      balance_.offerExperimentId,
                                      balance_.offerVariant, balance_.tier.name, offerPage.firstCharge,
                                      offerPage.currency,
                                      offerPage.offer ? OfferExpiresInSeconds(balance_.offer) : 0);
    }
  }

  if (animations_) {
    page.Opacity(0);
    DoubleAnimation fade;
    fade.From(0.0);
    fade.To(1.0);
    fade.Duration(MillisDuration(220));
    Storyboard::SetTarget(fade, page);
    Storyboard::SetTargetProperty(fade, L"Opacity");
    Storyboard storyboard;
    storyboard.Children().Append(fade);
    storyboard.Begin();
  } else {
    page.Opacity(1);
  }

  host_.UpdateLayout();
  if (leavingRoute) {
    PlaceFlyer(from);
    FlyConnector(/*toHeader=*/true);
  } else if (returningToRoute) {
    PlaceFlyer(from);
    FlyConnector(/*toHeader=*/false);
  } else {
    // no flight: the mark rests in this page's slot, page 1's route or the bar's
    connectorInHeader_ = step_ != 1;
    LandConnector();
  }
  if (step_ == 1) StartTrip();
}

void Onboarding::ApplyTopBar() {
  backButton_.Visibility(1 < step_ && !standalone_ ? Visibility::Visible : Visibility::Collapsed);
  // Skip is not offered on the offer page: its own link is the way out
  skipButton_.Visibility(OnboardingShowsSkip(step_, offerEnabled_) ? Visibility::Visible
                                                                   : Visibility::Collapsed);
  // the header slot only exists after page 1: page 1 keeps the connector large
  // in its route line
  headerSlot_.Visibility(1 < step_ ? Visibility::Visible : Visibility::Collapsed);
  ApplyBubbles();
}

void Onboarding::ApplyTheme() {
  // the glow's stops are colors, not brushes
  if (!walkerGlow_ || walkerGlow_.GradientStops().Size() < 2) return;
  walkerGlow_.GradientStops().GetAt(0).Color(kWalkerGlow);
  walkerGlow_.GradientStops().GetAt(1).Color(colors::WithAlpha(kWalkerGlow, 0));
}

void Onboarding::ApplyBubbles() {
  bubbles_.Children().Clear();
  for (int index = 1; index <= StepCount(); ++index) {
    ShapeRectangle bubble;
    const bool current = index == step_;
    bubble.Width(current ? 22 : 8);
    bubble.Height(8);
    bubble.RadiusX(4);
    bubble.RadiusY(4);
    // the steps to come are decoration: the step's own words say where it is
    bubble.Fill(current   ? colors::MakeBrush(colors::kText)
                : index < step_ ? colors::MakeBrush(colors::WithAlpha(colors::kText, 0x8C))
                                : colors::MakeBrush(colors::kDecoration));
    bubbles_.Children().Append(bubble);
  }
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(
      bubbles_, hstring{Format("onboarding_step_of", static_cast<int64_t>(step_),
                               static_cast<int64_t>(StepCount()))});
}

// ---- the connector's flight ----------------------------------------------------

Rect Onboarding::SlotRect(FrameworkElement const& slot) {
  try {
    const auto origin = slot.TransformToVisual(host_).TransformPoint(Point{0, 0});
    return Rect{origin.X, origin.Y, static_cast<float>(slot.ActualWidth()),
                static_cast<float>(slot.ActualHeight())};
  } catch (...) {
    return Rect{};
  }
}

void Onboarding::PlaceFlyer(Rect const& rect) {
  Canvas::SetLeft(flyer_, rect.X);
  Canvas::SetTop(flyer_, rect.Y);
  flyer_.Width(rect.Width);
  flyer_.Height(rect.Height);
  flyer_.Visibility(Visibility::Visible);
}

// The mark rests in the slot it belongs to, which draws it: page 1's route,
// or after page 1 the top bar's slot beside the bubbles, so it moves with the
// bar whatever moves the bar (a resize, the bubbles changing when the offer
// page drops out). The flyer only carries it between the two.
void Onboarding::LandConnector() {
  if (flight_) flight_.Stop();
  inFlight_ = false;
  flyer_.Visibility(Visibility::Collapsed);
  if (headerConnector_) {
    headerConnector_.Visibility(connectorInHeader_ ? Visibility::Visible : Visibility::Collapsed);
  }
  if (routeConnector_) {
    routeConnector_.Visibility(connectorInHeader_ ? Visibility::Collapsed : Visibility::Visible);
  }
}

void Onboarding::FlyConnector(bool toHeader) {
  connectorInHeader_ = toHeader;
  // the flyer carries the mark until it lands: neither slot draws it meanwhile
  if (routeConnector_) routeConnector_.Visibility(Visibility::Collapsed);
  if (headerConnector_) headerConnector_.Visibility(Visibility::Collapsed);
  const auto target = toHeader ? SlotRect(headerSlot_) : SlotRect(heroSlot_);
  if (target.Width <= 0 || !animations_) {
    LandConnector();
    return;
  }

  if (flight_) flight_.Stop();
  inFlight_ = true;
  const int flight = ++flightCount_;
  flight_ = Storyboard();
  auto animate = [&](hstring const& property, double to) {
    DoubleAnimation animation;
    animation.To(to);
    animation.Duration(MillisDuration(kFlightMillis));
    animation.EnableDependentAnimation(true);
    CubicEase ease;
    ease.EasingMode(EasingMode::EaseInOut);
    animation.EasingFunction(ease);
    Storyboard::SetTarget(animation, flyer_);
    Storyboard::SetTargetProperty(animation, property);
    flight_.Children().Append(animation);
  };
  animate(L"(Canvas.Left)", target.X);
  animate(L"(Canvas.Top)", target.Y);
  animate(L"Width", target.Width);
  animate(L"Height", target.Height);
  flight_.Completed([weak = weak_from_this(), flight](auto const&, auto const&) {
    auto self = weak.lock();
    // landed: the slot draws the mark again (in the route, under the walker);
    // a flight a newer one replaced lands nothing
    if (!self || self->flightCount_ != flight) return;
    self->LandConnector();
  });
  flight_.Begin();
}

// ---- page 1: welcome ----------------------------------------------------------

FrameworkElement Onboarding::BuildRoute() {
  // You - - - [connector] - - - Internet, with the walker above it all
  Grid route;
  route.Height(kRouteHeightDip);
  ColumnDefinition you, lineA, mark, lineB, internet;
  you.Width(GridLength{0, GridUnitType::Auto});
  lineA.Width(GridLength{1, GridUnitType::Star});
  mark.Width(GridLength{0, GridUnitType::Auto});
  lineB.Width(GridLength{1, GridUnitType::Star});
  internet.Width(GridLength{0, GridUnitType::Auto});
  route.ColumnDefinitions().Append(you);
  route.ColumnDefinitions().Append(lineA);
  route.ColumnDefinitions().Append(mark);
  route.ColumnDefinitions().Append(lineB);
  route.ColumnDefinitions().Append(internet);

  auto stop = [&](hstring const& text, colors::ThemeColor color, int column) {
    auto label = MakeText(text, 13, colors::MakeBrush(color));
    label.FontFamily(FontFamily{L"Cascadia Mono, Consolas"});
    label.VerticalAlignment(VerticalAlignment::Center);
    label.Padding(
        Thickness{column == 0 ? 0.0 : 8.0, 2.0, column == 4 ? 0.0 : 8.0, 2.0});
    Grid::SetColumn(label, column);
    route.Children().Append(label);
  };
  auto dash = [&](int column) {
    ShapeLine line;
    line.X1(0);
    line.X2(1);
    line.Y1(0);
    line.Y2(0);
    line.Stretch(Stretch::Fill);
    line.StrokeThickness(1);
    line.Stroke(colors::MakeBrush(colors::WithAlpha(colors::kUrPink, 0x66)));
    DoubleCollection dashes;
    dashes.Append(6);
    dashes.Append(5);
    line.StrokeDashArray(dashes);
    line.VerticalAlignment(VerticalAlignment::Center);
    line.HorizontalAlignment(HorizontalAlignment::Stretch);
    line.Margin(Thickness{8, 0, 8, 0});
    Grid::SetColumn(line, column);
    route.Children().Append(line);
  };
  stop(Loc("route_you"), kRouteYou, 0);
  dash(1);
  dash(3);
  stop(Loc("route_internet"), kRouteInternet, 4);

  // the connector: the page draws it here; the host flies it into the header
  // on leaving this page
  heroSlot_ = Border();
  heroSlot_.Width(kRouteConnectorDip);
  heroSlot_.Height(kRouteConnectorDip);
  heroSlot_.Background(colors::MakeBrush(colors::kBackground));  // masks the line
  routeConnector_ = Image();
  routeConnector_.Source(BitmapImage{Uri{kConnector}});
  routeConnector_.Width(kRouteConnectorDip);
  routeConnector_.Height(kRouteConnectorDip);
  heroSlot_.Child(routeConnector_);
  heroSlot_.VerticalAlignment(VerticalAlignment::Center);
  Grid::SetColumn(heroSlot_, 2);
  route.Children().Append(heroSlot_);

  // the walker rides a canvas over the whole route
  walkerCanvas_ = Canvas();
  walkerCanvas_.Height(kRouteHeightDip);
  walkerCanvas_.IsHitTestVisible(false);
  Grid::SetColumnSpan(walkerCanvas_, 5);
  walker_ = Grid();
  walker_.Width(kWalkerDip);
  walker_.Height(kWalkerDip);
  walker_.Opacity(0);
  // a soft white glow, then the tile on top
  ShapeEllipse glow;
  glow.Margin(Thickness{-8, -8, -8, -8});
  walkerGlow_ = RadialGradientBrush();
  GradientStop glowCentre;
  glowCentre.Offset(0.45);
  walkerGlow_.GradientStops().Append(glowCentre);
  GradientStop glowEdge;
  glowEdge.Offset(1);
  walkerGlow_.GradientStops().Append(glowEdge);
  ApplyTheme();
  glow.Fill(walkerGlow_);
  walker_.Children().Append(glow);
  walkerImage_ = Image();
  walkerImage_.Width(kWalkerDip);
  walkerImage_.Height(kWalkerDip);
  walkerImage_.Source(BitmapImage{Uri{kPeople[0]}});
  walker_.Children().Append(walkerImage_);
  Canvas::SetTop(walker_, (kRouteHeightDip - kWalkerDip) / 2);
  walkerCanvas_.Children().Append(walker_);
  walkerCanvas_.SizeChanged([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      const double before = self->travel_;
      self->travel_ = std::max(0.0, self->walkerCanvas_.ActualWidth() - kWalkerDip);
      if (!self->animations_) {
        self->PlaceWalker(0.85);
      } else if (before <= 0 && 0 < self->travel_ && self->trip_) {
        // the first trip started before the route had a width: walk it now
        self->StartTrip();
      }
    }
  });
  route.Children().Append(walkerCanvas_);

  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAccessibilityView(
      route, winrt::Microsoft::UI::Xaml::Automation::Peers::AccessibilityView::Raw);
  return route;
}

void Onboarding::PlaceWalker(double fraction) {
  Canvas::SetLeft(walker_, travel_ * fraction);
  walker_.Opacity(1);
}

// One trip per storyboard, restarted on completion with the next member of a
// shuffled deck, so the swap happens while the walker is faded out and the
// clock never drifts from the walk.
void Onboarding::StartTrip() {
  if (!walker_ || !visible_ || step_ != 1) return;
  if (!animations_) {
    // rests near the internet end, wearing person 0
    walkerImage_.Source(BitmapImage{Uri{kPeople[0]}});
    PlaceWalker(0.85);
    return;
  }
  if (trip_) trip_.Stop();
  trip_ = Storyboard();

  DoubleAnimation walk;
  walk.From(travel_ * 0.01);
  walk.To(travel_ * 0.94);
  walk.Duration(MillisDuration(kTripMillis));
  walk.EnableDependentAnimation(true);
  Storyboard::SetTarget(walk, walker_);
  Storyboard::SetTargetProperty(walk, L"(Canvas.Left)");
  trip_.Children().Append(walk);

  DoubleAnimationUsingKeyFrames fade;
  auto keyFrame = [&](double at, double value) {
    LinearDoubleKeyFrame frame;
    frame.KeyTime(KeyTime{Millis(static_cast<int>(kTripMillis * at))});
    frame.Value(value);
    fade.KeyFrames().Append(frame);
  };
  keyFrame(0.0, 0);
  keyFrame(0.04, 1);
  keyFrame(0.88, 1);
  keyFrame(0.94, 0);
  keyFrame(1.0, 0);
  Storyboard::SetTarget(fade, walker_);
  Storyboard::SetTargetProperty(fade, L"Opacity");
  trip_.Children().Append(fade);

  trip_.Completed([weak = weak_from_this()](auto const&, auto const&) {
    auto self = weak.lock();
    if (!self || !self->visible_ || self->step_ != 1) return;
    // the deck: every member once, in a random order, before any repeats
    if (self->deck_.empty()) {
      for (int i = 0; i < static_cast<int>(std::size(kPeople)); ++i) {
        if (i != self->person_) self->deck_.push_back(i);
      }
      std::shuffle(self->deck_.begin(), self->deck_.end(), std::mt19937{std::random_device{}()});
    }
    self->person_ = self->deck_.back();
    self->deck_.pop_back();
    self->walkerImage_.Source(BitmapImage{Uri{kPeople[self->person_]}});
    self->StartTrip();
  });
  trip_.Begin();
}

void Onboarding::StopTrip() {
  if (trip_) {
    trip_.Stop();
    trip_ = nullptr;
  }
  if (walker_) walker_.Opacity(0);
}

// only the yearly plan carries the trial: the button says what the click does,
// and a coin's says "Pay with {method}"
void Onboarding::ApplyPlanCta(bool yearly) {
  if (!checkoutButton_) return;
  if (cryptopay::IsCoin(method_)) {
    checkoutButton_.Content(winrt::box_value(hstring{Format("crypto_pay_button", PaymentMethodName(method_))}));
    return;
  }
  checkoutButton_.Content(winrt::box_value(PlanPicker::CtaLabel(yearly, plans_.TrialDays())));
}

StackPanel Onboarding::BuildWelcome() {
  StackPanel page;
  page.Spacing(0);

  page.Children().Append(BuildRoute());
  auto routeGap = Border();
  routeGap.Height(20);
  page.Children().Append(routeGap);

  page.Children().Append(MakeTitle(Loc("welcome_to_urnetwork")));
  auto tagline = MakeLead(Loc("intro_verifiable_encryption"));
  tagline.Margin(Thickness{0, 16, 0, 0});
  page.Children().Append(tagline);

  // the plans (the shared picker): room for the halo, and air
  // after the tagline
  auto plans = plans_.Build();
  plans.Margin(Thickness{0, 32, 0, 0});
  page.Children().Append(plans);
  plans_.onSelect = [weak = weak_from_this()](bool yearly) {
    if (auto self = weak.lock()) {
      if (yearly && self->offerEnabled_ && self->balance_.offer.active && Sdk().eventsReady()) {
        Sdk().events().OfferCardTapped(PlanName(true));
      }
      self->ApplyPlanCta(yearly);
      self->ApplySkipTrial();
    }
  };

  // the welcome offer under the picker while the network's offer is active:
  // the static deadline, the trial timeline and the terms (OfferLines)
  auto welcomeOffer = welcomeOffer_.Build(/*compact=*/false);
  welcomeOffer.Margin(Thickness{0, 16, 0, 0});
  welcomeOffer.Visibility(Visibility::Collapsed);
  page.Children().Append(welcomeOffer);

  // the payment method, directly above the CTA (crypto-pay §6.1): this page
  // skips the upgrade sheet's products page, so the row joins its picker;
  // shown only while the server sells a coin
  auto methods = welcomeMethods_.Build();
  methods.Margin(Thickness{0, 16, 0, 0});
  page.Children().Append(methods);
  welcomeMethods_.onSelect = [weak = weak_from_this()](std::string const& method) {
    if (auto self = weak.lock()) self->ChooseMethod(method);
  };

  checkoutButton_ = MakePrimaryButton(PlanPicker::CtaLabel(plans_.Yearly(), plans_.TrialDays()));
  checkoutButton_.Margin(Thickness{0, 16, 0, 0});
  checkoutButton_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->StartCheckout(self->plans_.Yearly());
  });
  page.Children().Append(checkoutButton_);

  // a coin's fine print under the CTA
  welcomeFinePrint_ = MakeText(Loc("crypto_fine_print_yearly"), 12, colors::MutedBrush(), true);
  welcomeFinePrint_.Margin(Thickness{0, 8, 0, 0});
  welcomeFinePrint_.Visibility(Visibility::Collapsed);
  page.Children().Append(welcomeFinePrint_);

  // the year paid at once, without its trial
  auto skipTrial = welcomeSkipTrial_.Build();
  skipTrial.Margin(Thickness{0, 16, 0, 0});
  page.Children().Append(skipTrial);
  welcomeSkipTrial_.onClick = [weak = weak_from_this()] {
    if (auto self = weak.lock()) self->StartCheckout(true, /*skipTrial=*/true);
  };

  // the other ways in, as quiet links at the bottom: the screen is about
  // starting the free trial
  StackPanel links;
  links.Spacing(4);
  links.HorizontalAlignment(HorizontalAlignment::Center);
  links.Margin(Thickness{0, 32, 0, 0});
  auto community = MakeTextButton(Loc("community_edition"), colors::MutedBrush());
  community.HorizontalAlignment(HorizontalAlignment::Center);
  community.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->ShowStep(2);
  });
  links.Children().Append(community);
  auto redeem = MakeTextButton(Loc("redeem_balance_code"), colors::MutedBrush());
  redeem.HorizontalAlignment(HorizontalAlignment::Center);
  redeem.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      if (self->actions_.redeemCode) self->actions_.redeemCode();
    }
  });
  links.Children().Append(redeem);
  page.Children().Append(links);

  if (animations_) {
    haloStoryboard_ = plans_.HaloPulse();
    haloStoryboard_.Begin();
  }
  return page;
}

// ---- page 2: your bandwidth ------------------------------------------------------

StackPanel Onboarding::BuildBandwidth() {
  StackPanel page;
  page.Spacing(16);
  page.Children().Append(MakeTitle(Loc("your_bandwidth")));
  page.Children().Append(MakeLead(Loc("you_get_free_data_every_day")));

  StackPanel bar;
  bar.Spacing(4);
  bar.Margin(Thickness{0, 16, 0, 0});
  Grid barHost;
  barHost.Height(12);
  bar.Children().Append(barHost);
  StackPanel legend;
  legend.Orientation(Orientation::Horizontal);
  legend.Spacing(8);
  bar.Children().Append(legend);
  usageBar_ = std::make_unique<UsageBar>(barHost, legend);

  Grid daily;
  ColumnDefinition label, value;
  label.Width(GridLength{1, GridUnitType::Star});
  value.Width(GridLength{0, GridUnitType::Auto});
  daily.ColumnDefinitions().Append(label);
  daily.ColumnDefinitions().Append(value);
  daily.Margin(Thickness{0, 8, 0, 0});
  daily.Children().Append(MakeText(Loc("daily_data_balance"), 14, colors::MutedBrush()));
  dailyValue_ = MakeText(hstring{L""}, 14, colors::MutedBrush());
  Grid::SetColumn(dailyValue_, 1);
  daily.Children().Append(dailyValue_);
  bar.Children().Append(daily);
  page.Children().Append(bar);

  // the compute balance under it: its page opens over this one, and closes back to it
  computeBar_ = sidecar::compute::ComputeBar::Make(
      App().sidecarHost().compute(),
      {.barHeight = 12, .gap = 4, .keyGap = 8, .insetX = 8, .insetY = 8, .outset = true},
      [weak = weak_from_this()] {
        auto self = weak.lock();
        if (!self || !self->actions_.openCompute) return;
        self->actions_.openCompute([weak] {
          if (auto self = weak.lock()) self->computeBar_->Focus();
        });
      });
  page.Children().Append(computeBar_->root());

  // the free allowance the server grants (pro.yml free.data per data_period),
  // never a number typed into the app; hidden until the balance has loaded
  dailyLine_ = MakeText(hstring{L""}, 16, colors::TextBrush(), true);
  dailyLine_.Margin(Thickness{0, 16, 0, 0});
  dailyLine_.Visibility(Visibility::Collapsed);
  page.Children().Append(dailyLine_);

  auto next = MakePrimaryButton(Loc("next"));
  next.Margin(Thickness{0, 32, 0, 0});
  next.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->ShowStep(3);
  });
  page.Children().Append(next);
  return page;
}

void Onboarding::ApplyBandwidth() {
  if (!usageBar_) return;
  usageBar_->Update(balance_.usedByteCount, balance_.pendingByteCount,
                    balance_.availableByteCount);
  // the daily balance once a snapshot has landed, its state before
  // (planview::FigureFor), never an invented "0 B" (monitor alert 213)
  switch (planview::FigureFor(balance_.loaded, balance_.lastReadFailed, Sdk().IsLoggedIn())) {
    case planview::FigureView::Figure:
      rows::ApplyFieldState(dailyValue_, rows::FieldState::Loaded,
                            H(FormatByteCountCompact(balance_.startBalanceByteCount)));
      break;
    case planview::FigureView::Loading:
      rows::ApplyFieldState(dailyValue_, rows::FieldState::Loading);
      break;
    case planview::FigureView::Failed:
      rows::ApplyFieldState(dailyValue_, rows::FieldState::Failed);
      break;
    case planview::FigureView::NoSession:
      rows::ApplyFieldState(dailyValue_, rows::FieldState::NoSession);
      break;
  }
  if (0 < balance_.startBalanceByteCount) {
    const std::wstring amount = FormatDailyAllowance(balance_.startBalanceByteCount);
    dailyLine_.Text(hstring{Format("default_daily_data", amount)});
    dailyLine_.Visibility(Visibility::Visible);
  } else {
    dailyLine_.Visibility(Visibility::Collapsed);
  }
}

// ---- page 3: contribute bandwidth ---------------------------------------------------

StackPanel Onboarding::BuildProviding() {
  StackPanel page;
  page.Spacing(16);
  page.Children().Append(MakeTitle(Loc("reliability_settings")));
  page.Children().Append(MakeLead(Loc("provide_intro_lead")));
  page.Children().Append(MakeBullet(Loc("provide_intro_bullet_devices")));
  page.Children().Append(MakeBullet(Loc("provide_intro_bullet_people")));

  // the provide mode picker, with one line under each option saying what it
  // does; Never needs none
  Border card;
  card.CornerRadius(CornerRadius{12, 12, 12, 12});
  // a fill step off the page in both themes (kRowFill): this one has no edge
  card.Background(colors::MakeBrush(colors::kRowFill));
  card.Padding(Thickness{16, 16, 16, 16});
  card.Margin(Thickness{0, 16, 0, 0});
  StackPanel body;
  body.Spacing(8);
  StackPanel headingRow;
  headingRow.Orientation(Orientation::Horizontal);
  headingRow.Spacing(8);
  ShapeEllipse indicator;
  indicator.Width(8);
  indicator.Height(8);
  indicator.Fill(colors::MakeBrush(colors::kUrCoral));
  indicator.VerticalAlignment(VerticalAlignment::Center);
  headingRow.Children().Append(indicator);
  headingRow.Children().Append(MakeText(Loc("provide_mode"), 14, colors::TextBrush()));
  body.Children().Append(headingRow);

  struct Mode {
    const char* value;
    const char* label;
    const char* description;  // nullptr: no line
  };
  static constexpr Mode kModes[] = {
      {"auto", "auto", "provide_mode_auto_description"},
      {"always", "always", "provide_mode_always_description"},
      {"network", "network", "provide_mode_network_description"},
      {"never", "never", nullptr},
  };
  const std::string current = Sdk().StoredProvideControlMode();
  RadioButtons radios;
  int selected = 3;
  for (int i = 0; i < 4; ++i) {
    StackPanel item;
    item.Spacing(4);
    item.Children().Append(MakeText(Loc(kModes[i].label), 14, colors::TextBrush()));
    if (kModes[i].description) {
      item.Children().Append(MakeText(Loc(kModes[i].description), 12, colors::MutedBrush(), true));
    }
    radios.Items().Append(item);
    if (current == kModes[i].value) selected = i;
  }
  radios.SelectedIndex(selected);
  radios.SelectionChanged([](IInspectable const& sender, SelectionChangedEventArgs const&) {
    auto picker = sender.try_as<RadioButtons>();
    if (!picker) return;
    const int index = picker.SelectedIndex();
    if (index < 0 || 4 <= index) return;
    Sdk().SetProvideControlMode(kModes[index].value);
  });
  body.Children().Append(radios);
  card.Child(body);
  page.Children().Append(card);

  auto next = MakePrimaryButton(Loc("next"));
  next.Margin(Thickness{0, 32, 0, 0});
  next.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->ShowStep(4);
  });
  page.Children().Append(next);
  return page;
}

// ---- page 4: refer friends -----------------------------------------------------------

StackPanel Onboarding::BuildReferral() {
  StackPanel page;
  page.Spacing(16);
  page.Children().Append(MakeTitle(Loc("refer_friends_header")));
  page.Children().Append(MakeLead(Loc("when_you_refer_a_friend")));

  // the program's terms from the sdk's referral snapshot (its display
  // defaults until the server's land; the store opens it at sign-in, before
  // this flow shows), a dash with none
  const std::optional<urnet::ReferralSnapshot> referral = Balance().Referral();
  const std::wstring bonus = referral ? std::to_wstring(referral->bonus_gib_per_day) : L"—";
  const std::wstring referred =
      referral ? std::to_wstring(referral->referred_bonus_gib_per_day) : L"—";
  page.Children().Append(MakeBullet(hstring{Format("refer_friends_perks", bonus)}));
  page.Children().Append(MakeBullet(hstring{Format("refer_friends_they_get_data", referred)}));

  // the gold king-frog panel (android IntroductionReferral and the Account
  // "Refer and earn" page show the same panel alone; its bar is the only
  // referral progress bar on the step)
  referralCard_.Build(page, animations_);

  auto done = MakePrimaryButton(Loc("get_connected"));
  referralDone_ = done;
  done.Margin(Thickness{0, 24, 0, 0});
  // the offer page follows (everyone reaches it); the holdout finishes here
  done.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      const int next = OnboardingReferralNext(self->offerEnabled_);
      if (next == 0) {
        if (Sdk().eventsReady()) {
          Sdk().events().OnboardingStepCompleted(OnboardingStepName(self->step_), self->step_,
                                                 self->StepElapsedMs());
        }
        if (self->actions_.finish) self->actions_.finish();
      } else {
        self->ShowStep(next);
      }
    }
  });
  page.Children().Append(done);
  return page;
}

void Onboarding::ApplyReferral() { referralCard_.Apply(); }

// ---- page 5: the welcome offer (mmm/onboarding/PLAN.md "in-app offer screen")
// The same offer the plan page showed, restated: headline, the billed amount
// as the most prominent number, the static deadline, the trial timeline, one
// primary CTA, and the always-visible "Continue with the free plan". No
// countdown, and no second offer when the user declines.

StackPanel Onboarding::BuildOffer() {
  StackPanel page;
  page.Spacing(0);
  offerEyebrow_ = MakeText(hstring{}, 11, colors::MakeBrush(colors::kReferralGold));
  offerEyebrow_.CharacterSpacing(200);
  offerEyebrow_.Margin(Thickness{0, 12, 0, 0});
  page.Children().Append(offerEyebrow_);
  offerHeadline_ = MakeTitle(hstring{});
  offerHeadline_.Margin(Thickness{0, 8, 0, 0});
  page.Children().Append(offerHeadline_);

  // the offer card: the price lines in the gold dress, then the supporting lines
  Border card;
  card.CornerRadius(CornerRadius{12, 12, 12, 12});
  card.BorderThickness(Thickness{1, 1, 1, 1});
  card.BorderBrush(colors::ProGoldBrush());
  card.Background(colors::CardBrush());
  card.Padding(Thickness{16, 16, 16, 16});
  card.Margin(Thickness{0, 24, 0, 0});
  StackPanel lines;
  lines.Spacing(4);
  offerPrice_ = MakeLead(hstring{}, 22);
  lines.Children().Append(offerPrice_);
  offerThen_ = MakeText(hstring{}, 13, colors::MutedBrush(), true);
  lines.Children().Append(offerThen_);
  offerTrial_ = MakeText(hstring{}, 13, colors::MakeBrush(colors::kProGoldLight), true);
  lines.Children().Append(offerTrial_);
  auto offerLines = offerLines_.Build(/*compact=*/false);
  offerLines.Margin(Thickness{0, 12, 0, 0});
  lines.Children().Append(offerLines);
  // one trial per account and per card, or that this account had its one
  offerTrialNote_ = MakeText(hstring{}, 13, colors::MutedBrush(), true);
  offerTrialNote_.Margin(Thickness{0, 4, 0, 0});
  lines.Children().Append(offerTrialNote_);
  card.Child(lines);
  page.Children().Append(card);

  // the payment method, directly above the CTA (crypto-pay §6.1), one
  // selection with page 1's row
  auto methods = offerMethods_.Build();
  methods.Margin(Thickness{0, 24, 0, 0});
  page.Children().Append(methods);
  offerMethods_.onSelect = [weak = weak_from_this()](std::string const& method) {
    if (auto self = weak.lock()) self->ChooseMethod(method);
  };

  offerCta_ = MakePrimaryButton(hstring{});
  offerCta_.Margin(Thickness{0, 32, 0, 0});
  offerCta_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->StartCheckout(true);
  });
  page.Children().Append(offerCta_);

  // a coin's fine print under the CTA
  offerFinePrint_ = MakeText(Loc("crypto_fine_print_yearly"), 12, colors::MutedBrush(), true);
  offerFinePrint_.Margin(Thickness{0, 8, 0, 0});
  offerFinePrint_.Visibility(Visibility::Collapsed);
  page.Children().Append(offerFinePrint_);

  // the year paid at once, without its trial
  auto skipTrial = offerSkipTrial_.Build();
  skipTrial.Margin(Thickness{0, 16, 0, 0});
  page.Children().Append(skipTrial);
  offerSkipTrial_.onClick = [weak = weak_from_this()] {
    if (auto self = weak.lock()) self->StartCheckout(true, /*skipTrial=*/true);
  };

  auto keepFree = MakeTextButton(Loc("continue_with_free_plan"), colors::MutedBrush());
  keepFree.HorizontalAlignment(HorizontalAlignment::Center);
  keepFree.Margin(Thickness{0, 8, 0, 0});
  // the decline: finishes exactly as Skip used to, and is never re-offered
  keepFree.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      if (Sdk().eventsReady()) {
        Sdk().events().OfferDeclined("continue_free", self->StepElapsedMs());
        Sdk().events().OnboardingStepCompleted(OnboardingStepName(self->step_), self->step_,
                                               self->StepElapsedMs());
      }
      if (self->actions_.finish) self->actions_.finish();
    }
  });
  page.Children().Append(keepFree);
  return page;
}

}  // namespace urnw
