// The settings/account long tail: the row kit the settings sections are built
// from, and the ContentDialogs they open.
//
// WHY THESE SECTIONS ARE BUILT IN CODE. MainWindow.xaml is the one file every
// parallel phase touches, and the settings surface is ~15 sections deep. Adding
// them as markup would put a merge conflict between this phase and every other
// one, for no benefit: the rows are uniform (label / note / trailing control),
// so a builder expresses them more compactly than the markup would. The page
// gets three empty host panels in the markup (SettingsSections,
// SettingsDangerSection, AccountProfileExtra) and fills them here.
//
// The row kit reads its look out of App.xaml (UrCardStyle, UrLabelStyle,
// UrSwitchToggleStyle, ...) rather than restating colours, so these sections
// stay in step with the markup-built ones above them.
//
// Every sheet follows the established pattern (AuthSheets.h, StatsSheets.h):
// enable_shared_from_this, a static Create(root, ...), a ContentDialog on the
// brand sheet surface, weak captures in handlers, and the window holding the
// shared_ptr for as long as the dialog shows.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Windows.Foundation.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "AddSignIn.h"
#include "EmailChangeFlow.h"
#include "CallFailureWords.h"
#include "DialogDismiss.h"
#include "GuestConversion.h"
#include "SdkHost.h"
#include "SsoButton.h"
#include "StillWorkingLine.h"  // "Still working" beside a keyed call's busy control
#include "WalletDisconnectFlow.h"

namespace urnw::sidecar::account {
class AccountSignInsPart;
}

