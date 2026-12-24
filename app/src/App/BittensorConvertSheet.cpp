// SPDX-License-Identifier: MPL-2.0
// the project compiles with /Yu"pch.h" (App.vcxproj), so every translation unit
// must include it first
#include "pch.h"

#include "BittensorConvertSheet.h"

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "BittensorKeyStore.h"
#include "BittensorKeyViews.h"  // the funds disclaimer
#include "DialogDismiss.h"
#include "Localization.h"
#include "Log.h"
#include "PageContext.h"
#include "SheetFit.h"
#include "Strings.h"
#include "Theme.h"
#include "UrColors.h"
#include "UrComponents.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Media;
using namespace urnw::pages;

namespace urnw {
namespace {

// One of the snapshot's texts with its value in it, "" for nothing to draw.
hstring Words(std::string_view id, btconvert::Snapshot const& snapshot) {
  const btconvert::Text text = btconvert::TextFor(id, snapshot);
  if (text.empty()) return hstring{};
  switch (text.arg) {
    case btconvert::Arg::None:
      return Loc(text.key);
    case btconvert::Arg::Fee:
      return hstring{Format(text.key, Widen(snapshot.feeText))};
    case btconvert::Arg::Remainder:
      return hstring{Format(text.key, Widen(snapshot.remainderText))};
    case btconvert::Arg::Error:
      return hstring{Format(text.key, Widen(snapshot.errorText))};
    case btconvert::Arg::Converted:
      return hstring{Format(text.key, Widen(snapshot.soldText), Widen(snapshot.receivedText))};
  }
  return hstring{};
}

}  // namespace

std::shared_ptr<BittensorConvertSheet> BittensorConvertSheet::Create(
    XamlRoot const& root, winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue,
    urnet::NetworkSpace const& space) {
  auto sheet = std::shared_ptr<BittensorConvertSheet>(new BittensorConvertSheet());
  if (!sheet->Open(queue, space)) return nullptr;
  sheet->Build(root);
  return sheet;
}

BittensorConvertSheet::~BittensorConvertSheet() { CloseController(); }

bool BittensorConvertSheet::Open(winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue,
                                 urnet::NetworkSpace const& space) {
  try {
    urnet::BittensorConvertViewController controller = NewBittensorConvertController(space);
    if (!controller) {
      LogError("convert: the sdk opened no controller");
      return false;
    }
    controller_.emplace(std::move(controller));
    // on an sdk thread: only the hop, and a closed sheet is simply gone
    SetBittensorConvertListener([queue, weak = weak_from_this()] {
      queue.TryEnqueue([weak] {
        if (auto self = weak.lock()) self->Refresh();
      });
    });
    sub_.emplace(ListenToBittensorConvert(*controller_));
  } catch (std::exception const& e) {
    LogError("convert: the controller could not be opened: {}", e.what());
    CloseController();
    return false;
  }
  return true;
}

void BittensorConvertSheet::CloseController() {
  if (!controller_) return;
  SetBittensorConvertListener(nullptr);
  sub_.reset();  // unsubscribes, before the controller closes
  try {
    // a conversion already sent goes on; the next sheet picks it up
    controller_->close();
  } catch (std::exception const& e) {
    LogWarn("convert: closing the controller failed: {}", e.what());
  }
  controller_.reset();
}

void BittensorConvertSheet::Build(XamlRoot const& root) {
  dialog_ = ContentDialog();
  dialog_.XamlRoot(root);
  dialog_.Background(colors::SheetBrush());
  theme::Track(dialog_);
  dismiss::CloseOnDismiss(dialog_);
  dialog_.Title(LocBox("bittensor_convert_action"));
  dialog_.CloseButtonText(Loc("close"));

  StackPanel content;
  content.Spacing(12);
  content.MinWidth(sheetfit::Width(root, 420));
  content.MaxWidth(sheetfit::Width(root, 520));
  auto children = content.Children();

  title_ = sheetparts::MakeText(16, colors::TextBrush(), /*semibold=*/true);
  // the conversion goes on by itself while the sheet shows: say so
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetLiveSetting(
      title_, winrt::Microsoft::UI::Xaml::Automation::Peers::AutomationLiveSetting::Polite);
  children.Append(title_);
  body_ = sheetparts::MakeText(13, colors::TextBrush());
  children.Append(body_);
  BuildForm();
  children.Append(form_);
  error_ = sheetparts::MakeText(13, colors::DangerBrush());
  children.Append(error_);
  action_ = sheetparts::MakeBusyButton(sheetparts::ButtonKind::Main, [weak = weak_from_this()] {
    if (auto self = weak.lock()) self->OnAction();
  });
  children.Append(action_.button);
  disclaimer_ = StackPanel();
  disclaimer_.Visibility(Visibility::Collapsed);
  children.Append(disclaimer_);

  ScrollViewer scroll;
  scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
  scroll.HorizontalScrollBarVisibility(ScrollBarVisibility::Disabled);
  scroll.MaxHeight(sheetfit::Height(root, 640));
  scroll.Content(content);
  dialog_.Content(scroll);

  dialog_.Closed([weak = weak_from_this()](ContentDialog const&, ContentDialogClosedEventArgs const&) {
    auto self = weak.lock();
    if (!self) return;
    self->closed_ = true;
    self->CloseController();
  });

  Refresh();
}

void BittensorConvertSheet::BuildForm() {
  form_ = StackPanel();
  form_.Spacing(10);
  auto children = form_.Children();

  balance_ = MakeFigure(Loc("bittensor_convert_balance"));
  children.Append(balance_.row);
  taoBalance_ = sheetparts::MakeText(12, colors::MutedBrush());
  taoBalance_.HorizontalAlignment(HorizontalAlignment::Right);
  children.Append(taoBalance_);

  Grid amount;
  amount.ColumnSpacing(8);
  amount.ColumnDefinitions().Append(ColumnDefinition());
  ColumnDefinition fit;
  fit.Width(GridLengthHelper::Auto());
  amount.ColumnDefinitions().Append(fit);
  amountBox_ = TextBox();
  amountBox_.Header(LocBox("amount"));
  amountBox_.IsSpellCheckEnabled(false);
  amountBox_.IsTextPredictionEnabled(false);
  winrt::Microsoft::UI::Xaml::Input::InputScope scope;
  winrt::Microsoft::UI::Xaml::Input::InputScopeName number;
  number.NameValue(winrt::Microsoft::UI::Xaml::Input::InputScopeNameValue::Number);
  scope.Names().Append(number);
  amountBox_.InputScope(scope);
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(amountBox_, Loc("amount"));
  amountBox_.TextChanged([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->OnAmountTyped();
  });
  Grid::SetColumn(amountBox_, 0);
  amount.Children().Append(amountBox_);
  maxButton_ = Button();
  maxButton_.Content(LocBox("bittensor_convert_max"));
  maxButton_.VerticalAlignment(VerticalAlignment::Bottom);
  maxButton_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->OnUseMax();
  });
  Grid::SetColumn(maxButton_, 1);
  amount.Children().Append(maxButton_);
  children.Append(amount);

  receive_ = MakeFigure(Loc("bittensor_convert_receive"));
  children.Append(receive_.row);
  minimum_ = MakeFigure(Loc("bittensor_convert_minimum"));
  children.Append(minimum_.row);
  fee_ = MakeFigure(Loc("bittensor_convert_fee"));
  children.Append(fee_.row);
  price_ = MakeFigure(Loc("bittensor_convert_price"));
  children.Append(price_.row);
  feeNote_ = sheetparts::MakeText(12, colors::MutedBrush());
  children.Append(feeNote_);
  remainderNote_ = sheetparts::MakeText(12, colors::MutedBrush());
  children.Append(remainderNote_);
}

