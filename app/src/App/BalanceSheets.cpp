// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "BalanceSheets.h"

#include "ApiErrorKindSdk.h"
#include "BalanceCodeRedeem.h"
#include "CallFailureWords.h"
#include "CheckoutBridgeError.h"
#include "CheckoutPageFit.h"
#include "CheckoutSessionMode.h"
#include "PaymentRefusal.h"
#include "PaymentWindow.h"

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Microsoft.Web.WebView2.Core.h>
#include <winrt/Windows.Globalization.DateTimeFormatting.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <string_view>
#include <utility>

#include <nlohmann/json.hpp>

#include "ClientEvents.h"
#include "CryptoPaySdk.h"
#include "DataInfo.h"
#include "DialogDismiss.h"
#include "GuestConversion.h"
#include "Localization.h"
#include "Log.h"
#include "PageContext.h"  // pages::HostedProxiesPartOfPro
#include "Paths.h"
#include "PricePresentation.h"
#include "ProFeaturesNotice.h"
#include "SheetFit.h"  // sheetfit: sheets clamp to the window at open time
#include "StatsFormat.h"
#include "Strings.h"
#include "SubscriptionStateSdk.h"
#include "SubscriptionStateText.h"  // the price in the reader's locale
#include "Theme.h"
#include "UrColors.h"
#include "UrComponents.h"  // kit::kIconFontFamily
#include "UrlQuery.h"

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Documents;
using namespace winrt::Microsoft::UI::Xaml::Media;

// NOTE on captures: control event handlers capture the owning sheet weakly
// (see StatsSheets.cpp). The window holds the sheet's shared_ptr while the
// dialog is showing, so lock() always succeeds during interaction.

namespace urnw {

// BalanceCodeRedeem.h reads a gift code's kind by its text, and a discounted
// gift pack's two refusals and another network's code by the sdk's outcomes
static_assert(std::string_view(urnet::BalanceCodeKindProGift) == kBalanceCodeKindProGift);
static_assert(std::string_view(urnet::BalanceCodeRedeemOutcomeOwnGift) == kBalanceCodeRedeemOutcomeOwnGift);
static_assert(std::string_view(urnet::BalanceCodeRedeemOutcomeWelcomeOffer) ==
              kBalanceCodeRedeemOutcomeWelcomeOffer);
static_assert(std::string_view(urnet::BalanceCodeRedeemOutcomeRedeemedElsewhere) ==
              kBalanceCodeRedeemOutcomeRedeemedElsewhere);
// ...and PaymentRefusal.h the refused trial card's codes
static_assert(std::string_view(urnet::PurchaseErrorCodeIncorrectCvc) == kPurchaseErrorCodeIncorrectCvc);
static_assert(std::string_view(urnet::PurchaseErrorCodeCardDeclined) == kPurchaseErrorCodeCardDeclined);
// ...and a free trial's that didn't start, with the question's phases
static_assert(std::string_view(urnet::PurchaseErrorCodeTrialUsed) == kPurchaseErrorCodeTrialUsed);
static_assert(std::string_view(urnet::PurchaseErrorCodeTrialNeedsCard) == kPurchaseErrorCodeTrialNeedsCard);
static_assert(std::string_view(urnet::TrialQuestionPhaseAsking) == trialquestion::kPhaseAsking);
static_assert(std::string_view(urnet::TrialQuestionPhaseAnswering) == trialquestion::kPhaseAnswering);
static_assert(std::string_view(urnet::TrialQuestionPhaseConfirm) == trialquestion::kPhaseConfirm);
static_assert(std::string_view(urnet::TrialQuestionPhaseSubscribed) == trialquestion::kPhaseSubscribed);
static_assert(std::string_view(urnet::TrialQuestionPhaseOtherPlan) == trialquestion::kPhaseOtherPlan);
static_assert(std::string_view(urnet::TrialQuestionPhaseClosed) == trialquestion::kPhaseClosed);
static_assert(std::string_view(urnet::TrialQuestionPhaseCheckout) == trialquestion::kPhaseCheckout);

namespace {

// wingdi.h declares ::Ellipse; alias the XAML shape for unqualified use
using ShapeEllipse = winrt::Microsoft::UI::Xaml::Shapes::Ellipse;

constexpr winrt::Windows::UI::Color kTransparent{0, 0, 0, 0};

// The ur.io bridge page (mmm/ur.io react EmbeddedCheckout.jsx): mounts Stripe's
// Embedded Checkout for the session's client_secret — the card form stays in
// Stripe's iframe, no card data ever touches the app — and hands control back
// by navigating to the redirect_link:
//   done:  urnetwork://checkout?status=complete&session_id=cs_...
//   error: urnetwork://checkout?errorCode=<code>&errorMessage=...
// (the error's code is one of urnet::CheckoutBridgeError*, CheckoutBridgeError.h)
// The session is redirect_on_completion "never" (CheckoutSessionMode.h), so the
// done hand-back comes from Stripe's onComplete on the bridge page, in place.
// The url and the hand-back are the SDK's envelope
// (urnet::buildInlineCheckoutBridgeUrl, urnet::parseCheckoutRedirect; linux
// UpgradeSheet parity). There is no cancel
// url: Stripe's embedded flow never leaves the page, so the checkout header's
// own close (X) is the only way out. A urnetwork:// navigation is a hand-back
// only from a document on the pay pages' origin (RoutePayNavigation).
// The ur.io embedded pay page (mmm/ur.io /app/pay-sheet): mounts Stripe's
// Payment Element for the payment sheet's client secret, confirms the intent,
// and hands control back by navigating to the return url (success) or posting
// {type: "ur-pay", status} to the host (WebView2 WebMessageReceived, through
// window.chrome.webview.postMessage). A message counts only from the top
// document on the pay pages' origin (urnet::isPayWebViewMessageSource on the
// message's Source); no script relays the page's window messages, which any
// frame could post. Its url is the SDK's (urnet::buildPaySheetUrl, linux
// UpgradeSheet parity), so the page says the first charge and its date above
// the form; the return url is the SDK's urnet::PaySheetReturnLink.
constexpr const char* kPayReturn = "urnetwork://pay/done";
static_assert(std::string_view(urnet::PaySheetReturnLink) == kPayReturn);
// The crypto invoice's QR frame at most (cryptopay::QrLayoutFor): four dip a
// module for the server's longest uris (tools/crypto-pay-tests.cpp)
constexpr double kInvoiceQrSide = 320;

hstring H(std::string const& s) { return winrt::to_hstring(s); }

// True when the Evergreen WebView2 runtime (msedgewebview2) is installed. The
// WebView2 SDK ships with the app, but the runtime is a separate install —
// in-box on Windows 11, usual-but-not-guaranteed on Windows 10 — so embedded
// checkout probes before asking the server for an embedded session, and the
// hosted flow covers the miss with no error surfaced.
bool WebView2RuntimeAvailable() {
  try {
    return !winrt::Microsoft::Web::WebView2::Core::CoreWebView2Environment::
                GetAvailableBrowserVersionString()
                .empty();
  } catch (...) {
    return false;
  }
}

// A window the pay page or the checkout bridge opens (PaymentWindow.h). One
// of Stripe's to authenticate the card (3D Secure) stays in the app: left
// unhandled, WebView2 opens it on this profile with window.opener kept, so the
// challenge's answer reaches the payment page. Every other window
// (target=_blank links: Stripe's terms and privacy) goes to the system browser,
// and only a web or mail link does (urnet::isPayWebViewSystemBrowserUri): a
// window on another scheme a page names (file:, an app's protocol) opens
// nowhere.
void RouteNewWindow(
    winrt::Microsoft::Web::WebView2::Core::CoreWebView2NewWindowRequestedEventArgs const& args) {
  const std::string uri = urnw::Narrow(std::wstring_view{args.Uri()});
  if (PaymentWindowRouteFor(uri) == PaymentWindowRoute::InApp) {
    return;
  }
  args.Handled(true);
  if (!urnet::isPayWebViewSystemBrowserUri(uri)) return;
  try {
    winrt::Windows::System::Launcher::LaunchUriAsync(Uri(args.Uri()));
  } catch (...) {
  }
}

// The document a pay web view shows until a navigation commits: the
// CoreWebView2's Source, "" before there is one.
std::string PayWebViewDocument(winrt::Microsoft::UI::Xaml::Controls::WebView2 const& view) {
  try {
    if (auto core = view.CoreWebView2()) return urnw::Narrow(std::wstring_view{core.Source()});
  } catch (...) {
  }
  return std::string();
}

// A top-level navigation in the pay page's or the checkout bridge's WebView2
// (NavigationStarting fires for the top document only), decided by the sdk
// (urnet::payWebViewNavigationFor, sdk pay_web_view.go): the pay pages and
// Stripe load; a link the user follows off them goes to the system browser;
// a payment step's redirects keep loading; an app link hands back only from a
// document on the pay pages' origin; nothing else loads. Returns the hand-back
// link to take, "" for none.
std::string RoutePayNavigation(
    winrt::Microsoft::UI::Xaml::Controls::WebView2 const& view,
    winrt::Microsoft::Web::WebView2::Core::CoreWebView2NavigationStartingEventArgs const& args) {
  const std::string uri = urnw::Narrow(std::wstring_view{args.Uri()});
  // a link the user followed: a gesture's navigation, not a server's redirect
  const bool userLink = args.IsUserInitiated() && !args.IsRedirected();
  const std::string route = urnet::payWebViewNavigationFor(uri, PayWebViewDocument(view), userLink);
  if (route == urnet::PayWebViewNavigationLoad) return std::string();
  args.Cancel(true);
  if (route == urnet::PayWebViewNavigationHandBack) return uri;
  if (route == urnet::PayWebViewNavigationSystemBrowser && urnet::isPayWebViewSystemBrowserUri(uri)) {
    try {
      winrt::Windows::System::Launcher::LaunchUriAsync(Uri(args.Uri()));
    } catch (...) {
    }
  }
  return std::string();
}

// A UI string from the shared localization store, by key id (Localization.h).
// Every user-facing string in these sheets comes through Loc or urnw::Format.
hstring Loc(std::string_view key) { return hstring{Localized(key)}; }

std::string TrimWhitespace(std::string const& value) {
  const auto begin = value.find_first_not_of(" \t\r\n");
  if (begin == std::string::npos) return "";
  const auto end = value.find_last_not_of(" \t\r\n");
  return value.substr(begin, end - begin + 1);
}

TextBlock MakeText(hstring const& text, double fontSize, Brush const& brush = nullptr,
                   bool wrap = false) {
  TextBlock tb;
  tb.Text(text);
  tb.FontSize(fontSize);
  if (brush) tb.Foreground(brush);
  if (wrap) tb.TextWrapping(TextWrapping::Wrap);
  return tb;
}

// A free trial, or any card purchase, that was started too often, by the sdk's reading
// of a refusal: when it can start again, in the reader's language and time. nullopt for
// any other refusal.
std::optional<hstring> StartLimitLine(std::optional<urnet::StripeRefusedStart> const& refused) {
  if (!refused) return std::nullopt;
  if (refused->line == urnet::StripeRefusedStartLineTrial) {
    return hstring{Format("trial_refused_try_after", Widen(FormatLocalDateTime(refused->retry_time_unix_millis)))};
  }
  if (refused->line == urnet::StripeRefusedStartLineGeneral) {
    return hstring{Format("purchase_refused_try_after", Widen(FormatLocalDateTime(refused->retry_time_unix_millis)))};
  }
  return std::nullopt;
}

ContentDialog MakeDialog(XamlRoot const& root, hstring const& title,
                         dismiss::Dismissal dismissal = {}) {
  ContentDialog dialog;
  dialog.XamlRoot(root);
  if (!title.empty()) dialog.Title(winrt::box_value(title));
  dialog.CloseButtonText(Loc("close"));
  // brand sheet surface (android SheetBlack: a sheet sits ABOVE the page)
  dialog.Background(colors::SheetBrush());
  // hosted outside the window's tree, so it takes the theme itself
  theme::Track(dialog);
  dismiss::CloseOnDismiss(dialog, std::move(dismissal));
  return dialog;
}

std::optional<Style> AccentButtonStyle() {
  auto resources = Application::Current().Resources();
  auto key = winrt::box_value(hstring(L"AccentButtonStyle"));
  if (resources.HasKey(key)) {
    if (auto style = resources.Lookup(key).try_as<Style>()) return style;
  }
  return std::nullopt;
}

// a tappable hyperlink run for `label`, opening `url` in the default browser
Hyperlink MakeLink(std::wstring const& label, std::wstring const& url) {
  Hyperlink link;
  try {
    link.NavigateUri(Uri(hstring{url}));
  } catch (...) {
    // a malformed store url leaves plain (unlinked) styled text
  }
  Run run;
  run.Text(hstring{label});
  link.Inlines().Append(run);
  return link;
}

void AppendRun(TextBlock const& text, std::wstring const& value) {
  if (value.empty()) return;
  Run run;
  run.Text(hstring{value});
  text.Inlines().Append(run);
}

}  // namespace

void SetMarkdownLinkText(TextBlock const& text, std::wstring const& value,
                         double fontSize) {
  text.Inlines().Clear();
  text.FontSize(fontSize);
  text.TextWrapping(TextWrapping::Wrap);
  size_t pos = 0;
  while (pos < value.size()) {
    const size_t open = value.find(L'[', pos);
    const size_t mid = open == std::wstring::npos ? std::wstring::npos
                                                  : value.find(L"](", open + 1);
    const size_t end =
        mid == std::wstring::npos ? std::wstring::npos : value.find(L')', mid + 2);
    if (open == std::wstring::npos || mid == std::wstring::npos ||
        end == std::wstring::npos) {
      AppendRun(text, value.substr(pos));
      return;
    }
    AppendRun(text, value.substr(pos, open - pos));
    text.Inlines().Append(MakeLink(value.substr(open + 1, mid - open - 1),
                                   value.substr(mid + 2, end - mid - 2)));
    pos = end + 1;
  }
}

void SetTermsMarkerText(TextBlock const& text, std::wstring const& value,
                        double fontSize) {
  struct Marker {
    std::wstring_view start;
    std::wstring_view end;
    std::wstring_view url;
  };
  static constexpr Marker kMarkers[] = {
      {L"{terms_start}", L"{terms_end}", L"https://ur.io/terms"},
      {L"{privacy_start}", L"{privacy_end}", L"https://ur.io/privacy"},
  };

  text.Inlines().Clear();
  text.FontSize(fontSize);
  text.TextWrapping(TextWrapping::Wrap);
  size_t pos = 0;
  while (pos < value.size()) {
    // the earliest start marker at/after pos
    const Marker* next = nullptr;
    size_t nextAt = std::wstring::npos;
    for (auto const& marker : kMarkers) {
      const size_t at = value.find(marker.start, pos);
      if (at != std::wstring::npos && at < nextAt) {
        next = &marker;
        nextAt = at;
      }
    }
    if (!next) {
      AppendRun(text, value.substr(pos));
      return;
    }
    const size_t innerBegin = nextAt + next->start.size();
    const size_t innerEnd = value.find(next->end, innerBegin);
    if (innerEnd == std::wstring::npos) {
      AppendRun(text, value.substr(pos));
      return;
    }
    AppendRun(text, value.substr(pos, nextAt - pos));
    text.Inlines().Append(MakeLink(value.substr(innerBegin, innerEnd - innerBegin),
                                   std::wstring{next->url}));
    pos = innerEnd + next->end.size();
  }
}

void PairTermsLabel(CheckBox const& box, TextBlock const& label) {
  namespace automation = winrt::Microsoft::UI::Xaml::Automation;
  using automation::Peers::AccessibilityView;
  if (!box || !label) return;
  // The checkbox takes its name from the sentence — it has no content of its
  // own, so without this it is a nameless CheckBox in the UIA tree...
  automation::AutomationProperties::SetLabeledBy(box, label);
  // ...and the sentence itself then has to LEAVE the control view, or it is
  // announced once as the checkbox's name and immediately again as the text
  // sitting beside it. Verified in the tree before this existed:
  //   CheckBox 'I agree to URnetwork's Terms ... Privacy Policy'
  //   Text     'I agree to URnetwork's Terms ... Privacy Policy'
  automation::AutomationProperties::SetAccessibilityView(label, AccessibilityView::Raw);
  // PER-ELEMENT, not a subtree hide. The two Hyperlinks inside that sentence
  // are the only way to reach the terms and the privacy policy without a
  // mouse, and they are children of the element just hidden — so each is put
  // back into the content view explicitly.
  for (auto const& run : label.Inlines()) {
    if (auto link = run.try_as<Hyperlink>()) {
      automation::AutomationProperties::SetAccessibilityView(link, AccessibilityView::Content);
    }
  }
}

// ---- RedeemCodeSheet --------------------------------------------------------

namespace {

// An RFC 3339 time as a date in the user's locale and time zone ("12/24/2026"),
// as the crypto year's renewal notice dates its grace (CryptoAccountRows); ""
// when it does not read.
std::wstring LocalDateText(std::string const& rfc3339) {
  const std::optional<int64_t> seconds = cryptopay::ParseRfc3339(rfc3339);
  if (!seconds) return std::wstring();
  try {
    winrt::Windows::Globalization::DateTimeFormatting::DateTimeFormatter formatter(L"shortdate");
    return std::wstring{formatter.Format(
        winrt::clock::from_sys(std::chrono::sys_seconds{std::chrono::seconds{*seconds}}))};
  } catch (...) {
    return Widen(rfc3339.substr(0, 10));
  }
}

// The gift confirmation (BalanceCodeRedeem.h ShowsQueuedGiftLine): the day a
// year queued after the network's paid Pro period starts, or "A year of Pro is
// yours." `pro` is the sdk classification's: a gift found in the redeemed list
// has only its end, and is never queued.
hstring GiftRedeemedText(urnet::RedeemBalanceCodePro const& pro) {
  const bool queued = pro.queued;
  const std::wstring date = queued && pro.start_time ? LocalDateText(*pro.start_time) : std::wstring();
  return ShowsQueuedGiftLine(queued, !date.empty()) ? hstring{Format("gift_pro_redeemed_queued", date)}
                                                    : Loc("gift_pro_redeemed");
}

}  // namespace

std::shared_ptr<RedeemCodeSheet> RedeemCodeSheet::Create(XamlRoot const& root,
                                                         SdkHost& sdk,
                                                         std::function<void(bool)> onRedeemed) {
  auto sheet = std::shared_ptr<RedeemCodeSheet>(
      new RedeemCodeSheet(sdk, std::move(onRedeemed)));
  sheet->Build(root);
  return sheet;
}

void RedeemCodeSheet::Build(XamlRoot const& root) {
  dialog_ = MakeDialog(root, Loc("redeem_code"));
  dialog_.PrimaryButtonText(Loc("redeem"));
  dialog_.IsPrimaryButtonEnabled(false);
  dialog_.DefaultButton(ContentDialogButton::Primary);

  Grid content;
  content.MinWidth(sheetfit::Width(root, 400));

  // form: code entry + inline error + where-to-get-codes note
  formPanel_ = StackPanel();
  formPanel_.Spacing(8);

  codeBox_ = TextBox();
  codeBox_.Header(winrt::box_value(Loc("balance_code")));
  codeBox_.PlaceholderText(Loc("enter_balance_code"));
  // room for a code as a gift card prints it, in groups of four, which
  // urnet::isBalanceCodeFormatValid reads as the server does (no separators,
  // any case): capped at the code's own length, a grouped code was cut short
  codeBox_.MaxLength(static_cast<int32_t>(2 * urnet::BalanceCodeLength));
  codeBox_.TextChanged([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      const std::string code = urnw::Narrow(self->codeBox_.Text().c_str());
      self->dialog_.IsPrimaryButtonEnabled(!self->redeeming_ &&
                                           urnet::isBalanceCodeFormatValid(code));
      self->errorText_.Visibility(Visibility::Collapsed);
    }
  });
  formPanel_.Children().Append(codeBox_);