namespace urnw {

class SubscriptionBalanceStore;
namespace releasenotes {
struct Note;
}

// ---- the row kit ----------------------------------------------------------
namespace rows {

// ---- PANE MODE (R4) --------------------------------------------------------
//
// The kit below was written for the card model: Card() draws a rounded island,
// Heading() draws an 18pt brand heading above it, Row() grows to whatever its
// content needs, Divider() draws the line between two rows inside a card.
//
// The owner's verdict deleted that model. Rather than fork the kit - which
// would have meant two builders per row species, kept in step by hand - the
// same calls emit the PANE vocabulary when this flag is on:
//
//   Card       -> a plain StackPanel. A pane has no islands in it.
//   Heading    -> kit::MakePaneGroupHeader, the 28px strip.
//   Row        -> kit::MakePaneTwoLineRow, a FIXED 44px with the label on line
//                 one and the note trimmed to line two.
//   NavRow     -> kit::MakePaneTwoLineRowButton, the same 44px as a Button.
//   Divider    -> nothing. Every pane row carries its own bottom hairline, so a
//                 divider between two of them draws a 2px rule.
//   Supporting -> a padded prose block with the row hairline, not a bare
//                 TextBlock floating between two rows.
//
// It is a MODE rather than a parameter because the call sites are section
// builders forty calls long, and threading a bool through every one of them is
// how half of them end up not getting it. Set it around a BuildXSection() call
// and put it back; it is only ever read on the UI thread during construction.
//
// The one behavioural difference to know about: a pane Row's note is TRIMMED to
// one line. That is the price of a fixed row height, and the fixed row height is
// the whole point of the model ("less random sized modules").
void SetPaneMode(bool on);
bool PaneMode();

// A style from App.xaml by key, or nullptr when it is missing. Nullptr is a
// legal Style() assignment, so a renamed key degrades to the default look
// instead of throwing out of a constructor.
winrt::Microsoft::UI::Xaml::Style Lookup(std::wstring_view key);

// A UrCardStyle card wrapping a vertical panel. Returns the panel to fill;
// `outHost` receives the border to append to the page.
winrt::Microsoft::UI::Xaml::Controls::StackPanel Card(
    winrt::Microsoft::UI::Xaml::Controls::Panel const& host, double spacing = 12);

// The 18pt brand heading the markup sections use above each card, with a
// leading Segoe Fluent glyph.
//
// The glyph is not decoration: these headings are the only thing separating
// eight stacked cards on Settings, and a column of same-weight words reads as
// one undifferentiated run. `glyph` is a Segoe Fluent Icons codepoint; pass an
// empty string for a heading that genuinely has no mark. Marked Raw for
// automation - it says nothing the label beside it does not.
void Heading(winrt::Microsoft::UI::Xaml::Controls::Panel const& host,
             winrt::hstring const& text, winrt::hstring const& glyph = {});

// muted 12pt supporting copy
winrt::Microsoft::UI::Xaml::Controls::TextBlock Supporting(
    winrt::Microsoft::UI::Xaml::Controls::Panel const& host, winrt::hstring const& text);

// label (+ optional muted note beneath) on the left, `trailing` on the right.
winrt::Microsoft::UI::Xaml::Controls::Grid Row(
    winrt::Microsoft::UI::Xaml::Controls::Panel const& host, winrt::hstring const& label,
    winrt::hstring const& note,
    winrt::Microsoft::UI::Xaml::FrameworkElement const& trailing);

// label / note row whose trailing control is a UrSwitchToggleStyle switch.
winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch ToggleRow(
    winrt::Microsoft::UI::Xaml::Controls::Panel const& host, winrt::hstring const& label,
    winrt::hstring const& note);

// label / note row whose trailing control is a button. Returns the button so the
// caller attaches Click and can disable it.
winrt::Microsoft::UI::Xaml::Controls::Button ButtonRow(
    winrt::Microsoft::UI::Xaml::Controls::Panel const& host, winrt::hstring const& label,
    winrt::hstring const& note, winrt::hstring const& action, bool danger = false);

// label / right-aligned value row. Returns the value TextBlock to write into.
winrt::Microsoft::UI::Xaml::Controls::TextBlock ValueRow(
    winrt::Microsoft::UI::Xaml::Controls::Panel const& host, winrt::hstring const& label);

// label / right-aligned value / trailing action button, all on ONE line - the
// shape the client-id and referral-code rows need. Appending the button
// separately puts it on a line of its own, which reads as an unrelated control.
winrt::Microsoft::UI::Xaml::Controls::TextBlock ValueActionRow(
    winrt::Microsoft::UI::Xaml::Controls::Panel const& host, winrt::hstring const& label,
    winrt::hstring const& action, winrt::Microsoft::UI::Xaml::Controls::Button& outButton);

// A whole-row tappable card button with a chevron, for rows that open a sheet.
winrt::Microsoft::UI::Xaml::Controls::Button NavRow(
    winrt::Microsoft::UI::Xaml::Controls::Panel const& host, winrt::hstring const& label,
    winrt::Microsoft::UI::Xaml::Controls::TextBlock& outValue);

// The same four rows with a leading mark (kit::MakeRowGlyph, kit::MakeRowPathIcon):
// every row of the Account list carries one, as android's and apple's do. The
// mark is the row's first column, ahead of the label, in both models.
winrt::Microsoft::UI::Xaml::Controls::Grid Row(
    winrt::Microsoft::UI::Xaml::Controls::Panel const& host,
    winrt::Microsoft::UI::Xaml::Controls::IconElement const& leading, winrt::hstring const& label,
    winrt::hstring const& note, winrt::Microsoft::UI::Xaml::FrameworkElement const& trailing);
winrt::Microsoft::UI::Xaml::Controls::Button ButtonRow(
    winrt::Microsoft::UI::Xaml::Controls::Panel const& host,
    winrt::Microsoft::UI::Xaml::Controls::IconElement const& leading, winrt::hstring const& label,
    winrt::hstring const& note, winrt::hstring const& action, bool danger = false);
winrt::Microsoft::UI::Xaml::Controls::TextBlock ValueActionRow(
    winrt::Microsoft::UI::Xaml::Controls::Panel const& host,
    winrt::Microsoft::UI::Xaml::Controls::IconElement const& leading, winrt::hstring const& label,
    winrt::hstring const& action, winrt::Microsoft::UI::Xaml::Controls::Button& outButton);
winrt::Microsoft::UI::Xaml::Controls::Button NavRow(
    winrt::Microsoft::UI::Xaml::Controls::Panel const& host,
    winrt::Microsoft::UI::Xaml::Controls::IconElement const& leading, winrt::hstring const& label,
    winrt::Microsoft::UI::Xaml::Controls::TextBlock& outValue);

// The terminal states every asynchronously-filled field on these surfaces must
// reach. This exists because the alternative keeps shipping: a field that only
// ever knows "I have a value" renders the SAME em dash whether the call has not
// run, is in flight, came back empty, or failed - and a spinner with no
// resolution is indistinguishable from a slow network. A mechanism with no
// observable signal does not exist.
//
//   NoSession  the load cannot run: there is no token (signed out, --preview-ui)
//   NoDevice   there IS a session, but the value comes off the DeviceRemote and
//              the service is not up. Distinct from NoSession because telling a
//              signed-in user to log in is a lie - seen on the beta network,
//              where the client id and the device rows read "Please login to
//              URnetwork" while the account was plainly signed in.
//   Loading    a request is in flight
//   Loaded     a value came back; the caller supplies it
//   Empty      the request succeeded and there is genuinely nothing
//   Failed     the request failed; ALSO log the underlying error at the callsite
enum class FieldState { NoSession, NoDevice, Loading, Loaded, Empty, Failed };

// Writes `state` onto a value TextBlock, using `loadedText` only for Loaded.
// Failure is the danger colour; the other non-value states are faint, so
// "nothing here" never looks like a value the user is meant to read.
void ApplyFieldState(winrt::Microsoft::UI::Xaml::Controls::TextBlock const& value,
                     FieldState state, winrt::hstring const& loadedText = {});

// A line of prose in a pane row's inset, above the row's bottom hairline. The
// row is collapsed while the line has nothing to say.
void StatusLine(winrt::Microsoft::UI::Xaml::Controls::Panel const& host,
                winrt::Microsoft::UI::Xaml::Controls::TextBlock const& line);

// a 1px UrBorderBrush separator
void Divider(winrt::Microsoft::UI::Xaml::Controls::Panel const& host);

void CopyToClipboard(std::string const& text);

// A ContentDialog on the brand sheet surface, with a close button. Shared by
// every sheet below so the surface treatment lives in one place.
winrt::Microsoft::UI::Xaml::Controls::ContentDialog MakeSheet(
    winrt::Microsoft::UI::Xaml::XamlRoot const& root, winrt::hstring const& title,
    dismiss::Dismissal dismissal = {});

}  // namespace rows

// ---- Edit device name (apple SettingsForm deviceName row) ------------------
//
// Api::deviceSetName with no device_id names THIS device (the client the JWT was
// issued to), which is the row's meaning.
class DeviceNameSheet : public std::enable_shared_from_this<DeviceNameSheet> {
 public:
  // `onSaved` runs on the UI thread after a successful save, so the settings row
  // can re-read the name without a second round trip.
  static std::shared_ptr<DeviceNameSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk,
      std::string const& current, std::function<void(std::string)> onSaved);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }

 private:
  DeviceNameSheet(SdkHost& sdk, std::function<void(std::string)> onSaved)
      : sdk_(sdk), onSaved_(std::move(onSaved)) {}
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root, std::string const& current);
  void Submit();
  void ApplyResult(bool ok, std::string const& error, std::string const& name);

  SdkHost& sdk_;
  std::function<void(std::string)> onSaved_;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox nameBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock errorText_{nullptr};
  bool saving_ = false;
};