BittensorConvertSheet::FigureRow BittensorConvertSheet::MakeFigure(hstring const& label) {
  FigureRow out;
  out.row = Grid();
  out.row.ColumnSpacing(12);
  out.row.ColumnDefinitions().Append(ColumnDefinition());
  ColumnDefinition fit;
  fit.Width(GridLengthHelper::Auto());
  out.row.ColumnDefinitions().Append(fit);
  auto name = sheetparts::MakeText(13, colors::MutedBrush());
  name.Text(label);
  Grid::SetColumn(name, 0);
  out.row.Children().Append(name);
  out.value = sheetparts::MakeText(13, colors::TextBrush());
  Grid::SetColumn(out.value, 1);
  out.row.Children().Append(out.value);
  // the value's own box, so the row opens at the size it settles in
  out.placeholder = kit::MakeSkeletonText(L"0.000000 SN25", 13);
  Grid::SetColumn(out.placeholder, 1);
  out.row.Children().Append(out.placeholder);
  return out;
}

void BittensorConvertSheet::SetFigure(FigureRow const& row, btconvert::Figure figure,
                                      std::string const& text) {
  row.row.Visibility(figure == btconvert::Figure::Hidden ? Visibility::Collapsed : Visibility::Visible);
  row.value.Text(H(text));
  row.value.Visibility(figure == btconvert::Figure::Shown ? Visibility::Visible : Visibility::Collapsed);
  row.placeholder.Visibility(figure == btconvert::Figure::Placeholder ? Visibility::Visible
                                                                      : Visibility::Collapsed);
}