  errorText_ = MakeText(Loc("invalid_balance_code"), 12, colors::DangerBrush(), true);
  errorText_.Visibility(Visibility::Collapsed);
  formPanel_.Children().Append(errorText_);
  // "Still working" under the code while the redeem runs long
  formPanel_.Children().Append(stillWorking_.Line());

  // where codes come from: plain text, deliberately no link (macOS parity)
  auto note = MakeText(Loc("balance_code_where_to_buy"), 12, colors::MutedBrush(), true);
  note.Margin(Thickness{0, 4, 0, 0});
  formPanel_.Children().Append(note);

  content.Children().Append(formPanel_);

  // success: green check + confirmation + the amount added
  successPanel_ = StackPanel();
  successPanel_.Spacing(8);
  successPanel_.Visibility(Visibility::Collapsed);
  successPanel_.HorizontalAlignment(HorizontalAlignment::Center);
  successPanel_.Margin(Thickness{0, 16, 0, 16});
  auto check = MakeText(hstring{L"✓"}, 32, colors::MakeBrush(colors::kUrGreen));
  check.HorizontalAlignment(HorizontalAlignment::Center);
  successPanel_.Children().Append(check);
  auto redeemed = MakeText(Loc("balance_code_redeemed"), 15, colors::TextBrush(), true);
  redeemed.HorizontalAlignment(HorizontalAlignment::Center);
  successPanel_.Children().Append(redeemed);
  successAmountText_ = MakeText(hstring{L""}, 22, colors::TextBrush());
  successAmountText_.HorizontalAlignment(HorizontalAlignment::Center);
  successPanel_.Children().Append(successAmountText_);
  content.Children().Append(successPanel_);

  dialog_.Content(content);

  dialog_.PrimaryButtonClick([weak = weak_from_this()](
                                 auto const&, ContentDialogButtonClickEventArgs const& args) {
    args.Cancel(true);  // keep the dialog open; Submit decides what shows next
    if (auto self = weak.lock()) self->Submit();
  });
}

void RedeemCodeSheet::Submit() {
  const std::string secret = TrimWhitespace(urnw::Narrow(codeBox_.Text().c_str()));
  // IsLoggedIn(), not apiReady() - see WalletPage::ValidateWalletAddress.
  if (redeeming_ || !urnet::isBalanceCodeFormatValid(secret) || !sdk_.IsLoggedIn()) return;
  redeeming_ = true;
  dialog_.IsPrimaryButtonEnabled(false);
  codeBox_.IsEnabled(false);
  // the redeem is keyed: the sdk retries it for up to a minute, and the sheet
  // says it is still working after a while (owner decision 8)
  stillWorking_.Start();

  // what the redeem did is the sdk's: the redeem sent as typed, the network's
  // redeemed-code list when it did not credit, and the classification (a lost
  // answer is its unknown outcome, never an error)
  auto queue = dialog_.DispatcherQueue();
  auto weak = weak_from_this();
  sdk_.api().redeemBalanceCodeAndClassify(
      secret, [queue, weak](std::optional<urnet::BalanceCodeRedeemClassification> classification,
                            std::optional<std::string> /*err*/) {
        queue.TryEnqueue([weak, classification = std::move(classification)] {
          if (auto self = weak.lock()) self->ApplyResult(classification);
        });
      });
}

void RedeemCodeSheet::ApplyResult(
    std::optional<urnet::BalanceCodeRedeemClassification> const& classification) {
  redeeming_ = false;
  stillWorking_.Stop();
  // no classification is no answer
  const BalanceCodeRedeemNotice notice =
      BalanceCodeRedeemNoticeFor(classification ? classification->outcome : std::string());
  if (notice == BalanceCodeRedeemNotice::Redeemed) {
    formPanel_.Visibility(Visibility::Collapsed);
    successPanel_.Visibility(Visibility::Visible);
    if (classification->pro) {
      // a gift code: its year of Pro as a sentence under the title, never the
      // 0-byte transfer balance that comes with it
      successAmountText_.Text(GiftRedeemedText(*classification->pro));
      successAmountText_.FontSize(15);
      successAmountText_.TextWrapping(TextWrapping::Wrap);
      successAmountText_.TextAlignment(TextAlignment::Center);
    } else {
      successAmountText_.Text(H("+" + FormatByteCountCompact(classification->added_byte_count)));
    }
    dialog_.PrimaryButtonText(hstring{L""});  // nothing left to submit
    // the balance and the plan are read again, and the redeemed-code list
    if (onRedeemed_) onRedeemed_(/*credited=*/true);
    return;
  }
  codeBox_.IsEnabled(true);
  dialog_.IsPrimaryButtonEnabled(true);
  errorText_.Foreground(colors::DangerBrush());
  switch (notice) {
    case BalanceCodeRedeemNotice::AlreadyRedeemed:
      // this network has the data code: the data is on the balance (a retry
      // after a lost-but-credited response lands here). Not an error.
      errorText_.Text(Loc("balance_code_already_redeemed_message"));
      errorText_.Foreground(colors::TextBrush());
      if (onRedeemed_) onRedeemed_(/*credited=*/false);
      break;
    case BalanceCodeRedeemNotice::RedeemedElsewhere:
      // another network redeemed the code (a gift someone else used): its
      // own line, never the data line above. Nothing changed here.
      errorText_.Text(Loc("balance_code_redeemed_elsewhere_message"));
      break;
    case BalanceCodeRedeemNotice::Invalid:
      // a rejection of a code this network never redeemed: the sdk's outcome
      // in the reader's language, never the server's English words
      errorText_.Text(Loc("invalid_balance_code"));
      break;
    case BalanceCodeRedeemNotice::OwnGift:
      // a discounted gift pack's year on the account that bought it (owner
      // 2026-11-30): refused with nothing used up, so the code can go to
      // someone else. The app's words, never the server's or invalid's.
      errorText_.Text(Loc("gift_redeem_error_own_gift"));
      break;
    case BalanceCodeRedeemNotice::WelcomeOffer:
      // a discounted gift pack's year on an account that got the welcome
      // offer: the same, in its own words
      errorText_.Text(Loc("gift_redeem_error_welcome_offer"));
      break;
    default:
      // No answer (or an empty one) is NOT "invalid": the code may already be
      // applied, so the copy says to check the balance before trying again.
      errorText_.Text(Loc("balance_code_transport_error"));
      break;
  }
  errorText_.Visibility(Visibility::Visible);
}

// ---- DataInfoSheet ----------------------------------------------------------

namespace {

// One amount: the usage bar's dot and name with the amount at the right, and
// what it means under them.
StackPanel MakeDataInfoRow(hstring const& name, colors::ThemeColor const& dot,
                           std::wstring const& amount, hstring const& explanation) {
  StackPanel row;
  row.Spacing(4);
  Grid line;
  line.ColumnSpacing(8);
  ColumnDefinition nameColumn;
  nameColumn.Width(GridLength{1, GridUnitType::Star});
  ColumnDefinition amountColumn;
  amountColumn.Width(GridLength{0, GridUnitType::Auto});
  line.ColumnDefinitions().Append(nameColumn);
  line.ColumnDefinitions().Append(amountColumn);
  StackPanel key;
  key.Orientation(Orientation::Horizontal);
  key.Spacing(8);
  ShapeEllipse mark;
  mark.Width(8);
  mark.Height(8);
  mark.VerticalAlignment(VerticalAlignment::Center);
  mark.Fill(colors::MakeBrush(dot));
  key.Children().Append(mark);
  key.Children().Append(MakeText(name, 14, colors::MutedBrush()));
  line.Children().Append(key);
  auto value = MakeText(hstring{amount}, 14, colors::MutedBrush());
  Grid::SetColumn(value, 1);
  line.Children().Append(value);
  row.Children().Append(line);
  row.Children().Append(MakeText(explanation, 14, colors::TextBrush(), true));
  return row;
}

}  // namespace

std::shared_ptr<DataInfoSheet> DataInfoSheet::Create(XamlRoot const& root,
                                                     BalanceSnapshot const& balance,
                                                     sidecar::ComputeBalance& compute) {
  auto sheet = std::shared_ptr<DataInfoSheet>(new DataInfoSheet());
  sheet->Build(root, balance, compute);
  return sheet;
}

void DataInfoSheet::Build(XamlRoot const& root, BalanceSnapshot const& balance,
                          sidecar::ComputeBalance& compute) {
  dialog_ = MakeDialog(root, Loc("data_info_title"));

  StackPanel content;
  content.Spacing(16);
  content.MinWidth(360);
  content.MaxWidth(440);

  // the usage bar's split, names and colors (UsageBar.cpp)
  const auto info = datainfo::DataInfoFrom(
      balance.startBalanceByteCount, balance.availableByteCount, balance.pendingByteCount,
      [](int64_t bytes) { return Widen(FormatByteCountCompact(bytes)); });
  content.Children().Append(MakeDataInfoRow(Loc("used_data_key"), colors::kSeriesBlue,
                                            info.used, Loc("data_info_used")));
  content.Children().Append(MakeDataInfoRow(Loc("pending_data_key"), colors::kUrCoral,
                                            info.pending, Loc("data_info_pending")));
  content.Children().Append(MakeDataInfoRow(Loc("available_data_key"), colors::kDecoration,
                                            info.available, Loc("data_info_available")));

  // the daily balance, as the Account card's row prints it
  Grid daily;
  daily.ColumnSpacing(8);
  ColumnDefinition labelColumn;
  labelColumn.Width(GridLength{1, GridUnitType::Star});
  ColumnDefinition valueColumn;
  valueColumn.Width(GridLength{0, GridUnitType::Auto});
  daily.ColumnDefinitions().Append(labelColumn);
  daily.ColumnDefinitions().Append(valueColumn);
  daily.Children().Append(MakeText(Loc("daily_data_balance"), 14, colors::MutedBrush()));
  auto dailyValue = MakeText(hstring{info.daily}, 14, colors::MutedBrush());
  Grid::SetColumn(dailyValue, 1);
  daily.Children().Append(dailyValue);
  content.Children().Append(daily);

  // the compute balance under the transfer balance's figures. A dialog can't have its page
  // over it, so the sheet goes, and the window brings it back after the page.
  computeBar_ = sidecar::compute::ComputeBar::Make(
      compute, {.barHeight = 12, .gap = 4, .keyGap = 8, .insetX = 8, .insetY = 8, .outset = true}, [this] {
        asksForCompute_ = true;
        dialog_.Hide();
      });
  content.Children().Append(computeBar_->root());

  // Pro gets no free daily grant, so no refresh line
  if (datainfo::ShowsFreeRefresh(balance.isPro)) {
    refreshText_ = MakeText(hstring{L""}, 14, colors::MutedBrush(), true);
    content.Children().Append(refreshText_);
    auto text = refreshText_;
    // stopped with the sheet, which the window drops once ShowAsync returns
    refreshTicker_.Start([text] {
      text.Text(hstring{Format("data_info_refresh_at", FreeRefreshCountdownText())});
    });
  }

  dialog_.Content(content);
}