// ---- Create auth code (apple AuthCodeCreate) -------------------------------
//
// One button, then the code with a copy affordance and the five-minute expiry
// note. The auth-code LIMIT is a distinct error the server flags on its own
// field, and the store already carries a string for it.
class AuthCodeSheet : public std::enable_shared_from_this<AuthCodeSheet> {
 public:
  static std::shared_ptr<AuthCodeSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }

 private:
  explicit AuthCodeSheet(SdkHost& sdk) : sdk_(sdk) {}
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  void Create();
  // `code` is the created code, "" with a failure; `status` the line for a
  // failure (AuthCodeSheetStatus.h)
  void ApplyResult(std::string const& code, callwords::Words const& status);

  SdkHost& sdk_;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button createButton_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ProgressRing ring_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel codePanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock codeText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock statusText_{nullptr};
  // "Still working" under Create while the create runs past the setting's
  // while (owner decision 8)
  StillWorkingLine stillWorking_;
  std::string code_;
  bool creating_ = false;
};

// ---- Add auth method (apple AddAuthSheet, ur.io AddSignInSheet) -------------
//
// The options every app offers (AddSignIn.h), in order: the sign-in screen's
// single sign-on stack (Google, Apple, Microsoft, X: the sdk's default stack,
// SdkHost::SignInStack, with nothing asked of the api), a Solana or Bittensor
// wallet, and an email or phone.
// - Email/phone + password, then the emailed code: added (onChanged reloads
//   the methods, the dialog closes) only once the code is verified
//   (GuestConversion, the flow the guest conversion uses).
// - Google / Apple / Microsoft / X: the provider's web flow in the browser
//   under an add-owned attempt (SdkHost::SsoTokenForAdd), then
//   addAuth{auth_jwt}, from the sign-in screen's button (SsoButton.h).
// - Solana: Phantom or Solflare through the ur.io bridge signs a fresh
//   challenge (SdkHost::SignSolanaForAdd), then addAuth{wallet_auth}.
// - Bittensor: the shared chooser's wallets (BittensorWalletFlow.h) through the
//   ur.io bridge under the session helper's add purpose
//   (SdkHost::SignBittensorForAdd).
// Adding never signs in or replaces the session's jwt.
class AddAuthSheet : public std::enable_shared_from_this<AddAuthSheet> {
 public:
  static std::shared_ptr<AddAuthSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk,
      std::function<void()> onChanged);
  ~AddAuthSheet();

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }
  // the added line's store key once a method was added ("" otherwise)
  std::string const& AddedMessageKey() const { return addedMessageKey_; }

 private:
  AddAuthSheet(SdkHost& sdk, std::function<void()> onChanged)
      : sdk_(sdk), onChanged_(std::move(onChanged)) {}
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  void Render();
  // The picker's options for the sdk's sign-on stack (SdkHost::SignInStack).
  // A provider no longer offered gives the sheet back its default method, its
  // step abandoned.
  void RenderMethods();
  void SelectMethod(add_sign_in::Method method);
  void StartWallet(add_sign_in::WalletChain chain, std::string const& walletId);

  SdkHost& sdk_;
  std::function<void()> onChanged_;
  std::unique_ptr<GuestConversionSession> session_;
  std::unique_ptr<GuestConversion> conversion_;
  std::unique_ptr<add_sign_in::AddSignInSession> addSession_;
  std::unique_ptr<add_sign_in::AddSignInFlow> add_;
  add_sign_in::Method method_ = add_sign_in::kDefaultMethod;
  // the picker's options, in its order (add_sign_in::SheetMethods)
  std::vector<add_sign_in::Method> methods_;
  // the status line while the browser is open ("" for none)
  winrt::hstring browserHint_;
  std::string addedMessageKey_;
  bool done_ = false;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::RadioButtons methodPicker_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel providerPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock providerHint_{nullptr};
  // one single sign-on button per provider, the sign-in screen's look; the
  // selected method's shows
  std::vector<kit::SsoButton> providerButtons_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel walletPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock statusText_{nullptr};
  std::vector<winrt::Microsoft::UI::Xaml::Controls::Button> walletButtons_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel signInPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel codePanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox authBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::PasswordBox passwordBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox codeBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock errorText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock noticeText_{nullptr};
  // re-renders each second while a rate limit counts down
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer cooldownTimer_{nullptr};
};

