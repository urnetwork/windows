// The crypto payment views (crypto-pay CONTRACT §6, mmm/BTCPAY.md §17.6),
// built in code like every sheet here, and drawn from the decisions in
// CryptoPayPresentation.h:
//
//   PaymentMethodRow   the Card · USDC on Solana · Zcash · Monero · More coins
//                      tabs directly above a buy button, the sdk's tabs after
//                      Card, on as many lines as their words need. Radio
//                      buttons drawn as tabs (UrTabStyle): a SelectorBar cuts
//                      the tabs it has no room for, and one per line would
//                      choose a way to pay as the focus passes it. More coins
//                      opens a list of TAO, Bitcoin, ETH and SOL under the
//                      tabs, each with its mark. Shared by the
//                      upgrade sheet's products page and the onboarding welcome
//                      and offer pages, with "Temporarily unavailable" under it
//                      after a coin failed to quote;
//   CryptoInvoicePanel the native invoice, the upgrade sheet's Invoice page:
//                      the network line, the QR of the sdk's qr text (the
//                      server's uri once the sdk's check passed, or TAO's
//                      address alone), Open in wallet, the amount, the address
//                      with the coin's network warning and the memo with Copy,
//                      the quote's countdown with Refresh quote (and Bitcoin's
//                      confirmation note under it, or its awaiting line in
//                      place of the expired copy), the sdk's status steps, the
//                      wallets that work, the refund code (RefundCodeBlock)
//                      and Pay another way;
//   CryptoAccountRows  the Account plan pane's rows: "Does not renew" under a
//                      plan paid once in crypto, the crypto_term notice with
//                      Renew, and "Payment in progress" for a saved invoice;
//                      and the crypto line's twin for a gift code's year of
//                      Pro, "A gift. It doesn't renew.", which has nothing
//                      to manage, cancel or pay.
//
// Each keeps its controls in a shared State the XAML handlers capture weakly
// (PlanPicker's pattern): a control tapped after its host is gone touches
// nothing freed. All of it runs on the UI thread.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include "CryptoPayPresentation.h"

namespace urnw {

struct BalanceSnapshot;

// A method's name, for "Pay with {method}" and "Paying with {method} is
// temporarily unavailable": the catalog's text for its label key
// (cryptopay::MethodLabel, the sdk's for a coin), or the sdk's English while
// the catalog lacks the key.
std::wstring PaymentMethodName(std::string const& method);

// ---- the payment-method row (§6.1) ------------------------------------------
class PaymentMethodRow {
 public:
  // The row and its unavailable line, collapsed until SetTabs lays out a coin.
  winrt::Microsoft::UI::Xaml::Controls::StackPanel Build();
  // The sdk's coin selector for this surface (cryptopay::PaymentTabsFor) and
  // the method wanted (the device's remembered one, or the selection the user
  // made here, which is remembered too). Rebuilds the tabs and the More
  // coins list when the tabs changed and selects cryptopay::MethodToSelect:
  // Card when the wanted coin cannot be paid with now, and Card with the row
  // hidden when the tabs are empty. `wanted` is also the remembered method a
  // tap on a tab hands the sdk (cryptopay::TabCoinFor).
  void SetTabs(std::vector<cryptopay::PaymentTabView> const& tabs, std::string const& wanted);
  // The selection, Card or a coin's asset: Card while the row is hidden.
  std::string Method() const { return state_->selected; }
  // Select programmatically (a coin must be offered): repaints, does NOT fire
  // onSelect. `method` is the remembered one from here on, as for SetTabs.
  void Select(std::string const& method);
  void SetEnabled(bool enabled);
  // "Temporarily unavailable" under the row while `method` (the coin whose
  // start failed with asset_unavailable) is selected; "" clears it. The coin
  // stays selectable for a retry.
  void SetUnavailable(std::string const& method);

  // Fired on a tap, after the selection changed.
  std::function<void(std::string const& method)> onSelect;