// ---- UpgradeSheet -----------------------------------------------------------

std::shared_ptr<UpgradeSheet> UpgradeSheet::Make(XamlRoot const& root, SdkHost& sdk,
                                                 SubscriptionBalanceStore& balance,
                                                 CryptoInvoiceStore& invoice, bool freeRefresh) {
  auto sheet = std::shared_ptr<UpgradeSheet>(new UpgradeSheet(sdk, balance, invoice));
  sheet->freeRefresh_ = freeRefresh;
  sheet->Build(root);
  // the checkout's backdrop is a color, not a brush: set again at each theme
  sheet->themeBackdrop_ = theme::Subscribe([weak = std::weak_ptr<UpgradeSheet>(sheet)] {
    auto self = weak.lock();
    if (self && self->webview_) self->webview_.DefaultBackgroundColor(colors::kBackground);
  });
  return sheet;
}

std::shared_ptr<UpgradeSheet> UpgradeSheet::Create(XamlRoot const& root, SdkHost& sdk,
                                                   SubscriptionBalanceStore& balance,
                                                   CryptoInvoiceStore& invoice, bool freeRefresh) {
  auto sheet = Make(root, sdk, balance, invoice, freeRefresh);
  // A card payment refused after an earlier sheet closed (the store keeps it,
  // CardPaymentReport.h) shows on these products, with Try again for its plan.
  // Not over a confirmation still running: that is another purchase's wait.
  const BalancePollState poll = balance.CurrentPoll();
  if (!poll.confirming) sheet->ApplyCardRefusal(poll.cardRefusal);
  return sheet;
}

UpgradeSheet::~UpgradeSheet() {
  // no invoice polls on for a sheet that is gone
  invoice_.SetShowing(false);
  EndTrialQuestion();
}

std::shared_ptr<UpgradeSheet> UpgradeSheet::CreateForCheckout(XamlRoot const& root, SdkHost& sdk,
                                                              SubscriptionBalanceStore& balance,
                                                              CryptoInvoiceStore& invoice,
                                                              bool yearly, std::string const& method,
                                                              bool skipTrial) {
  auto sheet = Make(root, sdk, balance, invoice, /*freeRefresh=*/false);
  // the page started a purchase: an earlier card payment's refusal is not the
  // one to show (Card starts a new attempt, and a coin is another method)
  balance.ClearCardRefusal();
  // the page's choice is the sheet's: its row shows it, and a refusal or Pay
  // another way comes back to it
  sheet->wantedMethod_ = method;
  sheet->methods_.Select(method);
  sheet->ApplyMethod(sheet->methods_.Method());
  if (cryptopay::IsCoin(method)) {
    // a coin opens its invoice instead of the checkout (crypto-pay §6.3): the
    // one in progress if there is one (§6.2.1, BeginCryptoInvoice), else a new
    // one; a coin the server stopped listing starts nothing and leaves the
    // products page on Card, unless an invoice is in progress
    if (cryptopay::IsCoin(sheet->methods_.Method())) {
      sheet->BeginCryptoInvoice();
    } else {
      sheet->ShowInvoiceInProgress();
    }
    return sheet;
  }
  sheet->plans_.Select(yearly);
  sheet->subscribeButton_.Content(
      winrt::box_value(PlanPicker::CtaLabel(yearly, sheet->plans_.TrialDays())));
  sheet->ApplySkipTrial();
  sheet->BeginCheckout(skipTrial);
  return sheet;
}

std::shared_ptr<UpgradeSheet> UpgradeSheet::CreateForInvoice(XamlRoot const& root, SdkHost& sdk,
                                                             SubscriptionBalanceStore& balance,
                                                             CryptoInvoiceStore& invoice) {
  auto sheet = Make(root, sdk, balance, invoice, /*freeRefresh=*/false);
  // a coin's invoice: an earlier card payment's refusal is no longer the one
  // to show
  balance.ClearCardRefusal();
  // the purchase began in an earlier showing: there is no start to cancel here
  sheet->invoiceResumed_ = true;
  const cryptopay::CryptoInvoiceView view = invoice.Current();
  if (cryptopay::IsCoin(view.asset)) sheet->purchaseMethod_ = view.asset;
  sheet->ShowInvoice();
  return sheet;
}

std::shared_ptr<UpgradeSheet> UpgradeSheet::CreateForPaidInvoice(XamlRoot const& root, SdkHost& sdk,
                                                                 SubscriptionBalanceStore& balance,
                                                                 CryptoInvoiceStore& invoice,
                                                                 cryptopay::CryptoInvoiceView const& paid,
                                                                 std::string const& refundCode) {
  auto sheet = Make(root, sdk, balance, invoice, /*freeRefresh=*/false);
  // the purchase began in an earlier showing: the one completion this sheet
  // reports (ShowPage) names its coin and its quote
  sheet->invoiceResumed_ = true;
  if (cryptopay::IsCoin(paid.asset)) sheet->purchaseMethod_ = paid.asset;
  if (0 < paid.priceUsd) sheet->purchasePriceUsd_ = paid.priceUsd;
  // the success page that follows a paid invoice, with its refund code
  sheet->invoicePaid_ = true;
  sheet->paidRefundCode_ = refundCode;
  sheet->ShowPage(Page::Success);
  return sheet;
}

std::shared_ptr<UpgradeSheet> UpgradeSheet::CreateForCrypto(XamlRoot const& root, SdkHost& sdk,
                                                            SubscriptionBalanceStore& balance,
                                                            CryptoInvoiceStore& invoice) {
  auto sheet = Make(root, sdk, balance, invoice, /*freeRefresh=*/false);
  // the payment failed notice asked for a coin: an earlier card payment's
  // refusal is not the one to show
  balance.ClearCardRefusal();
  const BalanceSnapshot snapshot = balance.Current();
  const std::vector<cryptopay::PaymentTabView> tabs = cryptopay::PaymentTabsFor(
      snapshot.cryptoAssets, snapshot.cryptoUnavailableAssets, snapshot.offer.active);
  const std::string remembered = invoice.PaymentMethod();
  std::string coin;
  if (cryptopay::IsCoin(remembered) && cryptopay::MethodOffered(tabs, remembered)) {
    coin = remembered;
  } else {
    for (const cryptopay::PaymentTabView& tab : tabs) {
      if (!tab.available) continue;
      coin = cryptopay::TabCoinFor(tab, std::string(), remembered);
      if (!coin.empty()) break;
    }
  }
  if (!cryptopay::IsCoin(coin) || !cryptopay::MethodOffered(tabs, coin)) return sheet;
  // as a tap on the coin would, less remembering it: its row, the yearly plan
  // (a coin locks monthly), the coin's button and fine print
  sheet->wantedMethod_ = coin;
  sheet->methods_.Select(coin);
  sheet->ApplyMethod(sheet->methods_.Method());
  return sheet;
}