// ---- Change email (the verified email change, sdk api_email_change.go) -----
//
// The email sign-in row's Change email, in three steps in one dialog: the new
// address (urnet::validateEmailChangeAddress before anything is sent), then
// the two codes the server sends, one to the current email (masked by the
// server) and one to the new one, then the done step. The sdk sends the change
// with the network credential and fails before sending without one, so a
// sign-in with none is told to sign in again first (Api::hasNetworkCredential).
// Every refusal comes back as a code (urnet::AuthEmailChangeErrorCode*), worded
// here, with the server's message for a code this build does not know.
// - a wrong code keeps the fields, and a side whose code was confirmed stays
//   done (its field is off);
// - a refusal that ends the request (urnet::authEmailChangeErrorEndsRequest:
//   nothing waiting, too many wrong codes, the address taken) goes back to the
//   new address;
// - closing the dialog at the codes step cancels the waiting change
//   (authEmailChangeCancel, nothing waits on its answer).
// `onChanged` runs once the change completed, so the methods and the profile
// read the new email. The steps are EmailChangeFlow's (EmailChangeFlow.h);
// the sheet draws them and makes the calls (SdkEmailChangeSession), through
// the sdk's re-check helpers, so an answer that was lost is never read as a
// failure (windows audit WIN-5, WIN-6).
class EmailChangeSheet : public std::enable_shared_from_this<EmailChangeSheet> {
 public:
  static std::shared_ptr<EmailChangeSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk,
      std::function<void()> onChanged);
  ~EmailChangeSheet();

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }

 private:
  EmailChangeSheet(SdkHost& sdk, std::function<void()> onChanged)
      : sdk_(sdk), onChanged_(std::move(onChanged)) {}
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  void Render();
  // step 1: POST /auth/email-change with the typed address
  void SendCodes();
  // step 2: POST /auth/email-change/confirm with the codes still needed
  void Confirm();

  SdkHost& sdk_;
  std::function<void()> onChanged_;
  // the steps, the addresses and the line
  std::shared_ptr<emailchange::EmailChangeFlow> flow_;
  // the flow's code generation the code fields were last emptied for
  int renderedCodes_ = 0;
  // draws the sheet again once a call the flow holds may go
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer holdTimer_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel newEmailPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox emailBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel codesPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock codesSentText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox currentCodeBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox newCodeBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel donePanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock doneText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock othersText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock errorText_{nullptr};
  // "Still working" under the line while a step's call runs past the
  // setting's while (owner decision 8)
  StillWorkingLine stillWorking_;
};

