// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "PlanChangeSheet.h"

#include <string>
#include <string_view>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Windows.System.h>

#include "Localization.h"
#include "Log.h"
#include "SettingsSheets.h"  // rows::MakeSheet, the brand's dialog
#include "SheetFit.h"
#include "Strings.h"
#include "SubscriptionStateSdk.h"
#include "SubscriptionStateText.h"  // the date and the price in the reader's locale
#include "UrColors.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;

// Captures as in SettingsSheets.cpp: the handlers and the sdk's listener hold
// the sheet weakly, and the listener marshals onto the dialog's queue first.

namespace urnw {
namespace {

namespace automation = winrt::Microsoft::UI::Xaml::Automation;

hstring Loc(std::string_view key) { return hstring{Localized(key)}; }

// {amount}, as the plan card's trial line writes a price
std::wstring AmountText(planchange::Amount const& amount) {
  return substate::TrialPriceText(substate::TrialStatusView{.hasPrice = true,
                                                            .priceAmountMicros = amount.amountMicros,
                                                            .priceCurrency = amount.currency});
}

std::wstring LineText(planchange::Line const& line) {
  try {
    // the year's end takes the date and then the price, the others the amount
    return line.endTimeMillis
               ? Format(line.key, substate::TrialEndDateText(*line.endTimeMillis), AmountText(line.amount))
               : Format(line.key, AmountText(line.amount));
  } catch (...) {
    // a translation whose placeholders do not parse
    return Localized(line.key);
  }
}

}  // namespace

std::shared_ptr<PlanChangeSheet> PlanChangeSheet::Create(XamlRoot const& root, SdkHost& sdk) {
  auto sheet = std::shared_ptr<PlanChangeSheet>(new PlanChangeSheet(sdk));
  sheet->Build(root);
  sheet->Open();
  return sheet;
}

PlanChangeSheet::~PlanChangeSheet() {
  // the listener goes first; then the controller drops an answer in flight
  sub_.reset();
  if (controller_) {
    try {
      controller_->close();
    } catch (std::exception const& e) {
      LogWarn("plan change: the controller did not close: {}", e.what());
    }
  }
  controller_.reset();
}

void PlanChangeSheet::Build(XamlRoot const& root) {
  dialog_ = rows::MakeSheet(root, Loc(planchange::kTitleKey));
  dialog_.CloseButtonText(Loc("cancel"));
  dialog_.DefaultButton(ContentDialogButton::Primary);
  automation::AutomationProperties::SetAutomationId(dialog_, L"acceptance.plan-change");

  StackPanel content;
  content.MinWidth(sheetfit::Width(root, 360));
  content.MaxWidth(440);
  content.Spacing(12);

  lines_ = StackPanel();
  lines_.Spacing(8);
  content.Children().Append(lines_);

  ring_ = ProgressRing();
  ring_.Width(24);
  ring_.Height(24);
  content.Children().Append(ring_);

  message_ = TextBlock();
  message_.FontSize(14);
  message_.TextWrapping(TextWrapping::Wrap);
  message_.Foreground(colors::TextBrush());
  automation::AutomationProperties::SetAutomationId(message_, L"acceptance.plan-change.message");
  // what happened to the payment is read out as it comes
  automation::AutomationProperties::SetLiveSetting(message_, automation::Peers::AutomationLiveSetting::Polite);
  content.Children().Append(message_);

  dialog_.Content(content);
  dialog_.PrimaryButtonClick(
      [weak = weak_from_this()](auto const&, ContentDialogButtonClickEventArgs const& args) {
        args.Cancel(true);  // the state decides when the sheet closes
        if (auto self = weak.lock()) self->RunCommand();
      });
  Render();
}

void PlanChangeSheet::Open() {
  if (!sdk_.apiReady() || !sdk_.IsLoggedIn()) {
    planchange::PlanChangeView failed;
    failed.phase = std::string(planchange::kPhaseLoadFailed);
    failed.messageKey = std::string(planchange::kMessageNotStarted);
    Apply(std::move(failed));
    return;
  }
  auto queue = dialog_.DispatcherQueue();
  controller_.emplace(urnet::newPlanChangeViewController(sdk_.api()));
  sub_.emplace(controller_->addPlanChangeListener([queue, weak = weak_from_this()] {
    // any thread, the one of the call that changed it included: only marshal
    queue.TryEnqueue([weak] {
      auto self = weak.lock();
      if (!self || !self->controller_) return;
      try {
        self->Apply(substate::PlanChangeFromSdk(self->controller_->getState()));
      } catch (std::exception const& e) {
        LogWarn("plan change: the state did not read: {}", e.what());
      }
    });
  }));
  controller_->open();
}

void PlanChangeSheet::Apply(planchange::PlanChangeView view) {
  if (left_ != planchange::Leave::Stay) return;
  const bool confirm = planchange::OpensConfirmation(view_, view);
  view_ = std::move(view);
  Render();
  left_ = planchange::LeaveFor(view_);
  if (left_ != planchange::Leave::Stay) {
    LogInfo("plan change: {}", view_.phase);
    dialog_.Hide();
    return;
  }
  // the bank's page, once; the button opens it again
  if (confirm) OpenConfirmation();
}

void PlanChangeSheet::Render() {
  lines_.Children().Clear();
  bool first = true;
  for (planchange::Line const& line : planchange::LinesFor(view_)) {
    TextBlock text;
    text.Text(hstring{LineText(line)});
    text.TextWrapping(TextWrapping::Wrap);
    text.FontSize(first ? 20 : 14);
    if (first) text.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    text.Foreground(first ? colors::TextBrush() : colors::MutedBrush());
    lines_.Children().Append(text);
    first = false;
  }
  lines_.Visibility(first ? Visibility::Collapsed : Visibility::Visible);

  const bool busy = planchange::Busy(view_);
  ring_.IsActive(busy);
  ring_.Visibility(busy ? Visibility::Visible : Visibility::Collapsed);

  const std::string messageKey = planchange::MessageKeyFor(view_);
  message_.Text(messageKey.empty() ? hstring{} : Loc(messageKey));
  message_.Visibility(messageKey.empty() ? Visibility::Collapsed : Visibility::Visible);

  switch (planchange::CommandFor(view_)) {
    case planchange::Command::Pay:
    case planchange::Command::Confirm:
      // the amount of today, which is what it charges
      dialog_.PrimaryButtonText(hstring{LineText(planchange::Line{planchange::kPayKey, *view_.amountDue, std::nullopt})});
      break;
    case planchange::Command::TryAgain:
      dialog_.PrimaryButtonText(Loc(planchange::kTryAgainKey));
      break;
    case planchange::Command::None:
      dialog_.PrimaryButtonText(hstring{});
      break;
  }
  dialog_.IsPrimaryButtonEnabled(planchange::CommandEnabled(view_));
}

void PlanChangeSheet::RunCommand() {
  if (!planchange::CommandEnabled(view_)) return;
  switch (planchange::CommandFor(view_)) {
    case planchange::Command::Pay:
      if (controller_) controller_->pay();
      return;
    case planchange::Command::Confirm:
      OpenConfirmation();
      return;
    case planchange::Command::TryAgain:
      if (controller_) {
        controller_->open();
      } else {
        Open();
      }
      return;
    case planchange::Command::None:
      return;
  }
}

winrt::fire_and_forget PlanChangeSheet::OpenConfirmation() {
  const std::string url = view_.confirmUrl;
  if (url.empty()) co_return;
  bool launched = false;
  try {
    launched = co_await winrt::Windows::System::Launcher::LaunchUriAsync(
        winrt::Windows::Foundation::Uri(winrt::to_hstring(url)));
  } catch (...) {
    launched = false;
  }
  // the button opens it again
  if (!launched) LogWarn("plan change: the bank's page did not open");
}

}  // namespace urnw