void UpgradeSheet::Build(XamlRoot const& root) {
  // Escape and a click outside leave two pages, and their button closes them:
  // the card page (the typed card would be lost, or the bank's check broken
  // off) and a refund code not copied or saved yet, which is shown this once.
  // And they wait for the answer to a yes to the trial question, a minute at most.
  dismiss::Dismissal dismissal;
  dismissal.allowed = [weak = weak_from_this()] {
    auto self = weak.lock();
    return !self || (self->page_ != Page::Checkout && !self->paidRefund_.Unsaved() &&
                     !trialquestion::HoldsSheet(self->trialView_,
                                                std::chrono::steady_clock::now() - self->answeringSince_));
  };
  dialog_ = MakeDialog(root, hstring{L""}, std::move(dismissal));

  Grid content;
  content.MinWidth(sheetfit::Width(root, 440));

  // ---- products page (macOS UpgradeSubscriptionSheet) ----
  productsPanel_ = StackPanel();
  productsPanel_.Spacing(12);

  // "Get Pro", the same heading onboarding, Android and Apple give this sheet
  auto proTitle = MakeText(Loc("get_pro"), 28, colors::TextBrush(), true);
  productsPanel_.Children().Append(proTitle);
  // What UR Pro adds, under the title whatever opened the sheet (owner,
  // 2026-12-21: Pro's benefits on every Get Pro sheet, "Longer, with hosted
  // proxies"): the benefits sentence every Get Pro sheet uses
  // (pro_benefits_tooltip, as Android's and Apple's), word for word; once the
  // server reports hosted proxies as part of Pro, the one that names them and
  // the browser extension (ProFeaturesNotice.h BenefitsKey). The
  // connect page's out-of-data notice keeps its own line
  // (out_of_data_free_body). A gate's own limit is the notice's to say, as a
  // fact about the plan.
  auto benefits = MakeText(Loc(profeatures::BenefitsKey(pages::HostedProxiesPartOfPro())), 14,
                           colors::MutedBrush(), true);
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
      benefits, L"acceptance.upgrade.benefits");
  productsPanel_.Children().Append(benefits);
  // A blocked connect adds the one other line: upgrading must not read as the
  // only way back, so the sheet says when the free data refreshes and offers
  // to wait for it.
  if (freeRefresh_) {
    freeRefreshText_ = MakeText(hstring{L""}, 14, colors::MutedBrush(), true);
    productsPanel_.Children().Append(freeRefreshText_);
    auto text = freeRefreshText_;
    freeRefreshTicker_.Start([text] {
      text.Text(hstring{Format("insufficient_balance_refreshes_in", FreeRefreshCountdownText())});
    });
    // reserved data may come back before the refresh; used up does not
    {
      const BalanceSnapshot snapshot = balance_.Current();
      balance::AccountBalance read;
      read.known = snapshot.loaded;
      read.pro = snapshot.isPro;
      read.availableBytes = snapshot.availableByteCount;
      read.openTransferBytes = snapshot.pendingByteCount;
      read.fetchedAtMs = snapshot.fetchedAtMillis;
      const std::wstring kind =
          OutOfBalanceKindText(balance::OutOfBalanceKindFor(read), snapshot.pendingByteCount);
      if (!kind.empty()) {
        productsPanel_.Children().Append(MakeText(hstring{kind}, 14, colors::MutedBrush(), true));
      }
    }
    Button waitForRefresh;
    waitForRefresh.Content(winrt::box_value(Loc("wait_for_refresh")));
    waitForRefresh.HorizontalAlignment(HorizontalAlignment::Stretch);
    winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
        waitForRefresh, L"acceptance.upgrade.wait-for-refresh");
    waitForRefresh.Click([weak = weak_from_this()](auto const&, auto const&) {
      if (auto self = weak.lock()) self->dialog_.Hide();
    });
    productsPanel_.Children().Append(waitForRefresh);
  }

  // the plan picker the onboarding welcome page shows: yearly in the gold
  // dress with the trial, selected by default, monthly plain below it. One
  // component, so Get Pro and onboarding cannot drift; the prices are the
  // same store literals onboarding prints.
  auto plans = plans_.Build();
  // the halo breathes exactly as on the onboarding welcome page: the storyboard
  // can only run once the rectangle is in the tree, so begin on Loaded
  haloStoryboard_ = plans_.HaloPulse();
  plans_.Halo().Loaded([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      if (self->haloStoryboard_ && !self->closed_) self->haloStoryboard_.Begin();
    }
  });
  plans.Margin(Thickness{0, 32, 0, 0});  // room for the halo
  productsPanel_.Children().Append(plans);
  plans_.onSelect = [weak = weak_from_this()](bool) {
    // the button says what the click does: the plan's for Card, the coin's
    // otherwise (a plan picked after a refused card is a fresh start, not a
    // Try again, and the store forgets the refusal)
    if (auto self = weak.lock()) {
      self->cardRefused_ = false;
      self->balance_.ClearCardRefusal();
      self->subscribeButton_.Content(winrt::box_value(self->CtaLabel()));
      self->ApplyPlanNote();
      self->ApplySkipTrial();
    }
  };

  // the network's welcome offer while it is active (read-only: the picker's
  // yearly card already prints the first-year price; this is the deadline
  // and the terms). Issued elsewhere — the sheet never issues one.
  auto offerLine = offerLine_.Build(/*compact=*/true);
  offerLine.Margin(Thickness{0, 4, 0, 0});
  offerLine.Visibility(Visibility::Collapsed);
  productsPanel_.Children().Append(offerLine);
  ApplyPrices();

  checkoutErrorText_ = MakeText(hstring{L""}, 12, colors::DangerBrush(), true);
  // selectable: a failed browser launch appends the checkout url for the user
  // to copy out by hand (LaunchHosted)
  checkoutErrorText_.IsTextSelectionEnabled(true);
  checkoutErrorText_.Visibility(Visibility::Collapsed);
  // a live region: a refused card's line arrives long after the click, while
  // the sheet waits, and is announced when it shows (RefuseCard)
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetLiveSetting(
      checkoutErrorText_, winrt::Microsoft::UI::Xaml::Automation::Peers::AutomationLiveSetting::Assertive);
  productsPanel_.Children().Append(checkoutErrorText_);

  // the payment method, after the plan cards and directly above the buy
  // button (crypto-pay §6.1); shown only while the server sells a coin, so
  // without one the sheet is exactly what it was
  auto methodRow = methods_.Build();
  methodRow.Margin(Thickness{0, 4, 0, 0});
  productsPanel_.Children().Append(methodRow);
  methods_.onSelect = [weak = weak_from_this()](std::string const& method) {
    if (auto self = weak.lock()) {
      // remembered on this device for the next surface that asks
      self->wantedMethod_ = method;
      self->invoice_.SetPaymentMethod(method);
      self->checkoutErrorText_.Visibility(Visibility::Collapsed);
      // the refused card's line went with the error text, and the store
      // forgets the refusal
      self->cardRefused_ = false;
      self->balance_.ClearCardRefusal();
      self->ApplyMethod(method);
    }
  };

  // subscribe row: the accent button with a small in-flight ring
  Grid subscribeRow;
  subscribeButton_ = Button();
  // only the yearly plan carries the trial: the button says what the click does
  subscribeButton_.Content(winrt::box_value(PlanPicker::CtaLabel(plans_.Yearly(), plans_.TrialDays())));
  subscribeButton_.HorizontalAlignment(HorizontalAlignment::Stretch);
  if (auto style = AccentButtonStyle()) subscribeButton_.Style(*style);
  subscribeButton_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      // a coin pays through its invoice; Card through the checkout
      if (cryptopay::IsCoin(self->methods_.Method())) {
        self->BeginCryptoInvoice();
      } else {
        self->BeginCheckout();
      }
    }
  });
  subscribeRow.Children().Append(subscribeButton_);
  subscribeRing_ = ProgressRing();
  subscribeRing_.Width(16);
  subscribeRing_.Height(16);
  subscribeRing_.IsActive(false);
  subscribeRing_.HorizontalAlignment(HorizontalAlignment::Right);
  subscribeRing_.VerticalAlignment(VerticalAlignment::Center);
  subscribeRing_.Margin(Thickness{0, 0, 12, 0});
  subscribeRow.Children().Append(subscribeRing_);
  subscribeRow.Margin(Thickness{0, 4, 0, 0});
  productsPanel_.Children().Append(subscribeRow);

  // when the plan starts, for someone with time left that they paid for
  planNote_ = MakeText(hstring{}, 12, colors::MutedBrush(), true);
  planNote_.Visibility(Visibility::Collapsed);
  productsPanel_.Children().Append(planNote_);

  // a coin's fine print under its button; Card keeps today's copy alone
  cryptoFinePrint_ = MakeText(Loc("crypto_fine_print_yearly"), 12, colors::MutedBrush(), true);
  cryptoFinePrint_.Visibility(Visibility::Collapsed);
  productsPanel_.Children().Append(cryptoFinePrint_);

  // the year paid at once, without its trial
  productsPanel_.Children().Append(skipTrialButton_.Build());
  skipTrialButton_.onClick = [weak = weak_from_this()] {
    if (auto self = weak.lock()) self->BeginCheckout(/*skipTrial=*/true);
  };

  auto terms = TextBlock();
  terms.Foreground(colors::MutedBrush());
  SetMarkdownLinkText(
      terms, Localized("by_subscribing_you_agree_to_urnetwork_s_terms"), 12);
  productsPanel_.Children().Append(terms);

  content.Children().Append(productsPanel_);
  // the row from the balance's coins, now that the button it changes exists
  ApplyMethods();

  // ---- embedded checkout page (the webview swaps in over the products) ----
  // Brand chrome around the ur.io/checkout page: the dialog background is
  // already the #101010 sheet surface the page itself uses.
  checkoutPanel_ = StackPanel();
  checkoutPanel_.Spacing(8);
  checkoutPanel_.Visibility(Visibility::Collapsed);
  Grid checkoutHeader;
  // the product name is never translated (the store marks it so; linux parity)
  auto checkoutTitle = MakeText(hstring{L"UR Pro"}, 18, colors::TextBrush());
  checkoutTitle.VerticalAlignment(VerticalAlignment::Center);
  checkoutHeader.Children().Append(checkoutTitle);
  Button checkoutClose;
  winrt::Microsoft::UI::Xaml::Controls::FontIcon closeGlyph;
  closeGlyph.Glyph(hstring{L"\uE711"});  // Segoe Fluent/MDL2 "Cancel" (X)
  closeGlyph.FontSize(12);
  checkoutClose.Content(closeGlyph);
  checkoutClose.HorizontalAlignment(HorizontalAlignment::Right);
  checkoutClose.VerticalAlignment(VerticalAlignment::Center);
  ToolTipService::SetToolTip(checkoutClose, winrt::box_value(Loc("close")));
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(
      checkoutClose, Loc("close"));
  checkoutClose.Click([weak = weak_from_this()](auto const&, auto const&) {
    // back to the products; the abandoned embedded session just expires
    if (auto self = weak.lock()) {
      if (self->page_ == Page::Checkout && !self->purchaseEmitted_) {
        self->EmitPurchase("cancelled");
        self->purchaseEmitted_ = true;
      }
      self->ShowPage(Page::Products);
    }
  });
  checkoutHeader.Children().Append(checkoutClose);
  checkoutPanel_.Children().Append(checkoutHeader);
  // the webview (inserted per attempt) sits under a loading ring in this slot
  webviewSlot_ = Grid();
  // sized from the window at open, not fixed: a 440x480 slot inside a 400x480
  // window pushes the sheet -- and the checkout page's own controls -- past the
  // glass (sheetfit). Its height is all the dialog can give below the header,
  // not 480: the payment page's own button ends a form taller than that
  // (CheckoutPageFit.h)
  webviewSlot_.MinWidth(sheetfit::Width(root, 440));
  webviewSlot_.Height(checkoutfit::ViewHeight(root.Size().Height));
  webviewSlot_.Background(colors::BackgroundBrush());
  checkoutRing_ = ProgressRing();
  checkoutRing_.Width(36);
  checkoutRing_.Height(36);
  checkoutRing_.IsActive(false);
  checkoutRing_.HorizontalAlignment(HorizontalAlignment::Center);
  checkoutRing_.VerticalAlignment(VerticalAlignment::Center);
  webviewSlot_.Children().Append(checkoutRing_);
  checkoutPanel_.Children().Append(webviewSlot_);
  content.Children().Append(checkoutPanel_);

  // ---- waiting page (paying in the browser / webhook confirmation) ----
  waitingPanel_ = StackPanel();
  waitingPanel_.Spacing(12);
  waitingPanel_.Visibility(Visibility::Collapsed);
  waitingPanel_.Margin(Thickness{0, 24, 0, 24});
  ProgressRing waitRing;
  waitRing.Width(36);
  waitRing.Height(36);
  waitRing.IsActive(true);
  waitRing.HorizontalAlignment(HorizontalAlignment::Center);
  waitingPanel_.Children().Append(waitRing);
  auto waitTitle = MakeText(Loc("waiting_for_approval"), 18, colors::TextBrush());
  waitTitle.HorizontalAlignment(HorizontalAlignment::Center);
  waitingPanel_.Children().Append(waitTitle);
  // the body names where the payment is finishing: the browser (hosted) or
  // the just-closed embedded form ("Processing payment")
  waitingBodyText_ =
      MakeText(Loc("checkout_opened_in_browser"), 14, colors::MutedBrush(), true);
  waitingBodyText_.HorizontalAlignment(HorizontalAlignment::Center);
  waitingBodyText_.TextAlignment(TextAlignment::Center);
  waitingPanel_.Children().Append(waitingBodyText_);
  content.Children().Append(waitingPanel_);

  // ---- success page (macOS PurchaseSuccessView) ----
  successPanel_ = StackPanel();
  successPanel_.Visibility(Visibility::Collapsed);
  Border successCard;
  successCard.CornerRadius(CornerRadius{12, 12, 12, 12});
  successCard.Padding(Thickness{24, 24, 24, 24});
  // the pale lime under the dark ink, in both themes
  successCard.Background(colors::MakeBrush(colors::kAccentFill));
  StackPanel successBody;
  successBody.Spacing(8);
  auto premium = MakeText(Loc("you_re_premium"), 22, colors::MakeBrush(colors::kInverseText));
  successBody.Children().Append(premium);
  successBody.Children().Append(
      MakeText(Loc("thanks_for_building_the_new_internet_with_us"), 16,
               colors::MakeBrush(colors::kInverseText), true));
  // the account the plan is on, for a customer with several (the sdk's rule:
  // nothing for a guest or without a name); the sheet is built per opening,
  // so this is the signed-in network's
  if (auto jwt = sdk_.ParsedJwt()) {
    const std::string account =
        urnet::planAccountName(kit::SanitizeExternalDisplayText(jwt->NetworkName),
                               IsGuestNetwork(jwt->GuestMode, balance_.Current().guest));
    if (!account.empty()) {
      successBody.Children().Append(MakeText(hstring{Format("plan_account_name", Widen(account))},
                                             14, colors::MakeBrush(colors::kInverseText), true));
    }
  }
  successCard.Child(successBody);
  successPanel_.Children().Append(successCard);
  content.Children().Append(successPanel_);

  // ---- timeout page (the confirmation poll gave up) ----
  timeoutPanel_ = StackPanel();
  timeoutPanel_.Spacing(12);
  timeoutPanel_.Visibility(Visibility::Collapsed);
  timeoutPanel_.Margin(Thickness{0, 24, 0, 24});
  auto clock = MakeText(hstring{L"\uE823"}, 32, colors::MutedBrush());  // Segoe clock glyph
  clock.FontFamily(FontFamily(kit::kIconFontFamily));
  clock.HorizontalAlignment(HorizontalAlignment::Center);
  timeoutPanel_.Children().Append(clock);
  auto timeoutBody =
      MakeText(Loc("purchase_confirmation_timeout"), 14, colors::MutedBrush(), true);
  timeoutBody.TextAlignment(TextAlignment::Center);
  timeoutPanel_.Children().Append(timeoutBody);
  content.Children().Append(timeoutPanel_);

  // ---- the question after a free trial that didn't start (TrialQuestion.h) ----
  namespace automation = winrt::Microsoft::UI::Xaml::Automation;
  trialPanel_ = StackPanel();
  trialPanel_.Spacing(12);
  trialPanel_.Visibility(Visibility::Collapsed);
  trialTitle_ = MakeText(hstring{}, 22, colors::TextBrush(), true);
  trialTitle_.FontWeight(winrt::Windows::UI::Text::FontWeights::Bold());
  trialPanel_.Children().Append(trialTitle_);
  trialText_ = MakeText(hstring{}, 14, colors::TextBrush(), true);
  automation::AutomationProperties::SetAutomationId(trialText_, L"acceptance.upgrade.trial-question");
  // it comes long after the click, and what happened to the payment is read out
  automation::AutomationProperties::SetLiveSetting(trialText_, automation::Peers::AutomationLiveSetting::Polite);
  trialPanel_.Children().Append(trialText_);
  trialTerms_ = MakeText(hstring{}, 12, colors::MutedBrush(), true);
  trialPanel_.Children().Append(trialTerms_);
  trialRing_ = ProgressRing();
  trialRing_.Width(24);
  trialRing_.Height(24);
  trialPanel_.Children().Append(trialRing_);
  trialPanel_.Children().Append(trialStillWorking_.Line());
  trialPayButton_ = Button();
  trialPayButton_.HorizontalAlignment(HorizontalAlignment::Stretch);
  if (auto style = AccentButtonStyle()) trialPayButton_.Style(*style);
  automation::AutomationProperties::SetAutomationId(trialPayButton_, L"acceptance.upgrade.trial-question.pay");
  trialPayButton_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->RunTrialCommand();
  });
  trialPanel_.Children().Append(trialPayButton_);
  // a new purchase by card instead (the sdk's OtherWayKey)
  trialOtherWayButton_ = Button();
  trialOtherWayButton_.HorizontalAlignment(HorizontalAlignment::Stretch);
  automation::AutomationProperties::SetAutomationId(trialOtherWayButton_, L"acceptance.upgrade.trial-question.other-way");
  trialOtherWayButton_.Click([weak = weak_from_this()](auto const&, auto const&) {
    auto self = weak.lock();
    if (self && self->trialQuestion_ && !trialquestion::OtherWayKeyFor(self->trialView_).empty()) {
      self->trialQuestion_->takeOtherWay();
    }
  });
  trialPanel_.Children().Append(trialOtherWayButton_);
  trialNotNowButton_ = Button();
  trialNotNowButton_.Content(winrt::box_value(Loc(trialquestion::kNotNowKey)));
  trialNotNowButton_.HorizontalAlignment(HorizontalAlignment::Stretch);
  automation::AutomationProperties::SetAutomationId(trialNotNowButton_, L"acceptance.upgrade.trial-question.not-now");
  trialNotNowButton_.Click([weak = weak_from_this()](auto const&, auto const&) {
    auto self = weak.lock();
    if (self && self->trialQuestion_ && trialquestion::ButtonsEnabled(self->trialView_)) self->trialQuestion_->notNow();
  });
  trialPanel_.Children().Append(trialNotNowButton_);
  content.Children().Append(trialPanel_);

  // ---- the question before a year paid without its refused trial (AskPayNow) ----
  payNowPanel_ = StackPanel();
  payNowPanel_.Spacing(12);
  payNowPanel_.Visibility(Visibility::Collapsed);
  payNowTitle_ = MakeText(hstring{}, 22, colors::TextBrush(), true);
  payNowTitle_.FontWeight(winrt::Windows::UI::Text::FontWeights::Bold());
  payNowPanel_.Children().Append(payNowTitle_);
  payNowTime_ = MakeText(hstring{}, 14, colors::TextBrush(), true);
  payNowPanel_.Children().Append(payNowTime_);
  payNowCharge_ = MakeText(hstring{}, 14, colors::TextBrush(), true);
  automation::AutomationProperties::SetAutomationId(payNowCharge_, L"acceptance.upgrade.pay-now-question");
  payNowPanel_.Children().Append(payNowCharge_);
  payNowButton_ = Button();
  payNowButton_.HorizontalAlignment(HorizontalAlignment::Stretch);
  if (auto style = AccentButtonStyle()) payNowButton_.Style(*style);
  automation::AutomationProperties::SetAutomationId(payNowButton_, L"acceptance.upgrade.pay-now-question.pay");
  payNowButton_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->AnswerPayNow();
  });
  payNowPanel_.Children().Append(payNowButton_);
  Button payNowWait;
  payNowWait.Content(winrt::box_value(Loc("trial_refused_wait")));
  payNowWait.HorizontalAlignment(HorizontalAlignment::Stretch);
  automation::AutomationProperties::SetAutomationId(payNowWait, L"acceptance.upgrade.pay-now-question.wait");
  payNowWait.Click([weak = weak_from_this()](auto const&, auto const&) {
    auto self = weak.lock();
    if (self && self->page_ == Page::PayNowQuestion) self->ShowPage(Page::Products);
  });
  payNowPanel_.Children().Append(payNowWait);
  content.Children().Append(payNowPanel_);

  // ---- the paid coin invoice's refund code, under the success page (and the
  // timeout page, which a paid invoice can reach while the plan is read
  // again), until the sheet closes: the server keeps the code only as a keyed
  // hash once the payment is final, so this is the last place it shows
  // (ShowPage)
  content.Children().Append(paidRefund_.Build(dialog_.DispatcherQueue()));

  // ---- invoice page (a coin's native invoice, crypto-pay §6.2) ----
  // A page of this dialog, so it sits above the surface that opened the sheet
  // and navigating there cannot drop it mid-payment; Close is the dialog's.
  invoicePanel_ = invoiceView_.Build(dialog_.DispatcherQueue(),
                                     (std::min)(kInvoiceQrSide, sheetfit::Width(root, 440)));
  invoicePanel_.Visibility(Visibility::Collapsed);
  invoiceView_.onOpenWallet = [weak = weak_from_this()] {
    if (auto self = weak.lock()) self->OpenInWallet();
  };
  invoiceView_.onRefresh = [weak = weak_from_this()] {
    if (auto self = weak.lock()) self->invoice_.Requote();
  };
  invoiceView_.onPayAnotherWay = [weak = weak_from_this()] {
    if (auto self = weak.lock()) self->PayAnotherWay();
  };
  content.Children().Append(invoicePanel_);

  // the checkout page's height is its own (CheckoutPageFit.h); ShowPage
  // switches between the two
  sheetScrollHeight_ = sheetfit::Height(root, 560);
  checkoutScrollHeight_ = checkoutfit::ScrollHeight(root.Size().Height);
  scroll_ = ScrollViewer();
  scroll_.Content(content);
  scroll_.MaxHeight(sheetScrollHeight_);
  dialog_.Content(scroll_);

  dialog_.Opened([weak = weak_from_this()](auto const&, auto const&) {
    auto self = weak.lock();
    if (!self) return;
    self->opened_ = true;
    // a refused card payment the store kept, shown as this sheet was built: a
    // screen reader hears it now that the dialog is up
    if (self->announceAtOpen_) {
      self->announceAtOpen_ = false;
      self->AnnounceCheckoutError();
    }
  });
  dialog_.Closed([weak = weak_from_this()](auto const&, auto const&) {
    // dismissed mid-checkout (Close button / Esc): drop the webview so a stale
    // payment page never lingers, and mark the sheet dead so an in-flight
    // session request cannot open a browser or a webview for it
    if (auto self = weak.lock()) {
      self->closed_ = true;
      if (self->page_ == Page::Checkout && !self->purchaseEmitted_) {
        self->EmitPurchase("cancelled");
        self->purchaseEmitted_ = true;
      }
      // A crypto invoice on screen, or a start awaited: Close only hides it
      // (CONTRACT §6.2.1). It stays saved, the Account page's "Payment in
      // progress" brings it back, and only Pay another way gives it up.
      self->cryptoStarting_ = false;
      self->invoice_.SetShowing(false);
      self->invoiceView_.Stop();
      self->paidRefund_.Stop();
      if (self->haloStoryboard_) self->haloStoryboard_.Stop();
      self->freeRefreshTicker_.Stop();
      self->TeardownWebView();
      self->LeaveTrialQuestion();
    }
  });
}