void BittensorConvertSheet::Refresh() {
  if (closed_ || !controller_) return;
  try {
    const auto snapshot = controller_->getSnapshot();
    if (!snapshot) return;
    snapshot_ = btconvert::From(*snapshot);
  } catch (std::exception const& e) {
    LogWarn("convert: reading the snapshot failed: {}", e.what());
    return;
  }
  btconvert::Snapshot const& now = snapshot_;
  kit::SetTextOrCollapse(title_, Words(now.titleId, now));
  kit::SetTextOrCollapse(body_, Words(now.bodyId, now));

  form_.Visibility(btconvert::ShowsForm(now) ? Visibility::Visible : Visibility::Collapsed);
  // the user's typing stays: only the sdk's own amount replaces the field's
  if (const auto text = field_.Read(now)) amountBox_.Text(H(*text));
  amountBox_.IsEnabled(now.canEdit);
  maxButton_.IsEnabled(now.canUseMax);
  SetFigure(balance_, btconvert::BalanceFigure(now), now.balanceText);
  kit::SetTextOrCollapse(taoBalance_, H(now.taoBalanceText));
  SetFigure(receive_, btconvert::EstimateFigure(now.receiveText, now), now.receiveText);
  SetFigure(minimum_, btconvert::EstimateFigure(now.minimumText, now), now.minimumText);
  SetFigure(fee_, btconvert::EstimateFigure(now.feeText, now), now.feeText);
  SetFigure(price_, btconvert::EstimateFigure(now.priceText, now), now.priceText);
  kit::SetTextOrCollapse(feeNote_, Words(now.feeNoteId, now));
  kit::SetTextOrCollapse(remainderNote_, Words(now.remainderNoteId, now));

  kit::SetTextOrCollapse(error_, Words(now.errorId, now));
  const bool known = btconvert::ActionFor(now.action) != btconvert::Action::None;
  // loading draws the form's own button, disabled, though it has no action yet
  const bool drawn = known || now.screen == btconvert::kScreenLoading;
  sheetparts::SetBusyButton(action_, drawn ? Words(now.actionLabelId, now) : hstring{},
                            known && now.actionEnabled, now.busy);
  // redrawn only when it changes, so it is read out once
  if (now.fundsDisclaimer != disclaimerId_) {
    disclaimerId_ = now.fundsDisclaimer;
    btkeyviews::ShowFundsDisclaimer(disclaimer_, disclaimerId_, /*boxed=*/true);
  }
}

void BittensorConvertSheet::OnAmountTyped() {
  if (closed_ || !controller_) return;
  const auto text = field_.Typed(winrt::to_string(amountBox_.Text()));
  if (!text) return;
  try {
    controller_->setAmount(*text);
  } catch (std::exception const& e) {
    LogWarn("convert: setting the amount failed: {}", e.what());
  }
  // the figures of the amount before are gone at once, and Convert with them
  Refresh();
}

void BittensorConvertSheet::OnUseMax() {
  if (closed_ || !controller_) return;
  try {
    controller_->useMax();
  } catch (std::exception const& e) {
    LogWarn("convert: using the maximum failed: {}", e.what());
  }
  Refresh();
}

void BittensorConvertSheet::OnAction() {
  if (closed_ || !controller_) return;
  try {
    switch (btconvert::ActionFor(snapshot_.action)) {
      case btconvert::Action::Confirm: {
        // an edit the field hasn't told yet is an amount nobody read a price for
        if (const auto text = field_.Typed(winrt::to_string(amountBox_.Text()))) {
          controller_->setAmount(*text);
          break;
        }
        const auto now = controller_->getSnapshot();
        if (!now || !btconvert::ConfirmsDrawn(snapshot_, btconvert::From(*now))) break;
        // once: the button is off before the call, and the sdk ignores a second
        action_.button.IsEnabled(false);
        controller_->confirm();
        break;
      }
      case btconvert::Action::StartOver:
        controller_->startOver();
        break;
      case btconvert::Action::Retry:
        controller_->checkNow();
        break;
      case btconvert::Action::Done:
        CloseNow();
        return;
      case btconvert::Action::None:
        return;
    }
  } catch (std::exception const& e) {
    LogWarn("convert: the button's call failed: {}", e.what());
  }
  Refresh();
}

void BittensorConvertSheet::CheckNow() {
  if (closed_ || !controller_) return;
  try {
    controller_->checkNow();
  } catch (std::exception const& e) {
    LogWarn("convert: checking now failed: {}", e.what());
  }
}

void BittensorConvertSheet::CloseNow() {
  if (!closed_) dialog_.Hide();
}

}  // namespace urnw