 private:
  // A tab: Card's, or one of the sdk's.
  struct Tab {
    winrt::Microsoft::UI::Xaml::Controls::RadioButton button{nullptr};
    winrt::hstring label;
    // a coin that cannot be paid with now, with the note under its name
    bool noted = false;
    bool available = true;
  };
  // A coin of the More coins list.
  struct Coin {
    std::string asset;
    bool available = false;
    winrt::Microsoft::UI::Xaml::Controls::RadioButton button{nullptr};
  };
  struct State {
    winrt::Microsoft::UI::Xaml::Controls::StackPanel root{nullptr};
    // the lines of tabs, and the first tab of each (cryptopay::TabLineStarts)
    // for the width the row has, 0 before its first layout
    winrt::Microsoft::UI::Xaml::Controls::StackPanel lines{nullptr};
    std::vector<size_t> lineStarts;
    double room = 0;
    // the list of a tab of several coins (More coins), under the tabs while
    // that tab is chosen
    winrt::Microsoft::UI::Xaml::Controls::StackPanel coinsPanel{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock unavailable{nullptr};
    std::vector<cryptopay::PaymentTabView> tabs;
    // Card's tab, then one per tab of the sdk's, line after line
    std::vector<Tab> items;
    std::vector<Coin> coins;
    // what a tap on a tab hands the sdk (cryptopay::TabCoinFor): the coin
    // chosen last in that tab, kept per tab, and the remembered method (the
    // one SetTabs or Select was given last)
    cryptopay::LastChosenCoins lastChosen;
    std::string remembered;
    std::string selected = cryptopay::kMethodCard;
    std::string unavailableMethod;
    bool enabled = true;
    // a programmatic selection: Checked stays quiet
    bool applying = false;
    std::function<void(std::string const&)>* onSelect = nullptr;
  };
  // The tabs and the More coins list for state.tabs.
  static void Rebuild(std::shared_ptr<State> const& shared);
  // Add the tab at the end of the row: a tap on it chooses its coin.
  static void AddTab(std::shared_ptr<State> const& shared, Tab const& added, winrt::hstring const& id);
  // Put the tabs on the lines they need in state.room.
  static void LayTabs(State& state);
  static void Apply(State& state);

  std::shared_ptr<State> state_ = std::make_shared<State>();
};

// ---- the refund code (server shows_refund_code; ur.io RefundCode.jsx) -------------
// A crypto payment's refund code (cryptopay::RefundCodeShows): the label
// "Your refund code", the code in the fixed-width face, selectable, left to
// right in every language and wrapping at any character, with Copy (Copied for
// a moment, as the invoice's other Copy buttons), the one line on why to keep
// it, and "Save as a text file": the system's save dialog, suggesting
// URnetwork-refund-code.txt, writes the code after its label and that line, in
// the app's language (cryptopay::RefundCodeFileText). Nothing is sent
// anywhere, and the code is never logged. The invoice shows one, and the
// upgrade sheet's success state another.
class RefundCodeBlock {
 public:
  // The block, collapsed until Set gives it a code.
  winrt::Microsoft::UI::Xaml::Controls::StackPanel Build(
      winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue);
  // The code to show; "" collapses the block.
  void Set(std::string const& code);
  // Whether it shows a code that was neither copied nor saved yet.
  bool Unsaved() const { return !state_->code.empty() && !state_->taken; }
  // the Copied feedback's timer, with its host
  void Stop();

