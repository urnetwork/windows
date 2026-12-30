// SPDX-License-Identifier: MPL-2.0
// the project compiles with /Yu"pch.h" (App.vcxproj), so every translation unit
// must include it first
#include "pch.h"

#include "Top200ClaimSheet.h"

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include <chrono>
#include <utility>

#include "BittensorKeyViews.h"  // the funds disclaimer
#include "BittensorWalletFlow.h"
#include "DialogDismiss.h"
#include "Localization.h"
#include "Log.h"
#include "PageContext.h"
#include "SheetFit.h"
#include "Strings.h"
#include "Theme.h"
#include "Top200Claim.h"
#include "UrColors.h"
#include "UrComponents.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Media;
using namespace urnw::pages;

namespace urnw {
namespace {

void ShowWhen(FrameworkElement const& element, bool shown) {
  element.Visibility(shown ? Visibility::Visible : Visibility::Collapsed);
}

}  // namespace

hstring Top200ClaimWords(std::string_view id, top200claim::Snapshot const& snapshot) {
  const top200claim::Text text = top200claim::TextFor(id, snapshot);
  if (text.empty()) return hstring{};
  switch (text.arg) {
    case top200claim::Arg::None:
      return Loc(text.key);
    case top200claim::Arg::Date:
      return hstring{Format(text.key, sheetparts::DateTimeText(snapshot.dateMillis))};
    case top200claim::Arg::Amount:
      return hstring{Format(text.key, Widen(snapshot.amountText))};
    case top200claim::Arg::Convert:
      return hstring{Format(text.key, Widen(snapshot.soldText), Widen(snapshot.receivedText),
                            Widen(snapshot.amountText))};
    case top200claim::Arg::Progress:
      return hstring{Format(text.key, snapshot.ready, snapshot.chosen)};
    case top200claim::Arg::Bound:
      return hstring{Plural(text.key, snapshot.bound)};
    case top200claim::Arg::StillToUpdate:
      return hstring{Plural(text.key, snapshot.stillToUpdate)};
    case top200claim::Arg::DeviceDate:
      return hstring{Format(text.key, sheetparts::DateTimeText(snapshot.deviceDateMillis))};
  }
  return hstring{};
}

std::shared_ptr<Top200ClaimSheet> Top200ClaimSheet::Create(
    XamlRoot const& root, winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue) {
  auto sheet = std::shared_ptr<Top200ClaimSheet>(new Top200ClaimSheet(queue));
  sheet->Build(root);
  return sheet;
}

void Top200ClaimSheet::Build(XamlRoot const& root) {
  dialog_ = ContentDialog();
  dialog_.XamlRoot(root);
  dialog_.Background(colors::SheetBrush());
  theme::Track(dialog_);
  // Esc goes back from the question first; a click outside closes at once
  dismiss::Dismissal dismissal;
  dismissal.close = [weak = weak_from_this()] {
    if (auto self = weak.lock()) self->CloseNow();
  };
  dismissal.stepBack = [weak = weak_from_this()] {
    auto self = weak.lock();
    return self && self->StepBack();
  };
  dismiss::CloseOnDismiss(dialog_, std::move(dismissal));
  dialog_.Title(LocBox("top200"));

  StackPanel content;
  content.Spacing(16);
  content.MinWidth(sheetfit::Width(root, 420));
  content.MaxWidth(sheetfit::Width(root, 520));

  // the claim before its first answer, in the box it settles in
  skeleton_ = StackPanel();
  skeleton_.Spacing(8);
  skeleton_.Children().Append(kit::MakeSkeletonText(L"Claim your spot", 16));
  skeleton_.Children().Append(kit::MakeSkeletonText(L"One tap claims a spot for your whole network, and", 13));
  skeleton_.Children().Append(kit::MakeSkeletonText(L"the rest of your devices keep earning", 13));
  skeleton_.Children().Append(kit::MakeSkeletonText(L"Claim your spot now", 28));
  content.Children().Append(skeleton_);

  BuildClaim();
  content.Children().Append(claim_);
  BuildLeave();
  content.Children().Append(leave_);

  // once, under whichever step shows
  disclaimer_ = StackPanel();
  disclaimer_.Visibility(Visibility::Collapsed);
  content.Children().Append(disclaimer_);

  ScrollViewer scroll;
  scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
  scroll.HorizontalScrollBarVisibility(ScrollBarVisibility::Disabled);
  scroll.MaxHeight(sheetfit::Height(root, 640));
  scroll.Content(content);
  dialog_.Content(scroll);

  // Cancel and Esc go back from the question to the claim, and close from it
  dialog_.Closing([weak = weak_from_this()](ContentDialog const&, ContentDialogClosingEventArgs const& args) {
    auto self = weak.lock();
    if (self && !self->forceClose_ && self->StepBack()) args.Cancel(true);
  });
  dialog_.Closed([weak = weak_from_this()](ContentDialog const&, ContentDialogClosedEventArgs const&) {
    auto self = weak.lock();
    if (!self) return;
    self->closed_ = true;
    if (self->copiedTimer_) self->copiedTimer_.Stop();
  });

  copiedTimer_ = queue_.CreateTimer();
  copiedTimer_.Interval(std::chrono::seconds(2));
  copiedTimer_.IsRepeating(false);
  copiedTimer_.Tick([weak = weak_from_this()](auto const&, auto const&) {
    auto self = weak.lock();
    if (!self) return;
    self->copied_ = false;
    self->DrawAction();
  });

  Refresh();
}

void Top200ClaimSheet::BuildClaim() {
  claim_ = StackPanel();
  claim_.Spacing(12);
  auto children = claim_.Children();

  title_ = sheetparts::MakeText(15, colors::TextBrush(), /*title=*/true);
  // the claim goes on by itself while the sheet shows: say so
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetLiveSetting(
      title_, winrt::Microsoft::UI::Xaml::Automation::Peers::AutomationLiveSetting::Polite);
  children.Append(title_);
  body_ = sheetparts::MakeText(13, colors::TextBrush());
  children.Append(body_);
  detail_ = sheetparts::MakeText(13, colors::MutedBrush());
  children.Append(detail_);
  warningText_ = sheetparts::MakeText(13, colors::TextBrush());
  warning_ = sheetparts::MakeWarning(warningText_);
  children.Append(warning_);
  stillToUpdate_ = sheetparts::MakeText(13, colors::MutedBrush());
  children.Append(stillToUpdate_);

  // the address a text names, whole, since TAO is sent to it
  addressPanel_ = StackPanel();
  addressPanel_.Spacing(8);
  addressText_ = sheetparts::MakeText(13, colors::TextBrush());
  addressText_.FontFamily(FontFamily(L"Consolas"));
  addressText_.IsTextSelectionEnabled(true);
  addressPanel_.Children().Append(addressText_);
  addressPanel_.Children().Append(sheetparts::MakeGlyphLink(
      sheetparts::kCopyGlyph, Loc("crypto_invoice_copy_address"), [weak = weak_from_this()] {
        auto self = weak.lock();
        if (self && self->snapshot_) sheetparts::CopyPlain(self->snapshot_->addressText);
      }));
  children.Append(addressPanel_);

  // the btcli command, to select or to copy with the button
  commandText_ = sheetparts::MakeText(12, colors::TextBrush());
  commandText_.FontFamily(FontFamily(L"Consolas"));
  commandText_.IsTextSelectionEnabled(true);
  commandBox_ = Border();
  commandBox_.Background(colors::SheetCardBrush());
  commandBox_.CornerRadius(CornerRadiusHelper::FromUniformRadius(8));
  commandBox_.Padding(Thickness{urnw::kit::kPaneInset, 8, urnw::kit::kPaneInset, 8});
  commandBox_.Child(commandText_);
  children.Append(commandBox_);

  guideLink_ = sheetparts::MakeGlyphLink(sheetparts::kOpenGlyph, Loc("learn_more"),
                                         [weak = weak_from_this()] {
                                           auto self = weak.lock();
                                           if (self && self->snapshot_) {
                                             sheetparts::OpenHttps(self->snapshot_->guideUrl);
                                           }
                                         });
  children.Append(guideLink_);

  walletWaitingText_ = sheetparts::MakeText(13, colors::MutedBrush());
  walletRow_ = sheetparts::MakeWaiting(walletWaitingText_);
  children.Append(walletRow_);
  walletFailureText_ = sheetparts::MakeText(13, colors::DangerBrush());
  children.Append(walletFailureText_);

  action_ = sheetparts::MakeBusyButton(sheetparts::ButtonKind::Main, [weak = weak_from_this()] {
    if (auto self = weak.lock()) self->OnAction();
  });
  children.Append(action_.button);

  // this device's own place, apart from the network's claim
  device_ = StackPanel();
  device_.Spacing(8);
  Border line;
  line.Height(1);
  line.Background(colors::BorderBrush());
  line.Margin(Thickness{0, 4, 0, 4});
  device_.Children().Append(line);
  deviceText_ = sheetparts::MakeText(13, colors::TextBrush());
  device_.Children().Append(deviceText_);
  leaveLink_ = sheetparts::MakeGlyphLink(sheetparts::kLeaveGlyph, Loc("top200_claim_leave"),
                                         [weak = weak_from_this()] {
                                           if (auto self = weak.lock()) self->OnDeviceAction();
                                         });
  device_.Children().Append(leaveLink_);
  rejoinLink_ = sheetparts::MakeGlyphLink(sheetparts::kRejoinGlyph, Loc("top200_claim_rejoin"),
                                          [weak = weak_from_this()] {
                                            if (auto self = weak.lock()) self->OnDeviceAction();
                                          });
  device_.Children().Append(rejoinLink_);
  children.Append(device_);
}

void Top200ClaimSheet::BuildLeave() {
  leave_ = StackPanel();
  leave_.Spacing(12);
  leave_.Visibility(Visibility::Collapsed);
  auto question = sheetparts::MakeText(15, colors::TextBrush(), /*title=*/true);
  question.Text(Loc("top200_claim_leave_title"));
  leave_.Children().Append(question);
  leaveBody_ = sheetparts::MakeText(13, colors::TextBrush());
  leave_.Children().Append(leaveBody_);
  leaveConfirm_ = sheetparts::MakeBusyButton(sheetparts::ButtonKind::Danger, [weak = weak_from_this()] {
    if (auto self = weak.lock()) self->ConfirmLeave();
  });
  sheetparts::SetBusyButton(leaveConfirm_, Loc("top200_claim_leave_confirm"), /*enabled=*/true,
                            /*busy=*/false);
  leave_.Children().Append(leaveConfirm_.button);
}

bool Top200ClaimSheet::StepBack() {
  if (!leaving_) return false;
  leaving_ = false;
  Draw();
  return true;
}

void Top200ClaimSheet::Refresh() {
  if (closed_) return;
  snapshot_ = Top200Claim::Shared().Snapshot();
  Draw();
}

void Top200ClaimSheet::SetWalletLine(hstring const& waiting, hstring const& failure) {
  walletWaiting_ = waiting;
  walletFailure_ = failure;
  if (!closed_) Draw();
}

void Top200ClaimSheet::CloseNow() {
  if (closed_) return;
  forceClose_ = true;
  dialog_.Hide();
}

void Top200ClaimSheet::Draw() {
  const bool loaded = snapshot_ && snapshot_->loaded;
  // what leaving asks about went on without the user: back to the claim
  if (!loaded || top200claim::DeviceActionFor(snapshot_->deviceAction) != top200claim::DeviceAction::Leave) {
    leaving_ = false;
  }
  ShowWhen(skeleton_, !loaded);
  ShowWhen(claim_, loaded && !leaving_);
  ShowWhen(leave_, leaving_);
  dialog_.CloseButtonText(Loc(leaving_ ? "cancel" : "close"));

  // redrawn only when it changes, so it is read out once
  const std::string disclaimer = snapshot_ ? snapshot_->fundsDisclaimer : std::string();
  if (disclaimer != disclaimerId_) {
    disclaimerId_ = disclaimer;
    btkeyviews::ShowFundsDisclaimer(disclaimer_, disclaimer, /*boxed=*/true);
  }
  if (!loaded) return;

  top200claim::Snapshot const& now = *snapshot_;
  kit::SetTextOrCollapse(leaveBody_, Top200ClaimWords(top200claim::kLeaveBodyKey, now));
  kit::SetTextOrCollapse(title_, Top200ClaimWords(now.titleId, now));
  kit::SetTextOrCollapse(body_, Top200ClaimWords(now.bodyId, now));
  kit::SetTextOrCollapse(detail_, Top200ClaimWords(now.detailId, now));
  const hstring warning = Top200ClaimWords(now.warningId, now);
  warningText_.Text(warning);
  ShowWhen(warning_, !warning.empty());
  kit::SetTextOrCollapse(stillToUpdate_, Top200ClaimWords(top200claim::kStillToUpdateKey, now));
  addressText_.Text(H(now.addressText));
  ShowWhen(addressPanel_, !now.addressText.empty());
  commandText_.Text(H(now.walletCommand));
  ShowWhen(commandBox_, !now.walletCommand.empty());
  ShowWhen(guideLink_, !now.guideUrl.empty());
  const bool wallet = top200claim::ActionFor(now.action) == top200claim::Action::SignInWallet;
  walletWaitingText_.Text(walletWaiting_);
  ShowWhen(walletRow_, wallet && !walletWaiting_.empty());
  kit::SetTextOrCollapse(walletFailureText_, wallet ? walletFailure_ : hstring{});
  DrawAction();
  DrawDevice();
}

void Top200ClaimSheet::DrawAction() {
  if (closed_ || !snapshot_) return;
  const top200claim::Action action = top200claim::ActionFor(snapshot_->action);
  hstring words;
  if (action == top200claim::Action::CopyCommand && copied_) {
    words = Loc("copied");
  } else if (action != top200claim::Action::None) {
    words = Top200ClaimWords(snapshot_->actionLabelId, *snapshot_);
  }
  sheetparts::SetBusyButton(action_, words, top200claim::ActionWorks(*snapshot_), snapshot_->busy);
}

void Top200ClaimSheet::DrawDevice() {
  top200claim::Snapshot const& now = *snapshot_;
  const hstring text = Top200ClaimWords(now.deviceTextId, now);
  deviceText_.Text(text);
  ShowWhen(device_, !text.empty());
  const top200claim::DeviceAction action = top200claim::DeviceActionFor(now.deviceAction);
  ShowWhen(leaveLink_, action == top200claim::DeviceAction::Leave);
  ShowWhen(rejoinLink_, action == top200claim::DeviceAction::Rejoin);
  leaveLink_.IsEnabled(!now.deviceBusy);
  rejoinLink_.IsEnabled(!now.deviceBusy);
}

void Top200ClaimSheet::OnAction() {
  const auto now = Top200Claim::Shared().Snapshot();
  // the claim went on since this was drawn: the button acts on what was read
  if (!now || !snapshot_ || !top200claim::SameWords(*snapshot_, *now)) {
    Refresh();
    return;
  }
  switch (top200claim::ActionFor(now->action)) {
    case top200claim::Action::Tap:
      Top200Claim::Shared().Tap();
      Refresh();
      return;
    case top200claim::Action::SetUpPayouts:
      GoTo(Next::SetUpPayouts);
      return;
    case top200claim::Action::SeeBoard:
      GoTo(Next::SeeBoard);
      return;
    case top200claim::Action::SignInWallet:
      if (!bittensor::kBridgeSignsFleet) {
        // the page would refuse: say so here, with no browser opened
        SetWalletLine(hstring{}, Loc(bittensor::kFleetUnavailableKey));
        return;
      }
      GoTo(Next::SignInWallet);
      return;
    case top200claim::Action::CopyCommand:
      CopyCommand();
      return;
    case top200claim::Action::None:
      return;
  }
}

void Top200ClaimSheet::OnDeviceAction() {
  if (!snapshot_) return;
  switch (top200claim::DeviceActionFor(snapshot_->deviceAction)) {
    case top200claim::DeviceAction::Leave:
      leaving_ = true;
      Draw();
      return;
    case top200claim::DeviceAction::Rejoin:
      Top200Claim::Shared().Rejoin();
      Refresh();
      return;
    case top200claim::DeviceAction::None:
      return;
  }
}

void Top200ClaimSheet::ConfirmLeave() {
  if (!leaving_) return;
  leaving_ = false;
  Top200Claim::Shared().Leave();
  Refresh();
}

void Top200ClaimSheet::GoTo(Next next) {
  next_ = next;
  CloseNow();
}

void Top200ClaimSheet::CopyCommand() {
  if (!snapshot_ || !sheetparts::CopyPlain(snapshot_->walletCommand)) return;
  copied_ = true;
  copiedTimer_.Stop();
  copiedTimer_.Start();
  DrawAction();
}

}  // namespace urnw