void UpgradeSheet::ApplyPrices() {
  const BalanceSnapshot snapshot = balance_.Current();
  plans_.SetPrices(snapshot.tier, snapshot.offer);
  if (auto root = offerLine_.Root()) {
    // while a coin is selected only its deadline stays (ApplyMethod)
    root.Visibility(snapshot.offer.active ? Visibility::Visible : Visibility::Collapsed);
    if (snapshot.offer.active) offerLine_.Update(snapshot.offer, snapshot.tier);
  }
  ApplyMethods();
}

void UpgradeSheet::EmitPurchase(const char* outcome, std::string const& errorClass) {
  if (!sdk_.eventsReady()) return;
  // the method's store (crypto-pay §6.1 Events): stripe for Card, else the
  // coin's. A coin buys the year (the welcome offer while active) with no
  // trial, at the invoice's quoted price once it has one, and its product is
  // the sdk's for the coin (pro_yearly_<ticker>: USDC and SOL share the solana
  // store); Card's is its plan's.
  const bool coin = cryptopay::IsCoin(purchaseMethod_);
  const bool yearly = coin || plans_.Yearly();
  const BalanceSnapshot snapshot = balance_.Current();
  double price = yearly ? (snapshot.offer.active ? snapshot.offer.firstYear
                                                 : snapshot.tier.yearly)
                        : snapshot.tier.monthly;
  if (coin && 0 < purchasePriceUsd_) price = purchasePriceUsd_;
  const std::string currency = coin ? std::string("USD") : snapshot.tier.currency;
  const std::string store = cryptopay::MethodEventStore(purchaseMethod_);
  const std::string coinProduct = cryptopay::MethodEventProduct(purchaseMethod_);
  const std::string product = coinProduct.empty() ? std::string(PlanProduct(yearly)) : coinProduct;
  const bool trial = !withoutTrial_ && cryptopay::PurchaseHasTrial(purchaseMethod_, yearly);
  const std::string out(outcome);
  // one purchase attempt (the sdk's PurchaseAttempt): its start and exactly one
  // end carry its purchase_id. A card purchase's end names its Stripe
  // subscription (the payment sheet) or checkout session, so it joins the
  // server's records; a coin's names none
  ClientEventQueue& events = sdk_.events();
  if (out == "started") {
    events.StartPurchase(store, product, PlanName(yearly), trial, price, currency);
    return;
  }
  // the end carries what the purchase charged: an invoice's quote
  events.SetPurchaseTerms(trial, price, currency);
  // a card's: the invoice its report's answer names, else the id the sheet
  // reported it by
  const std::string answeredId = balance_.CardReportStoreId(cardAttempt_);
  const std::string reportedId = paySheetActive_ ? paySheetSubscriptionId_ : checkoutSessionId_;
  const std::string storeId =
      coin ? std::string() : (answeredId.empty() ? reportedId : answeredId);
  if (out == "completed") {
    events.CompletePurchase(storeId);
  } else if (out == "cancelled") {
    events.CancelPurchase();
  } else {
    events.FailPurchase(errorClass, storeId);
  }
}

void UpgradeSheet::ShowPage(Page page) {
  // leaving the embedded checkout releases its webview; a closed WebView2
  // cannot be revived, so the next attempt builds a fresh one
  if (page != Page::Checkout) TeardownWebView();
  if (page == Page::Success && page_ != Page::Success && !purchaseEmitted_) {
    purchaseEmitted_ = true;
    EmitPurchase("completed");
  }
  page_ = page;
  // over a payment page its own button is the way on: the dialog shows no
  // Close of its own (the header's X stays), and the page has the height the
  // window gives the sheet (CheckoutPageFit.h)
  const bool paymentPage = page == Page::Checkout;
  dialog_.CloseButtonText(checkoutfit::ShowsDialogButton(paymentPage) ? Loc("close") : hstring{});
  scroll_.MaxHeight(paymentPage ? checkoutScrollHeight_ : sheetScrollHeight_);
  productsPanel_.Visibility(page == Page::Products ? Visibility::Visible
                                                   : Visibility::Collapsed);
  checkoutPanel_.Visibility(page == Page::Checkout ? Visibility::Visible
                                                   : Visibility::Collapsed);
  waitingPanel_.Visibility(page == Page::Waiting ? Visibility::Visible
                                                 : Visibility::Collapsed);
  successPanel_.Visibility(page == Page::Success ? Visibility::Visible
                                                 : Visibility::Collapsed);
  timeoutPanel_.Visibility(page == Page::TimedOut ? Visibility::Visible
                                                  : Visibility::Collapsed);
  invoicePanel_.Visibility(page == Page::Invoice ? Visibility::Visible
                                                 : Visibility::Collapsed);
  trialPanel_.Visibility(page == Page::TrialQuestion ? Visibility::Visible
                                                     : Visibility::Collapsed);
  payNowPanel_.Visibility(page == Page::PayNowQuestion ? Visibility::Visible
                                                       : Visibility::Collapsed);
  // a paid coin invoice's refund code on the page that follows it, the success
  // page (or the timeout page while the plan is read again), until the sheet
  // closes; never on a card's
  const bool afterPaidInvoice = invoicePaid_ && (page == Page::Success || page == Page::TimedOut);
  paidRefund_.Set(afterPaidInvoice ? paidRefundCode_ : std::string());
  // the invoice polls and ticks only while this page shows it, or while a
  // start this sheet asked for is awaited (and the window presents)
  invoice_.SetShowing(page == Page::Invoice || cryptoStarting_);
}

void UpgradeSheet::ShowCheckoutError(hstring const& message) {
  if (!purchaseEmitted_) {
    EmitPurchase("failed", paySheetActive_ ? "payment_sheet" : "checkout");
    purchaseEmitted_ = true;
  }
  checkingOut_ = false;
  subscribeRing_.IsActive(false);
  subscribeButton_.IsEnabled(true);
  plans_.SetEnabled(true);
  methods_.SetEnabled(true);
  skipTrialButton_.SetHeld(false);
  checkoutErrorText_.Text(message);
  checkoutErrorText_.Visibility(Visibility::Visible);
}

void UpgradeSheet::RefuseForGuest() {
  if (!purchaseEmitted_) {
    EmitPurchase("failed", std::string(kPurchaseErrorCodeGuestSignInRequired));
    purchaseEmitted_ = true;
  }
  checkingOut_ = false;
  subscribeRing_.IsActive(false);
  subscribeButton_.IsEnabled(true);
  plans_.SetEnabled(true);
  methods_.SetEnabled(true);
  skipTrialButton_.SetHeld(false);
  guestSignInRequired_ = true;
  // only one ContentDialog can show at a time: the opener starts the
  // conversion once this one is gone (MainWindow::ShowUpgradeSheet)
  dialog_.Hide();
}

// "Skip the trial and pay now" once the server refused to start the free trial (owner
// 2026-12-29): the button stays, and first says what is charged today, on a page of this
// dialog. Whether to ask is the sdk's rule, whose api keeps the refused trial whichever
// page started it. True while the question is up; its yes (AnswerPayNow) starts the
// checkout, and waiting or closing the sheet buys nothing.
bool UpgradeSheet::AskPayNow() {
  const BalanceSnapshot snapshot = balance_.Current();
  const OfferPage page = OfferPageFor(snapshot.offer, snapshot.tier);
  const std::optional<urnet::StripePayNowQuestion> question = PayNowQuestionNow();
  if (!question) return false;
  payNowAsked_ = question;
  const std::wstring today = Widen(FormatMoney(question->price_usd, page.currency));
  payNowTitle_.Text(hstring{Format("trial_refused_pay_title", today)});
  const bool timed = question->retry_time_unix_millis != 0;
  payNowTime_.Visibility(timed ? Visibility::Visible : Visibility::Collapsed);
  payNowTime_.Text(timed ? hstring{Format("trial_refused_pay_time",
                                          Widen(FormatLocalDateTime(question->retry_time_unix_millis)))}
                         : hstring{});
  payNowCharge_.Text(question->first_year
                         ? hstring{Format("trial_refused_pay_charge_offer", today,
                                          Widen(FormatMoney(question->renewal_usd, page.currency)))}
                         : hstring{Format("trial_refused_pay_charge", today)});
  payNowButton_.Content(winrt::box_value(hstring{Format("trial_refused_pay_now", today)}));
  ShowPage(Page::PayNowQuestion);
  return true;
}

std::optional<urnet::StripePayNowQuestion> UpgradeSheet::PayNowQuestionNow() {
  const BalanceSnapshot snapshot = balance_.Current();
  const OfferPage page = OfferPageFor(snapshot.offer, snapshot.tier);
  return sdk_.api().stripePayNowQuestion(page.firstCharge, page.offer ? page.renewal : page.firstCharge);
}

// The yes counts for this one start, and for the price and the offer it named: with
// others by now it is asked anew, and with nothing to ask any more (another account, or a
// trial that started since) nothing is bought. It is kept nowhere, so a start that doesn't
// happen leaves none for the next press.
void UpgradeSheet::AnswerPayNow() {
  if (closed_ || page_ != Page::PayNowQuestion) return;
  if (PayNowYesCounts(payNowAsked_, PayNowQuestionNow())) {
    ShowPage(Page::Products);
    BeginCheckout(/*skipTrial=*/true, /*payNowAgreed=*/true);
  } else if (!AskPayNow()) {
    ShowPage(Page::Products);
  }
}

void UpgradeSheet::BeginCheckout(bool skipTrial, bool payNowAgreed) {
  if (checkingOut_ || !sdk_.IsLoggedIn()) return;
  // after a refused trial, today's charge gets a yes of its own
  if (skipTrial && !payNowAgreed && AskPayNow()) return;
  checkingOut_ = true;
  hostedFallbackTried_ = false;
  purchaseEmitted_ = false;
  paySheetActive_ = false;
  paySheetSubscriptionId_.clear();
  checkoutSessionId_.clear();
  cardPaymentReported_ = false;
  // a new attempt, numbered by the store, with its own payment sheet or
  // checkout session: a late answer about an earlier one cannot end it, and
  // a refused card's Try again is this (the store drops the kept refusal)
  cardAttempt_ = balance_.BeginPurchaseAttempt(plans_.Yearly(), /*card=*/true);
  cardRefused_ = false;
  skipTrial_ = skipTrial;
  withoutTrial_ = skipTrial;
  // the card's purchase, whatever an earlier invoice of this sheet was
  purchaseMethod_ = cryptopay::kMethodCard;
  purchasePriceUsd_ = 0;
  subscribeButton_.IsEnabled(false);
  plans_.SetEnabled(false);
  methods_.SetEnabled(false);
  skipTrialButton_.SetHeld(true);
  subscribeRing_.IsActive(true);
  checkoutErrorText_.Visibility(Visibility::Collapsed);
  EmitPurchase("started");

  // The inline payment sheet first, then the ur.io/checkout bridge — both in
  // a WebView2, so the card form never leaves the sheet — when the Evergreen
  // WebView2 runtime is present; otherwise the hosted session in the system
  // browser. The runtime is an OPTIONAL dependency: every miss falls back,
  // never to an error. The desktop card form test's hosted_checkout arm
  // opens the hosted session first (CardFormFirstFor); its purchase events
  // carry the arm, which the server stamps.
  if (CardFormFirstFor(balance_.Current().cardFormVariant, WebView2RuntimeAvailable()) ==
      CardFormFirst::PaySheet) {
    RequestPaymentSheet();
    return;
  }
  RequestSession(/*embedded=*/false);
}

void UpgradeSheet::RequestPaymentSheet() {
  urnet::StripePaymentSheetArgs args;
  args.plan = PlanName(plans_.Yearly());
  if (skipTrial_) args.skip_trial = true;
  auto queue = dialog_.DispatcherQueue();
  auto weak = weak_from_this();
  sdk_.api().stripePaymentSheet(
      args, [queue, weak, plan = args.plan, trial = plans_.Yearly() && !skipTrial_](
                std::optional<urnet::StripePaymentSheetResult> result, std::optional<std::string> err) {
        // the intent to confirm: the SetupIntent for the yearly plan's trial (it
        // defers the charge), the PaymentIntent for a plan charged now
        std::string clientSecret;
        std::string publishableKey;
        // the pay page for that intent, saying the first charge and (a
        // trial) its date in the app's language; "" when there is nothing to
        // confirm
        std::string payUrl;
        // what the finished payment is reported by (ReportCardPayment)
        std::string subscriptionId;
        const PurchaseRefusal refusal =
            result && result->error ? PurchaseRefusalFor(result->error->code.value_or(std::string()))
                                    : PurchaseRefusal::PaymentError;
        // a refusal of the card itself ends the attempt here, in this app's
        // words, instead of falling through to the checkout (PaymentRefusal.h)
        const std::string refusalCode =
            result && result->error ? result->error->code.value_or(std::string()) : std::string();
        const std::optional<PaymentRefusalText> endsAttempt =
            PaymentRefusalEndsAttempt(refusalCode)
                ? std::optional<PaymentRefusalText>(
                      PaymentRefusalTextFor(*result->error, kPaymentNotChargedKey))
                : std::nullopt;
        const std::optional<hstring> startLimit =
            result && result->error
                ? StartLimitLine(urnet::stripePaymentSheetRefusedStart(result->error, trial))
                : std::nullopt;
        if (!err && result && !result->error) {
          if (result->setup_intent_client_secret && !result->setup_intent_client_secret->empty()) {
            clientSecret = *result->setup_intent_client_secret;
          } else if (result->payment_intent_client_secret &&
                     !result->payment_intent_client_secret->empty()) {
            clientSecret = *result->payment_intent_client_secret;
          }
          if (result->publishable_key) publishableKey = *result->publishable_key;
          if (result->subscription_id) subscriptionId = *result->subscription_id;
          payUrl = urnet::buildPaySheetUrl(result, plan, PrimaryLanguage());
        }
        if (err) LogWarn("upgrade: payment sheet failed: {}", *err);
        queue.TryEnqueue([weak, clientSecret, publishableKey, payUrl, subscriptionId, refusal,
                          refusalCode, endsAttempt, startLimit] {
          auto self = weak.lock();
          if (!self || self->closed_) return;
          if (refusal == PurchaseRefusal::AddSignIn) {
            self->RefuseForGuest();
            return;
          }
          if (endsAttempt) {
            self->RefuseCardAtStage(refusalCode, *endsAttempt);
            return;
          }
          if (startLimit) {
            // every later stage would be refused as well
            self->ShowCheckoutError(*startLimit);
            return;
          }
          if (clientSecret.empty() || publishableKey.empty() || payUrl.empty()) {
            // nothing rendered yet: the embedded checkout session saves the purchase
            self->RequestSession(/*embedded=*/true);
            return;
          }
          self->paySheetSubscriptionId_ = subscriptionId;
          self->OpenPaySheet(payUrl);
        });
      });
}