// ---- Disconnect the payout wallet (sdk api_sn_wallet_disconnect.go) --------
//
// The Earnings Bittensor wallet card's Disconnect wallet, in one dialog: what
// having no payout wallet means and Email me a code (POST
// /sn/wallet/disconnect-code), then the code the server emailed to the
// account's sign-in addresses (shown masked) and Disconnect wallet (POST
// /sn/wallet/disconnect), which is not the default button. The server decides
// again, when the code is asked for, whether the wallet can be disconnected.
// Each refusal reads in its store string: a wrong code keeps the field, an
// expired one goes back to Email me a code; owner_only and a code this build
// does not know show the server's message, a transport failure the generic
// line. Result() says how it ended once the dialog has closed. The steps are
// WalletDisconnectFlow's (WalletDisconnectFlow.h); the sheet draws them and
// makes the calls (SdkWalletDisconnectSession), the disconnect through the
// sdk's re-check helper, so an answer that was lost is never read as "code
// expired", and a code that may still come is waited for before another
// (windows audit WIN-7, WIN-8).
class WalletDisconnectSheet : public std::enable_shared_from_this<WalletDisconnectSheet> {
 public:
  // the wallet was disconnected; the server had no wallet to disconnect (the
  // card reads the wallet again either way); or neither
  using Outcome = walletdisconnect::Outcome;

  // `onLateOutcome` runs for a disconnect that answered after the dialog
  // closed (owner decision 8), on the UI thread: the card reads the wallet
  // again then, as it does for Result() once the dialog has closed
  static std::shared_ptr<WalletDisconnectSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk,
      std::function<void(Outcome)> onLateOutcome = {});
  ~WalletDisconnectSheet();

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }
  Outcome Result() const { return flow_ ? flow_->Result() : Outcome::None; }

 private:
  WalletDisconnectSheet(SdkHost& sdk, std::function<void(Outcome)> onLateOutcome)
      : sdk_(sdk), onLateOutcome_(std::move(onLateOutcome)) {}
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  void Render();
  void SendCode();
  void Disconnect();

  SdkHost& sdk_;
  std::function<void(Outcome)> onLateOutcome_;
  // the steps, the addresses and the line
  std::shared_ptr<walletdisconnect::WalletDisconnectFlow> flow_;
  // the flow's code generation the code field was last emptied for
  int renderedCode_ = 0;
  // draws the sheet again once a call the flow holds, or a new code, may go
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer holdTimer_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel codePanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock sentText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox codeBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock errorText_{nullptr};
  // "Still working" under the line while the code request or the disconnect
  // runs past the setting's while (owner decision 8)
  StillWorkingLine stillWorking_;
};

// ---- Create an account, for a legacy guest network ------------------------
//
// GuestConversion.h: adds an email/phone + password sign-in to the CURRENT
// network and verifies it with the emailed code. The network, its plan and its
// balance stay; nothing signs out (a guest network has no login to come back
// to). Two pages in one dialog: the sign-in fields (Add), then the code
// (Verify, Resend). Settings' AddAuthSheet runs the same flow. `codeUserAuth`
// is an email or phone added before, whose code was never entered: the sheet
// opens on that code (GuestConversion::ResumeCode).
class GuestConversionSheet : public std::enable_shared_from_this<GuestConversionSheet> {
 public:
  static std::shared_ptr<GuestConversionSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk,
      SubscriptionBalanceStore& balance, std::function<void()> onDone,
      std::string const& codeUserAuth = {});
  ~GuestConversionSheet();

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }

 private:
  GuestConversionSheet(SdkHost& sdk, std::function<void()> onDone)
      : sdk_(sdk), onDone_(std::move(onDone)) {}
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root, SubscriptionBalanceStore& balance);
  void Render();

  SdkHost& sdk_;
  std::function<void()> onDone_;
  std::unique_ptr<GuestConversionSession> session_;
  std::unique_ptr<GuestConversion> conversion_;
  bool done_ = false;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel signInPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel codePanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox authBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::PasswordBox passwordBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox codeBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock errorText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock noticeText_{nullptr};
  // re-renders each second while a rate limit counts down
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer cooldownTimer_{nullptr};
};