 private:
  struct State {
    winrt::Microsoft::UI::Xaml::Controls::StackPanel root{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock codeText{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Button copy{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Button save{nullptr};
    // a save that did not write: the generic line, until the next try
    winrt::Microsoft::UI::Xaml::Controls::TextBlock saveError{nullptr};
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer copiedTimer{nullptr};
    std::string code;
    bool taken = false;   // copied or saved
    bool saving = false;  // the save dialog is up
  };
  // The save dialog, then the file, for the code shown now.
  static winrt::fire_and_forget Save(std::shared_ptr<State> state);

  std::shared_ptr<State> state_ = std::make_shared<State>();
};

// ---- the invoice (§6.2) --------------------------------------------------------
class CryptoInvoicePanel {
 public:
  // The invoice's content, for the sheet to place; `qrMaxSide` is the room the
  // QR's frame may take (cryptopay::QrLayoutFor).
  winrt::Microsoft::UI::Xaml::Controls::StackPanel Build(
      winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue, double qrMaxSide);
  // Paint one state. `uriAllowed` is cryptopay::UriAllowed's answer for it,
  // which alone lets a uri's QR and Open in wallet show; `wallets` the sdk's
  // suggestions for its asset. The QR is encoded again only when its text
  // changes; the countdown repaints on every tick.
  void Render(cryptopay::CryptoInvoiceView const& view, bool uriAllowed,
              std::vector<std::string> const& wallets);
  // the Copied feedback's timer, with the sheet
  void Stop();

  std::function<void()> onOpenWallet;
  std::function<void()> onRefresh;
  std::function<void()> onPayAnotherWay;

 private:
  struct Step {
    winrt::Microsoft::UI::Xaml::Controls::StackPanel row{nullptr};
    winrt::Microsoft::UI::Xaml::Shapes::Ellipse dot{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock label{nullptr};
  };
  struct State {
    double qrMaxSide = 0;
    winrt::Microsoft::UI::Xaml::Controls::TextBlock networkLine{nullptr};
    // a start in flight, or a resumed invoice before its first status: a
    // brief loading line in place of the payment details
    winrt::Microsoft::UI::Xaml::Controls::StackPanel busyLine{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ProgressRing busyRing{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::StackPanel instructions{nullptr};
    // a coin with no payment link (TAO): "Send exactly this amount to this
    // address."
    winrt::Microsoft::UI::Xaml::Controls::TextBlock byHandLine{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border qrFrame{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Canvas qrCanvas{nullptr};
    std::string qrText;  // the text the canvas holds ("" for none)
    // under the QR of a coin with no payment link: it holds only the address
    winrt::Microsoft::UI::Xaml::Controls::TextBlock noLinkNote{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Button openWallet{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::StackPanel amountBlock{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock amountText{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Button copyAmount{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::StackPanel addressBlock{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock addressText{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Button copyAddress{nullptr};
    // the coin's network and that a transfer on another is not credited
    winrt::Microsoft::UI::Xaml::Controls::TextBlock networkWarning{nullptr};
    // Copy amount and Copy address on a coin with no payment link, else Copy
    bool copySaysWhat = false;
    winrt::Microsoft::UI::Xaml::Controls::StackPanel memoBlock{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock memoText{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Button copyMemo{nullptr};
    // the values the Copy buttons put on the clipboard: the bare amount (a
    // wallet's amount field takes no ticker), the address, the memo
    std::string amount;
    std::string address;
    std::string memo;
    winrt::Microsoft::UI::Xaml::Controls::Grid quoteRow{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock quoteText{nullptr};
    // under the countdown: the coin's confirmation note (Bitcoin's: its
    // payments can take up to 3 hours to confirm)
    winrt::Microsoft::UI::Xaml::Controls::TextBlock confirmationNote{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Button refreshButton{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ProgressRing refreshRing{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::StackPanel steps{nullptr};
    // the sdk's steps in order, one row each (at most four: waiting, seen,
    // confirming, paid)
    std::vector<Step> stepRows;
    std::string statusKey;  // the status line last announced
    winrt::Microsoft::UI::Xaml::Controls::TextBlock remainingText{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock reviewText{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock walletsText{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock zcashNote{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock errorText{nullptr};
    // the invoice's refund code, while open and once paid
    RefundCodeBlock refundCode;
    winrt::Microsoft::UI::Xaml::Controls::Button payAnotherWay{nullptr};
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer copiedTimer{nullptr};
    std::function<void()>* onOpenWallet = nullptr;
    std::function<void()>* onRefresh = nullptr;
    std::function<void()>* onPayAnotherWay = nullptr;
  };
  // the code for `text` on the canvas, or the frame hidden when it will not encode
  static void DrawQr(State& state, std::string const& text);
  // "Copied" on the button that copied, its own label back on the others
  static void ShowCopied(State& state, winrt::Microsoft::UI::Xaml::Controls::Button const& copied);
  // each Copy button's label: Copy amount, Copy address or Copy
  static void LabelCopyButtons(State& state);

  std::shared_ptr<State> state_ = std::make_shared<State>();
};

// ---- the Account plan pane's rows (§6.2) ---------------------------------------
class CryptoAccountRows {
 public:
  // The block for the Account plan pane, every row collapsed until it has
  // something to say.
  winrt::Microsoft::UI::Xaml::Controls::StackPanel Build();
  // "Does not renew" under a plan paid once in crypto, the crypto_term notice
  // while the paid term has ended and its grace has not, and "A gift. It
  // doesn't renew." under a gift code's year of Pro.
  void ApplyBalance(BalanceSnapshot const& balance);
  // "Payment in progress" while a saved invoice is not paid.
  void ApplyInvoice(cryptopay::CryptoInvoiceView const& view);

  std::function<void()> onRenew;
  std::function<void()> onOpenInvoice;

 private:
  struct State {
    winrt::Microsoft::UI::Xaml::Controls::StackPanel root{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border doesNotRenewRow{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Border giftRow{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::InfoBar termNotice{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Button inProgress{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock inProgressNote{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock inProgressValue{nullptr};
    std::function<void()>* onRenew = nullptr;
    std::function<void()>* onOpenInvoice = nullptr;
  };

  std::shared_ptr<State> state_ = std::make_shared<State>();
};

}  // namespace urnw