winrt::fire_and_forget UpgradeSheet::OpenPaySheet(std::string url) {
  namespace wv2 = winrt::Microsoft::Web::WebView2::Core;
  auto weak = weak_from_this();
  auto queue = dialog_.DispatcherQueue();

  checkingOut_ = false;
  subscribeRing_.IsActive(false);
  subscribeButton_.IsEnabled(true);
  plans_.SetEnabled(true);
  methods_.SetEnabled(true);
  skipTrialButton_.SetHeld(false);

  TeardownWebView();
  const uint32_t generation = ++webviewGeneration_;
  checkoutPageLoaded_ = false;
  paySheetActive_ = true;
  webview_ = winrt::Microsoft::UI::Xaml::Controls::WebView2();
  webview_.DefaultBackgroundColor(colors::kBackground);

  webview_.NavigationStarting([weak, queue](auto const& sender, auto const& args) {
    // the pay page handing control back (urnetwork://pay/done) — never a real
    // navigation, and only from the pay page's own document
    const std::string handBack = RoutePayNavigation(sender, args);
    if (handBack.empty()) return;
    queue.TryEnqueue([weak, handBack] {
      if (auto self = weak.lock()) self->HandleCheckoutCallback(handBack);
    });
  });
  webview_.NavigationCompleted([weak, queue, generation](auto const&, auto const& args) {
    const bool ok = args.IsSuccess();
    queue.TryEnqueue([weak, generation, ok] {
      auto self = weak.lock();
      if (!self || generation != self->webviewGeneration_) return;
      if (ok) {
        self->checkoutPageLoaded_ = true;
        self->checkoutRing_.IsActive(false);
      } else if (!self->checkoutPageLoaded_) {
        // the pay page never rendered: nothing was shown, so nothing was
        // paid — the embedded checkout page can still save the purchase
        self->FallBackToHosted();
      }
    });
  });
  webview_.CoreProcessFailed([weak, queue, generation](auto const&, auto const&) {
    queue.TryEnqueue([weak, generation] {
      auto self = weak.lock();
      if (!self || generation != self->webviewGeneration_) return;
      if (self->page_ != Page::Checkout) return;
      if (self->checkoutPageLoaded_) {
        // died after the form rendered: the card may have been charged —
        // confirm with the server rather than inviting a second purchase
        self->waitingBodyText_.Text(Loc("checkout_interrupted_confirming"));
        self->ReportCardPayment(/*paySheet=*/true);
        self->balance_.StartConfirmationPolling(/*card=*/true);
        self->ShowPage(Page::Waiting);
        return;
      }
      self->FallBackToHosted();
    });
  });
  webview_.WebMessageReceived([weak, queue](auto const&, auto const& args) {
    // only the pay page's own top document speaks for the payment
    // (CoreWebView2Frame messages never arrive here; Source names the sender)
    std::string source;
    try {
      source = urnw::Narrow(std::wstring_view{args.Source()});
    } catch (...) {
      return;
    }
    if (!urnet::isPayWebViewMessageSource(source)) return;
    std::string json;
    try {
      json = urnw::Narrow(std::wstring{args.TryGetWebMessageAsString()});
    } catch (...) {
      try {
        json = urnw::Narrow(std::wstring{args.WebMessageAsJson()});
      } catch (...) {
        return;
      }
    }
    queue.TryEnqueue([weak, json] {
      if (auto self = weak.lock()) self->HandlePayMessage(json);
    });
  });

  webviewSlot_.Children().InsertAt(0, webview_);
  checkoutRing_.IsActive(true);
  ShowPage(Page::Checkout);

  try {
    const std::wstring dataDir = (StorageRoot(/*isService=*/false) / "webview2").wstring();
    auto environment = co_await wv2::CoreWebView2Environment::CreateWithOptionsAsync(
        hstring{}, hstring{dataDir}, wv2::CoreWebView2EnvironmentOptions());
    auto self = weak.lock();
    if (!self || generation != self->webviewGeneration_ || !self->webview_) co_return;
    co_await self->webview_.EnsureCoreWebView2Async(environment);
    if (generation != self->webviewGeneration_ || !self->webview_) co_return;
    auto core = self->webview_.CoreWebView2();
    // a 3D Secure window of Stripe's stays in the app; links go to the system browser
    core.NewWindowRequested([](auto const&, auto const& args) { RouteNewWindow(args); });
    // the page's posted {type:"ur-pay"} message reaches WebMessageReceived
    // through window.chrome.webview, from the top document alone
    core.Navigate(H(url));
  } catch (...) {
    auto self = weak.lock();
    if (!self || generation != self->webviewGeneration_) co_return;
    self->FallBackToHosted();
  }
}

void UpgradeSheet::HandlePayMessage(std::string const& json) {
  if (page_ != Page::Checkout || !paySheetActive_) return;
  nlohmann::json message = nlohmann::json::parse(json, nullptr, false);
  // a string-typed web message arrives json-encoded twice
  if (message.is_string()) message = nlohmann::json::parse(message.get<std::string>(), nullptr, false);
  if (!message.is_object() || message.value("type", std::string()) != "ur-pay") return;
  const std::string status = message.value("status", std::string());
  if (status == "succeeded" || status == "complete" || status == "processing" || status == "ok") {
    HandleCheckoutCallback(std::string(kPayReturn));
    return;
  }
  if (status == "cancelled" || status == "canceled") {
    EmitPurchase("cancelled");
    purchaseEmitted_ = true;
    ShowPage(Page::Products);
    return;
  }
  const std::string detail = message.value("message", std::string());
  HandleCheckoutCallback("urnetwork://pay/error?errorMessage=" + PercentEncode(detail));
}

void UpgradeSheet::RequestSession(bool embedded) {
  if (!sdk_.IsLoggedIn()) {
    ShowCheckoutError(Loc(kPaymentNotChargedKey));
    return;
  }
  urnet::StripeCreateCheckoutSessionArgs args;
  args.item_id = plans_.Yearly() ? "pro_yearly" : "pro_monthly";
  if (skipTrial_) args.skip_trial = true;
  const CheckoutSessionMode mode = CheckoutSessionModeFor(embedded);
  args.ui_mode = mode.uiMode;
  if (!mode.redirectOnCompletion.empty()) {
    args.redirect_on_completion = mode.redirectOnCompletion;
  }

  auto queue = dialog_.DispatcherQueue();
  auto weak = weak_from_this();
  sdk_.api().createStripeCheckoutSession(
      args, [queue, weak, embedded, trial = plans_.Yearly() && !skipTrial_](
                std::optional<urnet::StripeCreateCheckoutSessionResult> result,
                std::optional<std::string> err) {
        // the api callback runs on an sdk thread; decide on the ui thread
        const bool refused = result && result->error;
        // the server's refusal in this app's words (PaymentRefusal.h)
        const PaymentRefusalText refusalText =
            refused ? PaymentRefusalTextFor(*result->error, kPaymentNotChargedKey)
                    : PaymentRefusalText{};
        const PurchaseRefusal refusal =
            refused ? PurchaseRefusalFor(result->error->code.value_or(std::string()))
                    : PurchaseRefusal::PaymentError;
        const std::string refusalCode =
            refused ? result->error->code.value_or(std::string()) : std::string();
        const std::optional<hstring> startLimit =
            refused ? StartLimitLine(urnet::stripeCheckoutRefusedStart(result->error, trial)) : std::nullopt;
        const std::string url =
            result && result->checkout_url ? *result->checkout_url : std::string();
        const std::string clientSecret =
            result && result->client_secret ? *result->client_secret : std::string();
        // what the finished payment is reported by (ReportCardPayment)
        const std::string sessionId =
            result && result->session_id ? *result->session_id : std::string();
        // a failure with no answer from the server, by the sdk's kind, read
        // here as the callback runs; its text is the log's, never the
        // screen's (CallFailureWords.h, owner decision 5)
        const bool callFailed = err.has_value();
        if (err) LogWarn("upgrade: the checkout session call failed: {}", *err);
        const callwords::Words callFailure =
            callwords::WordsFor(callwords::AnswerOf(result, err, apierror::FailureOf(err)));
        queue.TryEnqueue([weak, embedded, refused, refusalText, refusalCode, url, clientSecret,
                          sessionId, callFailed, callFailure, refusal, startLimit] {
          auto self = weak.lock();
          if (!self || self->closed_) return;
          if (refusal == PurchaseRefusal::AddSignIn) {
            // a guest network: no other session can sell it a plan either
            self->RefuseForGuest();
            return;
          }
          if (refused && PaymentRefusalEndsAttempt(refusalCode)) {
            // a refusal of the card itself ends the attempt here: an embedded
            // session's does not fall through to the hosted one
            self->RefuseCardAtStage(refusalCode, refusalText);
            return;
          }
          if (startLimit) {
            self->ShowCheckoutError(*startLimit);
            return;
          }
          // the session this attempt goes on with; a fallback's replaces it
          self->checkoutSessionId_ = sessionId;
          if (embedded) {
            // Any other embedded failure — transport, server error, or a
            // session without a client_secret — retries once as hosted:
            // nothing has been shown yet, so no payment can be lost by
            // switching. The hosted retry is a SEPARATE session (never
            // created up front); the embedded one just expires server-side.
            if (!refused && !callFailed && !clientSecret.empty()) {
              self->OpenEmbedded(clientSecret);
            } else {
              self->RequestSession(/*embedded=*/false);
            }
            return;
          }
          if (refused) {
            self->ShowCheckoutError(hstring{
                PaymentRefusalMessage(Localized(refusalText.key), Widen(refusalText.detail))});
            return;
          }
          if (url.empty()) {
            // busy, sign in again, or that nothing was charged: opening another
            // session later is safe, since nothing is charged until the
            // person pays
            self->ShowCheckoutError(Loc(callwords::KeyOr(callFailure, kCheckoutStartUnknownKey)));
            return;
          }
          // hand the session to the browser; Waiting only shows once the
          // launch is OBSERVED to succeed (the ring keeps spinning meanwhile)
          self->LaunchHosted(url);
        });
      });
}

winrt::fire_and_forget UpgradeSheet::LaunchHosted(std::string url) {
  auto weak = weak_from_this();
  // Await the launcher's verdict instead of fire-and-forget: advancing to the
  // waiting page with no browser open would leave the user staring at a
  // spinner for a payment page that never existed.
  bool launched = false;
  try {
    launched = co_await winrt::Windows::System::Launcher::LaunchUriAsync(Uri(H(url)));
  } catch (...) {
    launched = false;
  }
  auto self = weak.lock();
  if (!self || self->closed_) co_return;
  if (!launched) {
    // actionable failure: the checkout url itself, selectable so the user can
    // copy it into any browser by hand (the error text allows selection)
    self->ShowCheckoutError(
        hstring{Localized("checkout_browser_launch_failed") + L"\n" + Widen(url)});
    co_return;
  }
  self->checkingOut_ = false;
  self->subscribeRing_.IsActive(false);
  self->subscribeButton_.IsEnabled(true);
  self->plans_.SetEnabled(true);
  self->methods_.SetEnabled(true);
  self->skipTrialButton_.SetHeld(false);
  // bridge the webhook gap: report the session now (the sdk asks again while
  // the browser payment is pending) and poll until the server confirms Pro
  self->waitingBodyText_.Text(Loc("checkout_opened_in_browser"));
  self->ReportCardPayment(/*paySheet=*/false);
  self->balance_.StartConfirmationPolling(/*card=*/true);
  self->ShowPage(Page::Waiting);
}

winrt::fire_and_forget UpgradeSheet::OpenEmbedded(std::string clientSecret) {
  namespace wv2 = winrt::Microsoft::Web::WebView2::Core;
  auto weak = weak_from_this();
  auto queue = dialog_.DispatcherQueue();

  // the join affordance resets now: if the user X-closes the checkout, the
  // products page comes back ready for another try
  checkingOut_ = false;
  subscribeRing_.IsActive(false);
  subscribeButton_.IsEnabled(true);
  plans_.SetEnabled(true);
  methods_.SetEnabled(true);
  skipTrialButton_.SetHeld(false);

  // fresh control per attempt (a closed WebView2 cannot be revived); the old
  // one, if any, is torn down first
  TeardownWebView();
  const uint32_t generation = ++webviewGeneration_;
  checkoutPageLoaded_ = false;
  paySheetActive_ = false;
  webview_ = winrt::Microsoft::UI::Xaml::Controls::WebView2();
  // brand surface while the (dark) page loads — never a white flash
  webview_.DefaultBackgroundColor(colors::kBackground);

  webview_.NavigationStarting([weak, queue](auto const& sender, auto const& args) {
    // the checkout page handing control back — never a real navigation, and
    // only from the checkout page's own document
    const std::string handBack = RoutePayNavigation(sender, args);
    if (handBack.empty()) return;
    // deferred: handling flips pages and tears this webview down, which must
    // not happen from inside its own event
    queue.TryEnqueue([weak, handBack] {
      if (auto self = weak.lock()) self->HandleCheckoutCallback(handBack);
    });
  });
  webview_.NavigationCompleted([weak, queue, generation](auto const&, auto const& args) {
    const bool ok = args.IsSuccess();
    queue.TryEnqueue([weak, generation, ok] {
      auto self = weak.lock();
      if (!self || generation != self->webviewGeneration_) return;
      if (ok) {
        self->checkoutPageLoaded_ = true;
        self->checkoutRing_.IsActive(false);
      } else if (!self->checkoutPageLoaded_) {
        // the page never rendered (offline, dns, tls): nothing was shown, so
        // nothing was paid — the hosted flow can still save the purchase
        self->FallBackToHosted();
      }
    });
  });
  webview_.CoreProcessFailed([weak, queue, generation](auto const&, auto const&) {
    queue.TryEnqueue([weak, generation] {
      auto self = weak.lock();
      if (!self || generation != self->webviewGeneration_) return;
      if (self->page_ != Page::Checkout) return;
      if (self->checkoutPageLoaded_) {
        // The browser process died AFTER the checkout form rendered: the card
        // may already have been charged, with only the redirect lost. Never
        // show a bare "went wrong, retry" here — that invites a second
        // purchase for a payment that likely landed. Treat it like a
        // completed-checkout handoff: poll the server for the webhook, with
        // copy saying the plan updates automatically if the payment went
        // through. (ShowPage(Waiting) also tears the dead webview down.)
        self->waitingBodyText_.Text(Loc("checkout_interrupted_confirming"));
        self->ReportCardPayment(/*paySheet=*/false);
        self->balance_.StartConfirmationPolling(/*card=*/true);
        self->ShowPage(Page::Waiting);
        return;
      }
      // died before the page ever rendered: nothing was shown, so nothing was
      // paid — the hosted flow can still save the purchase (the same rescue
      // NavigationCompleted-failure takes)
      self->FallBackToHosted();
    });
  });

  // under the loading ring (appended in Build, so it stays on top)
  webviewSlot_.Children().InsertAt(0, webview_);
  checkoutRing_.IsActive(true);
  ShowPage(Page::Checkout);

  // the session is "never" (CheckoutSessionModeFor(true)): the bridge hands
  // back from Stripe's onComplete
  const std::string url = urnet::buildInlineCheckoutBridgeUrl(clientSecret);
  try {
    // Explicit user data folder: WebView2's default is next to the exe, which
    // an install under Program Files cannot write. StorageRoot is the app's
    // own per-user dir (%LOCALAPPDATA%\URnetwork\app).
    const std::wstring dataDir = (StorageRoot(/*isService=*/false) / "webview2").wstring();
    auto environment = co_await wv2::CoreWebView2Environment::CreateWithOptionsAsync(
        hstring{}, hstring{dataDir}, wv2::CoreWebView2EnvironmentOptions());
    auto self = weak.lock();
    if (!self || generation != self->webviewGeneration_ || !self->webview_) co_return;
    co_await self->webview_.EnsureCoreWebView2Async(environment);
    // C++/WinRT resumes on the awaiting (UI) apartment; `self` kept the sheet
    // alive across the await, the generation says whether it still wants us
    if (generation != self->webviewGeneration_ || !self->webview_) co_return;
    auto core = self->webview_.CoreWebView2();
    // a 3D Secure window of Stripe's stays in the app; links go to the system browser
    core.NewWindowRequested([](auto const&, auto const& args) { RouteNewWindow(args); });
    core.Navigate(H(url));
  } catch (...) {
    // WebView2 init failed even though the runtime probe passed (disk, group
    // policy, a mid-flight runtime uninstall): the hosted flow saves the sale
    auto self = weak.lock();
    if (!self || generation != self->webviewGeneration_) co_return;
    self->FallBackToHosted();
  }
}