// ---- Referral network (apple UpdateReferralNetworkSheet) -------------------
//
// Shows the network this one was referred by, lets it be set from a code, and
// lets it be unlinked, all through the sdk's ReferralCodeViewController, which
// the balance store holds (owner 2026-12-08: "Fix now, through the SDK"): the
// sheet draws its snapshot's referral network and whether a link or unlink is
// in flight, and words each change's outcome. The sdk reads the referral
// network and the counts again after a change. Unlink is destructive in the
// "you lose future points" sense, so it takes the second confirmation the
// store's string describes.
class ReferralNetworkSheet : public std::enable_shared_from_this<ReferralNetworkSheet> {
 public:
  static std::shared_ptr<ReferralNetworkSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }
  // The balance store published: the referral network and the in-flight
  // change, as the sdk's snapshot has them now.
  void OnReferral();

 private:
  explicit ReferralNetworkSheet(SdkHost& sdk) : sdk_(sdk) {}
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  // Asks the controller to look the referral network up (as the sheet opens)
  // and draws what it holds meanwhile.
  void Load();
  // The snapshot's referral network: loading, none, linked (with Unlink) or a
  // failed lookup (never "none", and never offered for unlinking). An
  // unchanged network leaves the sheet as it is, an armed unlink included.
  void ApplyCurrent();
  // Update: a complete code (urnet::referralCodeComplete), nothing in flight,
  // and a session; while an unlink is armed, its commit until it is sent.
  void ApplyGate();
  // a link or an unlink is in flight (the snapshot's referral_network_updating)
  bool Updating() const;
  // the words for a link's or an unlink's outcome (urnet::ReferralNetworkUpdateOutcome*)
  void ApplyOutcome(std::string const& outcome);
  void Submit();
  // Unlink is a two-step on DIFFERENT controls: the inline button arms, the
  // dialog's primary commits, the dialog's close button cancels. One control
  // doing both let a double-click commit in a single gesture.
  void ArmUnlink();
  void DisarmUnlink();
  void Unlink();
  // Linking a referral network is the royal-welcome moment: swap the sheet to
  // the gold king frog for a beat, then dismiss.
  void ShowRoyalWelcome();
  void ShowError(winrt::hstring const& message);

  SdkHost& sdk_;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock currentText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox codeBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button unlinkButton_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock errorText_{nullptr};
  // the referral network drawn (ApplyCurrent); none before the first draw
  std::optional<rows::FieldState> currentState_;
  // the unlink warning names the network being unlinked, so the confirmation
  // step needs the name that was loaded
  std::string currentName_;
  bool unlinkArmed_ = false;
  // holds the royal-welcome auto-dismiss so it cannot leak through a cycle
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer royalTimer_{nullptr};
};

// ---- Blocked locations (apple BlockedLocationsView + AddBlockedLocationSheet)
//
// The list and the add-a-country picker in one sheet, drawn from the sdk's
// BlockedLocationsViewController: the network's blocked locations, the
// countries a block can add (every provider country not blocked yet, matched
// by the search), and the blocks and unblocks with their errors.
class BlockedLocationsSheet : public std::enable_shared_from_this<BlockedLocationsSheet> {
 public:
  static std::shared_ptr<BlockedLocationsSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk);
  ~BlockedLocationsSheet();

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }

 private:
  explicit BlockedLocationsSheet(SdkHost& sdk) : sdk_(sdk) {}
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  // opens the controller; with no session nothing is asked
  void Open();
  // the controller's snapshot, read on the UI thread
  void Publish();
  void RenderBlocked();
  void RenderCountries();
  void ShowError(winrt::hstring const& message);

  SdkHost& sdk_;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel blockedPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock blockedEmpty_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox search_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel countryPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock errorText_{nullptr};

  std::optional<urnet::BlockedLocationsViewController> controller_;
  std::optional<urnet::Sub> controllerSub_;
  // the controller's last snapshot; with no session there is none
  std::optional<urnet::BlockedLocationsSnapshot> snapshot_;
  bool noSession_ = false;
};

