// The Top 200 screen: the one-tap claim of the network's spot, and this
// device's own place in it.
//
// The sdk decides every state (Top200Claim.h, urnet::SnFleetClaimViewController):
// a snapshot names the texts, the one button and this device's row, and the
// sheet draws them (Top200ClaimPresentation.h). Taking this device out asks
// first, as a step of the sheet, since one ContentDialog shows at a time; so
// does whatever leaves the sheet: it closes, and the page goes on with NextStep.
//
// Plain C++ helpers like BittensorKeySheets: every method runs on the UI thread,
// and control handlers capture the sheet weakly.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "SheetParts.h"
#include "Top200ClaimPresentation.h"

namespace urnw {

// One of the snapshot's texts with its value in it, "" for nothing to draw: the
// sheet's and the Earnings tile's.
winrt::hstring Top200ClaimWords(std::string_view id, top200claim::Snapshot const& snapshot);

class Top200ClaimSheet : public std::enable_shared_from_this<Top200ClaimSheet> {
 public:
  static std::shared_ptr<Top200ClaimSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root,
      winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }

  // The claim changed: the snapshot is read and drawn again.
  void Refresh();
  // The wallet's part, which is the page's: what to do in the browser while a
  // signature is waited for, or why there is none. Shown while the snapshot
  // asks for one.
  void SetWalletLine(winrt::hstring const& waiting, winrt::hstring const& failure);
  // Closes from whatever step: the window hides, or the account signs out.
  void CloseNow();

  // What the user chose that leaves the sheet, once it has closed.
  enum class Next { None, SetUpPayouts, SeeBoard, SignInWallet };
  Next NextStep() const { return next_; }

 private:
  explicit Top200ClaimSheet(winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue)
      : queue_(queue) {}

  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  void BuildClaim();
  void BuildLeave();
  // From the question back to the claim; false from the claim.
  bool StepBack();
  void Draw();
  void DrawAction();
  void DrawDevice();
  void OnAction();
  void OnDeviceAction();
  void ConfirmLeave();
  void GoTo(Next next);
  void CopyCommand();

  winrt::Microsoft::UI::Dispatching::DispatcherQueue queue_;
  std::optional<top200claim::Snapshot> snapshot_;
  winrt::hstring walletWaiting_;
  winrt::hstring walletFailure_;
  // Take this device out was chosen: the sheet asks before it does
  bool leaving_ = false;
  bool copied_ = false;
  bool forceClose_ = false;
  bool closed_ = false;
  Next next_ = Next::None;

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer copiedTimer_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel skeleton_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel claim_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel leave_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel disclaimer_{nullptr};
  std::string disclaimerId_;
  // the claim
  winrt::Microsoft::UI::Xaml::Controls::TextBlock title_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock body_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock detail_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock warningText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Border warning_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock stillToUpdate_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel addressPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock addressText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Border commandBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock commandText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton guideLink_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Grid walletRow_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock walletWaitingText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock walletFailureText_{nullptr};
  sheetparts::BusyButton action_;
  // this device
  winrt::Microsoft::UI::Xaml::Controls::StackPanel device_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock deviceText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton leaveLink_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton rejoinLink_{nullptr};
  // Take this device out of the spot?
  winrt::Microsoft::UI::Xaml::Controls::TextBlock leaveBody_{nullptr};
  sheetparts::BusyButton leaveConfirm_;
};

}  // namespace urnw