void UpgradeSheet::HandleCheckoutCallback(std::string const& uri) {
  // the checkout bridge's hand-back is the SDK's envelope; the pay page's
  // (urnetwork://pay/done, urnetwork://pay/error?errorMessage=) is this sheet's
  const bool checkoutRedirect = urnet::isCheckoutRedirect(uri);
  bool complete = false;
  std::string sessionId;
  std::string errorCode;
  std::string errorMessage;
  if (checkoutRedirect) {
    try {
      if (auto redirect = urnet::parseCheckoutRedirect(uri)) {
        complete = redirect->Complete;
        sessionId = redirect->SessionId;
        errorCode = redirect->ErrorCode;
        errorMessage = redirect->ErrorMessage;
      }
    } catch (...) {
      // a malformed hand-back: an error with no message of its own
    }
  } else {
    complete = uri.rfind(kPayReturn, 0) == 0;
    const auto params = ParseUrlQuery(uri);
    if (const auto message = params.find("errorMessage"); message != params.end()) {
      errorMessage = message->second;
    }
  }
  if (complete) {
    // A refused attempt is over (RefuseCard): a late hand-back of it (the pay
    // page both posts and navigates) waits for nothing. Try again is a new
    // attempt, and clears the refusal before its page can hand anything back.
    if (cardRefused_) return;
    // Paid inside the webview. A client saying "I paid" is not evidence, so
    // the report hands the server the payment's id to read back from Stripe
    // (the session the bridge names, else the one it was opened with), and
    // the same confirmation poll as hosted checkout shows the result.
    if (!sessionId.empty()) checkoutSessionId_ = sessionId;
    ReportCardPayment(/*paySheet=*/!checkoutRedirect);
    waitingBodyText_.Text(Loc("processing_payment"));
    balance_.StartConfirmationPolling(/*card=*/true);
    ShowPage(Page::Waiting);
    return;
  }
  if (page_ != Page::Checkout) return;  // stale error after close
  if (!purchaseEmitted_) {
    // before the page flips: leaving Checkout tears the web view down and
    // forgets which page (pay sheet or checkout) failed
    EmitPurchase("failed", paySheetActive_ ? "payment_sheet" : "checkout");
    purchaseEmitted_ = true;
  }
  ShowPage(Page::Products);
  // the page's code in this app's words when it knows it, else whether money
  // moved, with the page's text under it
  const CheckoutFailureText failure =
      CheckoutFailureTextFor(errorCode, errorMessage, /*payPage=*/!checkoutRedirect);
  ShowCheckoutError(
      hstring{PaymentRefusalMessage(Localized(failure.key), Widen(failure.pageText))});
}

void UpgradeSheet::FallBackToHosted() {
  // The web view leg failed BEFORE Stripe's form rendered, so nothing can
  // have been paid — the next path still saves the purchase: the pay page
  // falls back to the embedded checkout page, that to a fresh hosted session
  // in the browser. Once per Join press: a further failure surfaces as an
  // inline error on the products page instead of looping.
  if (page_ != Page::Checkout) return;
  const bool fromPaySheet = paySheetActive_;
  ShowPage(Page::Products);
  if (!fromPaySheet && hostedFallbackTried_) {
    ShowCheckoutError(Loc(kPaymentNotChargedKey));
    return;
  }
  if (!fromPaySheet) hostedFallbackTried_ = true;
  checkingOut_ = true;
  subscribeButton_.IsEnabled(false);
  subscribeRing_.IsActive(true);
  checkoutErrorText_.Visibility(Visibility::Collapsed);
  RequestSession(/*embedded=*/fromPaySheet);
}

void UpgradeSheet::ReportCardPayment(bool paySheet) {
  // once: the pay page can both post its result and navigate to the return url
  if (cardPaymentReported_ || !sdk_.IsLoggedIn()) return;
  // exactly one id; a server that answered none leaves the webhook to credit it
  const std::string& id = paySheet ? paySheetSubscriptionId_ : checkoutSessionId_;
  if (id.empty()) return;
  cardPaymentReported_ = true;
  // The store reports it, not this sheet: the buyer can close the sheet while
  // the report is still asking (about 21 minutes for a pending hosted
  // checkout), and a refusal must outlive it. A credit reads the balance at
  // once; a refusal comes back through OnBalance (RefuseCard), or shows the
  // next time Get Pro opens.
  balance_.ReportCardPayment(cardAttempt_, paySheet ? id : std::string(),
                             paySheet ? std::string() : id);
}

void UpgradeSheet::RefuseCardAtStage(std::string const& code, PaymentRefusalText const& text) {
  // kept like the report's refusal, so it outlives this sheet, and shown now
  balance_.KeepCardRefusal(cardAttempt_, code, text);
  const std::optional<CardRefusal> kept = balance_.CurrentPoll().cardRefusal;
  if (kept && kept->attempt == cardAttempt_) {
    ApplyCardRefusal(kept);
    return;
  }
  // not kept (a Pro account): the attempt still ends here, on an error line
  ShowCheckoutError(hstring{PaymentRefusalMessage(Localized(text.key), Widen(text.detail))});
}

void UpgradeSheet::ApplyCardRefusal(std::optional<CardRefusal> const& refusal) {
  // every balance push carries the kept refusal again: once per refusal
  if (!refusal || refusal->attempt == refusalAttemptShown_) return;
  RefuseCard(*refusal);
}

void UpgradeSheet::RefuseCard(CardRefusal const& refusal) {
  // this sheet has dealt with this refusal, whatever it shows of it
  refusalAttemptShown_ = refusal.attempt;
  // Only an attempt still on its way ends here: the products page (a
  // creation stage's refusal, or a sheet opening on a refusal the store
  // kept), or the wait for a finished payment, from Waiting or from TimedOut
  // (a hosted checkout's report retries for about 21 minutes, well past the
  // 2-minute confirmation). Pro already won (Success), and another purchase on
  // screen (a checkout form, a coin's invoice) is left alone. The store ended
  // the attempt's confirmation when it kept the refusal.
  if (closed_ || (page_ != Page::Products && page_ != Page::Waiting && page_ != Page::TimedOut)) {
    return;
  }
  ShowPage(Page::Products);
  // the refused attempt's plan, with the card: Try again repeats it, and the
  // purchase event names it (neither Select fires onSelect, which would drop
  // the refusal)
  plans_.Select(refusal.yearly);
  wantedMethod_ = cryptopay::kMethodCard;
  methods_.Select(cryptopay::kMethodCard);
  // its purchase.failed, once, by whichever sheet shows it first: the
  // attempt's own, or the next Get Pro after it closed
  if (!refusal.eventSent) {
    EmitPurchase("failed", refusal.code.empty() ? std::string("refused") : refusal.code);
    balance_.MarkCardRefusalEventSent(refusal.attempt);
  }
  purchaseEmitted_ = true;
  // the button opens a new payment form for the same plan: a new payment
  // sheet or checkout session (BeginCheckout), reported by its own id. The
  // refused attempt's ids and its report are spent.
  cardRefused_ = true;
  paySheetSubscriptionId_.clear();
  checkoutSessionId_.clear();
  cardPaymentReported_ = false;
  ShowCheckoutError(
      hstring{PaymentRefusalMessage(Localized(refusal.text.key), Widen(refusal.text.detail))});
  // the products as they are now, and the button's Try again (CtaLabel)
  ApplyPrices();
  subscribeButton_.Content(winrt::box_value(CtaLabel()));
  // a free trial that didn't start asks whether to subscribe now, in place of
  // the products with their line
  if (AskTrialQuestion(refusal.attempt)) return;
  // the line arrives long after the click, or with a sheet opening: a screen
  // reader hears it now, or once the dialog is up (Opened)
  if (opened_) {
    AnnounceCheckoutError();
  } else {
    announceAtOpen_ = true;
  }
}

void UpgradeSheet::AnnounceCheckoutError() {
  // a live region (Build); WinUI announces one only when its peer says so
  namespace peers = winrt::Microsoft::UI::Xaml::Automation::Peers;
  if (auto peer = peers::FrameworkElementAutomationPeer::FromElement(checkoutErrorText_)) {
    peer.RaiseAutomationEvent(peers::AutomationEvents::LiveRegionChanged);
  }
}

bool UpgradeSheet::AskTrialQuestion(uint64_t attempt) {
  const std::optional<urnet::VerifyStorePurchaseResult> report = balance_.CardRefusalReport(attempt);
  if (!report || !sdk_.apiReady() || !sdk_.IsLoggedIn()) return false;
  EndTrialQuestion();
  auto queue = dialog_.DispatcherQueue();
  trialQuestion_.emplace(urnet::newTrialQuestionViewController(sdk_.api()));
  trialQuestionSub_.emplace(trialQuestion_->addTrialQuestionListener([queue, weak = weak_from_this()] {
    // any thread, the one of the call that changed it included: only marshal
    queue.TryEnqueue([weak] {
      auto self = weak.lock();
      if (!self || !self->trialQuestion_) return;
      try {
        self->ApplyTrialQuestion(substate::TrialQuestionFromSdk(self->trialQuestion_->getState()));
      } catch (std::exception const& e) {
        LogWarn("trial question: the state did not read: {}", e.what());
      }
    });
  }));
  // the sdk's rule: false for a report without a question it can ask
  if (!trialQuestion_->open(report)) {
    EndTrialQuestion();
    return false;
  }
  trialSubscriptionId_ = report->trial_question ? report->trial_question->subscription_id : std::string();
  ApplyTrialQuestion(substate::TrialQuestionFromSdk(trialQuestion_->getState()));
  return true;
}

void UpgradeSheet::ApplyTrialQuestion(trialquestion::TrialQuestionView view) {
  if (closed_ || !trialQuestion_) return;
  const bool confirm = trialquestion::OpensConfirmation(trialView_, view);
  if (view.phase != trialView_.phase) LogInfo("trial question: {}", view.phase);
  if (!trialquestion::Answering(view)) {
    trialStillWorking_.Stop();
  } else if (!trialquestion::Answering(trialView_)) {
    answeringSince_ = std::chrono::steady_clock::now();
    trialStillWorking_.Start();
  }
  trialView_ = std::move(view);
  switch (trialquestion::EndFor(trialView_)) {
    case trialquestion::End::Subscribed:
      // paid: a purchase of its own, without free days, confirmed as a finished
      // checkout's (its credit is the server's answer already)
      EndTrialQuestion();
      cardAttempt_ = balance_.BeginPaidAttempt(plans_.Yearly(), trialSubscriptionId_);
      cardRefused_ = false;
      withoutTrial_ = true;
      purchaseEmitted_ = false;
      EmitPurchase("started");
      checkoutErrorText_.Visibility(Visibility::Collapsed);
      waitingBodyText_.Text(Loc("processing_payment"));
      balance_.StartConfirmationPolling(/*card=*/true);
      ShowPage(Page::Waiting);
      balance_.Refresh();
      return;
    case trialquestion::End::OtherPlan:
      // another plan pays for the account by now, and nothing was charged
      EndTrialQuestion();
      cardRefused_ = false;
      balance_.ClearCardRefusal();
      ShowPage(Page::Products);
      ShowCheckoutError(Loc("site_payment_error_already_subscribed"));
      subscribeButton_.Content(winrt::box_value(CtaLabel()));
      AnnounceCheckoutError();
      balance_.Refresh();
      return;
    case trialquestion::End::Checkout: {
      // the way to pay is chosen anew: the yearly plan by card, with its trial
      // or, after a payment that couldn't be charged, at once (neither Select
      // fires onSelect)
      const bool skipTrial = trialView_.skipTrial;
      EndTrialQuestion();
      ShowPage(Page::Products);
      plans_.Select(true);
      wantedMethod_ = cryptopay::kMethodCard;
      methods_.Select(cryptopay::kMethodCard);
      ApplyMethod(cryptopay::kMethodCard);
      BeginCheckout(skipTrial);
      return;
    }
    case trialquestion::End::Stay:
      break;
  }
  ShowPage(Page::TrialQuestion);
  RenderTrialQuestion();
  // answered: the next Get Pro opens on its products
  if (!trialquestion::Open(trialView_)) balance_.ClearCardRefusal();
  // the bank's page, once; the button opens it again
  if (confirm) OpenTrialConfirmation();
}

void UpgradeSheet::RenderTrialQuestion() {
  // a line with its amounts, each as the plan card's trial line writes a price
  auto line = [](trialquestion::Terms const& terms) {
    std::vector<std::wstring> prices;
    for (trialquestion::Amount const& amount : terms.amounts) {
      prices.push_back(substate::TrialPriceText(substate::TrialStatusView{
          .hasPrice = true, .priceAmountMicros = amount.amountMicros, .priceCurrency = amount.currency}));
    }
    prices.resize(2);
    try {
      return hstring{Format(terms.key, prices[0], prices[1])};
    } catch (...) {
      // a translation whose placeholders do not parse
      return Loc(terms.key);
    }
  };
  auto set = [](TextBlock const& block, hstring const& text) {
    block.Text(text);
    block.Visibility(text.empty() ? Visibility::Collapsed : Visibility::Visible);
  };
  const std::string titleKey = trialquestion::TitleKeyFor(trialView_);
  set(trialTitle_, titleKey.empty() ? hstring{} : Loc(titleKey));
  set(trialText_, Loc(trialquestion::TextKeyFor(trialView_)));
  const std::optional<trialquestion::Terms> terms = trialquestion::TermsFor(trialView_);
  set(trialTerms_, terms ? line(*terms) : hstring{});

  const bool answering = trialquestion::Answering(trialView_);
  trialRing_.IsActive(answering);
  trialRing_.Visibility(answering ? Visibility::Visible : Visibility::Collapsed);

  // the amount in the button is what it charges
  const bool pays = trialquestion::CommandFor(trialView_) != trialquestion::Command::None;
  if (pays) trialPayButton_.Content(winrt::box_value(line(trialquestion::Terms{planchange::kPayKey, {*trialView_.amountDue}})));
  const bool enabled = trialquestion::ButtonsEnabled(trialView_);
  trialPayButton_.IsEnabled(enabled);
  trialPayButton_.Visibility(pays ? Visibility::Visible : Visibility::Collapsed);
  const std::string otherWay = trialquestion::OtherWayKeyFor(trialView_);
  if (!otherWay.empty()) trialOtherWayButton_.Content(winrt::box_value(Loc(otherWay)));
  trialOtherWayButton_.Visibility(otherWay.empty() ? Visibility::Collapsed : Visibility::Visible);
  trialNotNowButton_.IsEnabled(enabled);
  trialNotNowButton_.Visibility(trialquestion::Open(trialView_) ? Visibility::Visible : Visibility::Collapsed);
  // Not now is the way out of the question; the dialog's Close comes after it
  dialog_.CloseButtonText(trialquestion::ShowsClose(trialView_) ? Loc("close") : hstring{});
}