// ---- Excluded exit locations (sdk exit_location_preferences.go) ----------
//
// The countries, regions (such as US states) and cities a connection's picks
// avoid, kept in the LocalState, and a search to add more: the provider
// location search the location list asks, once typing pauses. Every change
// applies to a connection in place (SdkHost::SetExcludedExitLocation).
class ExcludedExitLocationsSheet
    : public std::enable_shared_from_this<ExcludedExitLocationsSheet> {
 public:
  static std::shared_ptr<ExcludedExitLocationsSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }

 private:
  explicit ExcludedExitLocationsSheet(SdkHost& sdk) : sdk_(sdk) {}
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  void RenderExcluded();
  void RenderResults();
  void Search();
  void SetExcluded(urnet::ConnectLocation const& location, bool excluded);

  SdkHost& sdk_;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel excludedPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock excludedEmpty_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox search_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel resultPanel_{nullptr};
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer searchTimer_{nullptr};
  // the last search's places, its best matches first
  std::vector<urnet::ConnectLocation> results_;
  // a newer query drops an older answer
  uint64_t searchSequence_ = 0;
};

// ---- Post quantum identity (apple PostQuantumIdentityPanel + Providers) ----
//
// This device's public identity key hash, with the identicon the SDK's
// controller renders for it off the UI thread (getIdenticonPng), and the
// per-provider identities the device has seen, all read from
// the sdk's PostQuantumIdentityViewController (SdkHost::
// PostQuantumIdentityController): the canonical hash in the forms the sdk gives
// every app, never the providers' raw keys. Live: while the sheet is open it
// follows the controller's listener and reads again on each change. The
// controller is the session's; with none the sheet says so rather than showing
// an empty list that would read as "no providers".
class PostQuantumIdentitySheet
    : public std::enable_shared_from_this<PostQuantumIdentitySheet> {
 public:
  static std::shared_ptr<PostQuantumIdentitySheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }

 private:
  explicit PostQuantumIdentitySheet(SdkHost& sdk) : sdk_(sdk) {}
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  // The controller's reads are DeviceRemote rpcs; runs them off the UI thread
  // (see the definition), the first time and on each change it tells.
  winrt::fire_and_forget Load();
  // The UI half of Load, run back on the UI thread with what the reads
  // returned: this device's row, nullopt without a key, its identicon png
  // (empty until the controller rendered it), and the providers'.
  void ApplyIdentity(bool failed, std::optional<ProviderIdentityRow> const& own,
                     std::vector<uint8_t> const& ownIdenticonPng,
                     std::vector<ProviderIdentityRow> const& providers);
  // PNG bytes -> BitmapImage is async at every step; see the definition.
  winrt::fire_and_forget SetIdenticon(std::vector<uint8_t> png);

  SdkHost& sdk_;
  // the controller's listener while the sheet is open, which makes it live;
  // the sheet's owner drops the sheet as it closes, and the subscription with it
  std::optional<urnet::Sub> identitySub_;
  // a read has been shown, so a later one replaces it without "Loading"
  bool loaded_ = false;
  // the identicon drawn, so an unchanged key is not decoded again
  std::string identiconHash_;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock hashText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Image identicon_{nullptr};
  // enabled only once there is a hash to put on the clipboard
  winrt::Microsoft::UI::Xaml::Controls::Button copyHash_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel providerPanel_{nullptr};
  // the providers providerPanel_ shows; nullopt before the first read
  std::optional<std::vector<ProviderIdentityRow>> drawnProviders_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock statusText_{nullptr};
  std::string hash_;
};

// ---- Delete account (apple SettingsForm deleteAccount) ---------------------
//
// Api::networkDelete is irreversible and takes no arguments, so the ONLY thing
// standing between a mis-click and a destroyed network is this sheet. It follows
// the pattern the store's own string names ("Type your network name to
// confirm"): the primary stays disabled until the typed text matches the network
// name exactly.
//
// A subscription keeps billing after its account is deleted (owner 2026-12-08:
// "Restore re-links + warn on delete"), so before the confirmation the sheet
// draws the sdk's AccountDeletionViewController, opened on the session's Api
// with the sheet and closed with it: the primary waits while it checks, a
// failed check shows the general caution, and each subscription that will
// bill the network again shows when it renews, whether deleting the account
// cancels it (the App Store's never), and a Cancel subscription link to the
// page the controller gives (a Stripe billing portal is made on click).
class DeleteAccountSheet : public std::enable_shared_from_this<DeleteAccountSheet> {
 public:
  // Takes NO network name. The sheet reads it itself, from the session that is
  // current when the sheet opens, and refuses to arm until that read succeeds.
  //
  // This is the fix for a real way to destroy the wrong network. The page's
  // cached name survived a sign-out, the sign-out button is on this very page,
  // and the per-destination loads only ran on navigation - so signing out of A
  // and into B left A's name in the gate, on screen, ready to be copied into
  // the confirm box. Api::networkDelete takes no arguments and acts on the
  // CURRENT JWT, so satisfying that gate would have deleted B. A gate is only
  // as good as the freshness of what it compares against, so it now owns that
  // freshness rather than trusting a caller.
  // `canTakeOut`: the page that takes everything out can be opened now.
  static std::shared_ptr<DeleteAccountSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk, bool canTakeOut);
  // closes the subscriptions' controller, and that of the sign-ins at other companies
  ~DeleteAccountSheet();

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }
  // Takes the sheet down: the account it was opened over signed out, or is being erased.
  void Dismiss() { dialog_.Hide(); }
  // The network's one-tap Bittensor key isn't backed up, and the user chose
  // Back up first: the page opens Earnings with the Key screen.
  bool BackUpFirstChosen() const { return backUpFirstChosen_; }
  // A Team that still needs the person, which they chose to open first: "" for none. The page
  // opens it.
  std::string const& TeamChosen() const { return teamChosen_; }
  bool TeamIsCurrent() const { return teamChosen_ == networkId_; }
  // They chose to take everything out first: the page opens where that is done.
  bool TakeOutChosen() const { return takeOutChosen_; }

 private:
  explicit DeleteAccountSheet(SdkHost& sdk) : sdk_(sdk) {}
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  void LoadNetworkName();
  void ApplyName(rows::FieldState state, std::string const& name);
  void UpdateGate();
  // `anyway`: without the sign-ins at other companies that still stand
  void Submit(bool anyway = false);
  // the deletion itself, once those have their answer
  void Delete();
  void OpenSignIns();
  // the subscriptions' warning: the sdk's controller, opened with the sheet
  void OpenSubscriptions();
  void CloseSubscriptions();
  void ApplySubscriptions(urnet::AccountDeletionSnapshot const& snapshot);
  void ApplyStorage(urnet::AccountDeletionSnapshot const& snapshot);
  void ApplyTeams(urnet::AccountDeletionSnapshot const& snapshot);
  void OpenCancelPage(std::string store);
  // `failureKey`: the line for a page that was not made (OpenCancelPage)
  winrt::fire_and_forget LaunchCancelPage(std::string url, std::string failureKey);

  SdkHost& sdk_;
  // Empty until a fresh read of THIS session's network name lands. The gate
  // fails closed on empty, so an unresolved name can never arm the primary.
  std::string networkName_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock nameText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox confirmBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock errorText_{nullptr};
  bool deleting_ = false;
  // the network the sheet opened over
  std::string networkId_;
  bool backUpFirstChosen_ = false;
  std::string teamChosen_;
  bool takeOutChosen_ = false;
  bool canTakeOut_ = false;
  // the sdk's AccountDeletionViewController and its listener while the sheet shows
  std::optional<urnet::AccountDeletionViewController> deletionVc_;
  std::optional<urnet::Sub> deletionSub_;
  // the controller checks: the primary waits
  bool checking_ = false;
  // a cancel page is on its way
  bool openingPage_ = false;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel storagePanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel teamsPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel subscriptionPanel_{nullptr};
  // the sign-ins at other companies, which the deletion ends first
  winrt::Microsoft::UI::Xaml::Controls::Border signInsPlace_{nullptr};
  std::shared_ptr<sidecar::account::AccountSignInsPart> signIns_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock pageError_{nullptr};
};

// ---- Release notes (the App version row in About) --------------------------
//
// The release note the app bundles (Assets/ReleaseNotes.json beside the exe,
// generated by the localization store; ReleaseNotes.h reads it), as every app
// shows it (the store's README, "Release notes"): titled release_notes, the
// note's title, the running build's version with the note's date (MetaLine;
// owner 2026-11-19), its intro, then each section's heading over its bullets,
// in the UI language or en and in that language's direction. Read-only, so its
// Close button is its one control.
class ReleaseNotesSheet : public std::enable_shared_from_this<ReleaseNotesSheet> {
 public:
  // The bundled note, read once (UI thread); null when the file is missing or
  // is not the note's shape, and the App version row then opens nothing.
  static releasenotes::Note const* Bundled();

  // `version` is the running build's version, exactly the string the App
  // version row that opens the sheet shows.
  static std::shared_ptr<ReleaseNotesSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, releasenotes::Note const& note,
      std::string const& version);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }

 private:
  ReleaseNotesSheet() = default;
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root, releasenotes::Note const& note,
             std::string const& version);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
};

}  // namespace urnw