void UpgradeSheet::RunTrialCommand() {
  if (!trialQuestion_ || !trialquestion::ButtonsEnabled(trialView_)) return;
  switch (trialquestion::CommandFor(trialView_)) {
    case trialquestion::Command::Subscribe:
      trialQuestion_->subscribe();
      return;
    case trialquestion::Command::Confirm:
      OpenTrialConfirmation();
      return;
    case trialquestion::Command::None:
      return;
  }
}

winrt::fire_and_forget UpgradeSheet::OpenTrialConfirmation() {
  const std::string url = trialView_.confirmUrl;
  if (url.empty()) co_return;
  bool launched = false;
  try {
    launched = co_await winrt::Windows::System::Launcher::LaunchUriAsync(Uri(winrt::to_hstring(url)));
  } catch (...) {
    launched = false;
  }
  // the button opens it again
  if (!launched) LogWarn("trial question: the bank's page did not open");
}

void UpgradeSheet::EndTrialQuestion() {
  // the listener goes first; then the controller drops an answer in flight
  trialQuestionSub_.reset();
  if (trialQuestion_) {
    try {
      trialQuestion_->close();
    } catch (std::exception const& e) {
      LogWarn("trial question: the controller did not close: {}", e.what());
    }
  }
  trialQuestion_.reset();
}

void UpgradeSheet::LeaveTrialQuestion() {
  if (!trialQuestion_) return;
  if (trialquestion::ClosingSaysNo(trialView_)) trialQuestion_->notNow();
  trialStillWorking_.Stop();
  EndTrialQuestion();
  // asked once: the next Get Pro opens on its products, with whatever plan the
  // answer on its way brings
  balance_.ClearCardRefusal();
  balance_.Refresh();
}

void UpgradeSheet::TeardownWebView() {
  // invalidate every async continuation of the current attempt first: init,
  // navigation results, and the load-failure fallback all check the generation
  ++webviewGeneration_;
  checkoutPageLoaded_ = false;
  paySheetActive_ = false;
  checkoutRing_.IsActive(false);
  if (!webview_) return;
  auto view = webview_;
  webview_ = nullptr;
  // Deferred: teardown is reachable from inside the webview's own event
  // handlers (a canceled urnetwork:// navigation flips the page), and closing
  // the control during its own event emission is the same reentrancy the
  // linux sheet defers around.
  auto slot = webviewSlot_;
  dialog_.DispatcherQueue().TryEnqueue([slot, view] {
    uint32_t index = 0;
    if (slot.Children().IndexOf(view, index)) slot.Children().RemoveAt(index);
    try {
      view.Close();
    } catch (...) {
    }
  });
}

void UpgradeSheet::OnBalance(BalanceSnapshot const& snapshot, BalancePollState const& poll) {
  // a card payment refusal the store kept (never with Pro): from waiting,
  // timed out or the products, back to the products with Try again
  ApplyCardRefusal(poll.cardRefusal);
  if (page_ == Page::Products) ApplyPrices();
  // a paid crypto invoice waits for Pro exactly as a finished checkout does
  const bool paidInvoice = page_ == Page::Invoice && invoicePaid_;
  if (page_ != Page::Waiting && page_ != Page::TimedOut && !paidInvoice) return;
  // A paid invoice is credited already and follows Pro. A card payment beside
  // a plan that already ran waits for its own credit: Pro alone said "Success"
  // at the first balance read, before anything was confirmed.
  if (invoicePaid_ ? snapshot.isPro : poll.confirmed) {
    // A Pro-confirming snapshot wins from EITHER page: the timeout screen is
    // "we haven't heard yet", not a terminal state, and the background poll /
    // an activation refresh can still deliver the confirmation after the
    // 2-minute budget gave up. Leaving TimedOut up would tell a user who just
    // paid that the purchase is in doubt.
    ShowPage(Page::Success);
    return;
  }
  if ((page_ == Page::Waiting || paidInvoice) && poll.timedOut) ShowPage(Page::TimedOut);
}

// ---- UpgradeSheet: crypto (crypto-pay CONTRACT §6) -----------------------------

hstring UpgradeSheet::CtaLabel() const {
  const std::string method = methods_.Method();
  if (cryptopay::IsCoin(method)) {
    return hstring{Format("crypto_pay_button", PaymentMethodName(method))};
  }
  // the card was refused: the click opens a new payment form (RefuseCard)
  if (cardRefused_) return Loc("try_again");
  return PlanPicker::CtaLabel(plans_.Yearly(), plans_.TrialDays());
}

void UpgradeSheet::ApplyMethods() {
  // before the button exists (Build), on another page, or mid-purchase the
  // row stays as it is
  if (!subscribeButton_ || !cryptoFinePrint_ || checkingOut_ || page_ != Page::Products) return;
  const BalanceSnapshot snapshot = balance_.Current();
  const std::vector<cryptopay::PaymentTabView> tabs = cryptopay::PaymentTabsFor(
      snapshot.cryptoAssets, snapshot.cryptoUnavailableAssets, snapshot.offer.active);
  methods_.SetTabs(tabs, wantedMethod_.empty() ? invoice_.PaymentMethod() : wantedMethod_);
  ApplyMethod(methods_.Method());
}

void UpgradeSheet::ApplyMethod(std::string const& method) {
  if (!subscribeButton_ || !cryptoFinePrint_) return;
  const bool coin = cryptopay::IsCoin(method);
  // a coin greys out monthly ("Monthly is card only") and buys the year
  plans_.SetCardOnlyMonthly(cryptopay::MonthlyLocked(method));
  // once: no trial or renewal wording while it is selected (crypto-pay §6.1),
  // on the plan card and in the offer's terms; the price and the offer's
  // deadline stay, and the coin's fine print under the button says what it
  // buys
  const bool cardTerms = cryptopay::CardTermsShown(method);
  plans_.SetCardTermsShown(cardTerms);
  offerLine_.SetCardTermsShown(cardTerms);
  subscribeButton_.Content(winrt::box_value(CtaLabel()));
  cryptoFinePrint_.Visibility(coin ? Visibility::Visible : Visibility::Collapsed);
  ApplyPlanNote();
  ApplySkipTrial();
}

void UpgradeSheet::ApplySkipTrial() {
  const BalanceSnapshot snapshot = balance_.Current();
  skipTrialButton_.Update(balance_.SkipTrialButtonFor(plans_.Yearly(), !cryptopay::IsCoin(methods_.Method())),
                          snapshot.tier, snapshot.offer);
}

void UpgradeSheet::ApplyPlanNote() {
  if (!planNote_) return;
  const std::string note = balance_.PlanNote(plans_.Yearly(), !cryptopay::IsCoin(methods_.Method()));
  planNote_.Text(note.empty() ? hstring{} : Loc(note));
  planNote_.Visibility(note.empty() ? Visibility::Collapsed : Visibility::Visible);
}

void UpgradeSheet::ResetPurchaseAffordances() {
  checkingOut_ = false;
  subscribeRing_.IsActive(false);
  subscribeButton_.IsEnabled(true);
  plans_.SetEnabled(true);
  methods_.SetEnabled(true);
  skipTrialButton_.SetHeld(false);
}

bool UpgradeSheet::ShowInvoiceInProgress() {
  // One invoice at a time (CONTRACT §6.2.1): while a saved invoice is in
  // progress, whichever coin it is in, the coin path shows it instead of
  // starting another, which would replace it and lose track of a payment that
  // may be on its way. Pay another way is the way out.
  if (!invoice_.Resume() || !cryptopay::InvoiceInProgress(invoice_.Current())) return false;
  // its purchase began earlier: nothing is started here
  invoiceResumed_ = true;
  purchaseEmitted_ = false;
  purchaseMethod_ = invoice_.Current().asset;
  purchasePriceUsd_ = 0;
  invoicePaid_ = false;
  paidRefundCode_.clear();
  checkoutErrorText_.Visibility(Visibility::Collapsed);
  ShowInvoice();
  return true;
}

void UpgradeSheet::BeginCryptoInvoice() {
  const std::string asset = methods_.Method();
  if (checkingOut_ || !cryptopay::IsCoin(asset) || !sdk_.IsLoggedIn()) return;
  // a coin's purchase, resumed or new, is the newest attempt: an earlier card
  // payment's refusal is no longer the one to show
  cardRefused_ = false;
  balance_.BeginPurchaseAttempt(/*yearly=*/true, /*card=*/false);
  if (ShowInvoiceInProgress()) return;
  checkingOut_ = true;
  cryptoStarting_ = true;
  purchaseEmitted_ = false;
  purchaseMethod_ = asset;
  purchasePriceUsd_ = 0;
  invoicePaid_ = false;
  paidRefundCode_.clear();
  invoiceResumed_ = false;
  subscribeButton_.IsEnabled(false);
  plans_.SetEnabled(false);
  methods_.SetEnabled(false);
  skipTrialButton_.SetHeld(true);
  subscribeRing_.IsActive(true);
  checkoutErrorText_.Visibility(Visibility::Collapsed);
  methods_.SetUnavailable(std::string());  // a retry
  EmitPurchase("started");

  // the invoice runs from the start on, while this sheet shows it
  invoice_.SetShowing(true);
  // a coin buys the year, or the welcome offer while it is active (§6.1)
  const char* plan = cryptopay::CryptoPlanFor(balance_.Current().offer.active);
  if (!invoice_.StartInvoice(asset, plan)) {
    // the start could not even be asked for (no controller this session)
    cryptoStarting_ = false;
    invoice_.SetShowing(false);
    EmitPurchase("failed", "crypto_start");
    purchaseEmitted_ = true;
    ShowCheckoutError(Loc(kPaymentNotChargedKey));
    return;
  }
  // the answer may already be on the store
  OnInvoice(invoice_.Current());
}

void UpgradeSheet::OnInvoice(cryptopay::CryptoInvoiceView const& view) {
  if (closed_) return;
  using cryptopay::InvoiceRoute;
  const InvoiceRoute route = cryptopay::RouteFor(view);
  if (cryptoStarting_) {
    // the answer to this sheet's start; the products page waits with its ring
    if (route == InvoiceRoute::Starting || route == InvoiceRoute::None) return;
    // another coin's invoice still on the store is not this start's answer
    if ((route == InvoiceRoute::Open || route == InvoiceRoute::Paid) && view.asset != purchaseMethod_) {
      return;
    }
    if (route == InvoiceRoute::Unavailable || route == InvoiceRoute::Refused ||
        route == InvoiceRoute::Unknown) {
      RefuseCryptoStart(view);
      return;
    }
    cryptoStarting_ = false;
    ResetPurchaseAffordances();
    ShowPage(Page::Invoice);
  }
  if (page_ != Page::Invoice) return;
  RenderInvoice(view);
}

void UpgradeSheet::RefuseCryptoStart(cryptopay::CryptoInvoiceView const& view) {
  cryptoStarting_ = false;
  invoice_.SetShowing(false);
  if (PurchaseRefusalFor(view.errorCode) == PurchaseRefusal::AddSignIn) {
    // a guest network: the conversion first, as the card's checkout does
    RefuseForGuest();
    return;
  }
  if (!purchaseEmitted_) {
    EmitPurchase("failed", view.errorCode.empty() ? std::string("crypto_start") : view.errorCode);
    purchaseEmitted_ = true;
  }
  if (view.errorCode == cryptopay::kErrorAssetUnavailable) {
    // "Temporarily unavailable" under the row; the coin stays selectable for
    // a retry (§6.1)
    ResetPurchaseAffordances();
    methods_.SetUnavailable(purchaseMethod_);
    return;
  }
  // the surface's own refusal handling: rate limited, offer unavailable,
  // start failed, ... in this app's words (PaymentRefusal.h)
  // the controller's message is the server's or the call's text: the log's
  if (!view.errorMessage.empty()) {
    LogWarn("crypto invoice: the start failed ({}): {}", view.errorCode, view.errorMessage);
  }
  const PaymentRefusalText refusal = CryptoStartFailureTextFor(view.errorCode, view.errorMessage);
  ShowCheckoutError(hstring{PaymentRefusalMessage(Localized(refusal.key), Widen(refusal.detail))});
}

void UpgradeSheet::ShowInvoice() {
  ShowPage(Page::Invoice);
  RenderInvoice(invoice_.Current());
}

void UpgradeSheet::RenderInvoice(cryptopay::CryptoInvoiceView const& view) {
  using cryptopay::InvoiceRoute;
  const InvoiceRoute route = cryptopay::RouteFor(view);
  if (route == InvoiceRoute::None) {
    // dismissed: nothing to pay here, the products page instead
    ShowPage(Page::Products);
    ApplyPrices();
    return;
  }
  if (0 < view.priceUsd) purchasePriceUsd_ = view.priceUsd;
  // the invoice with its refund code, kept for it once shown, so a later
  // state without the code still shows it (cryptopay::KeptRefundCode)
  cryptopay::CryptoInvoiceView shown = view;
  shown.refundCode = keptRefund_.Apply(view);
  shownRefundCode_ = shown.refundCode;
  if (route == InvoiceRoute::Paid) {
    invoiceView_.Render(shown, /*uriAllowed=*/false, {});
    // the code the success page shows again (ShowPage)
    if (!shown.refundCode.empty()) paidRefundCode_ = shown.refundCode;
    // this sheet follows the payment up: the window does not open another
    // success for it (cryptopay::PaidAwayActionFor)
    invoice_.NotePaidHandled(view.intentId);
    if (!invoicePaid_) {
      // credited: the card's success path from here, the confirmation poll and
      // then the success page once the balance says Pro (OnBalance)
      invoicePaid_ = true;
      balance_.StartConfirmationPolling();
    }
    return;
  }
  // the sdk's check and its wallets, asked again only for a new uri or coin
  if (view.uri != checkedUri_ || view.address != checkedAddress_ || view.asset != checkedAsset_) {
    checkedUri_ = view.uri;
    checkedAddress_ = view.address;
    checkedAsset_ = view.asset;
    uriAllowed_ = cryptopay::UriAllowed(view);
  }
  if (view.asset != walletsAsset_) {
    walletsAsset_ = view.asset;
    wallets_ = cryptopay::WalletSuggestions(view.asset);
  }
  invoiceView_.Render(shown, uriAllowed_, wallets_);
}

void UpgradeSheet::PayAnotherWay() {
  if (!purchaseEmitted_ && !invoiceResumed_) {
    EmitPurchase("cancelled");
    purchaseEmitted_ = true;
  }
  invoicePaid_ = false;
  paidRefundCode_.clear();
  // back to the method row with Card selected, and Card remembered
  wantedMethod_ = cryptopay::kMethodCard;
  invoice_.SetPaymentMethod(cryptopay::kMethodCard);
  methods_.Select(cryptopay::kMethodCard);
  ShowPage(Page::Products);
  ApplyPrices();
  // forgotten while nothing was received (another way is offered only then),
  // or put away while a payment sent in time may still confirm (Bitcoin's
  // grace, mmm/BTCPAY.md §16.8: the sdk's awaiting_confirmation)
  invoice_.Dismiss();
}

winrt::fire_and_forget UpgradeSheet::OpenInWallet() {
  const cryptopay::CryptoInvoiceView view = invoice_.Current();
  // only a uri the sdk's check passed is ever handed to the OS
  if (!cryptopay::UriAllowed(view)) co_return;
  bool launched = false;
  try {
    launched = co_await winrt::Windows::System::Launcher::LaunchUriAsync(Uri(H(view.uri)));
  } catch (...) {
    launched = false;
  }
  // no wallet took it: the QR stays on screen, and nothing alarming is said
  if (!launched) LogInfo("crypto invoice: no app opened the payment uri; the QR stays");
}

}  // namespace urnw
