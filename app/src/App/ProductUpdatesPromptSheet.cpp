// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "ProductUpdatesPromptSheet.h"

#include <string_view>

#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include "DialogDismiss.h"
#include "Localization.h"
#include "Log.h"
#include "SheetFit.h"  // sheetfit: sheets clamp to the window at open time
#include "Theme.h"
#include "UrColors.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;

// Captures as in WelcomeBackSheet.cpp: the Opened handler captures the sheet
// weakly; the window holds its shared_ptr while the dialog shows.

namespace urnw {
namespace {

namespace automation = winrt::Microsoft::UI::Xaml::Automation;

// A UI string from the shared localization store, by key id (Localization.h).
hstring Loc(std::string_view key) { return hstring{Localized(key)}; }

}  // namespace

std::shared_ptr<ProductUpdatesPromptSheet> ProductUpdatesPromptSheet::Create(
    XamlRoot const& root, std::shared_ptr<ReengageInApp> reengage) {
  auto sheet = std::shared_ptr<ProductUpdatesPromptSheet>(
      new ProductUpdatesPromptSheet(std::move(reengage)));
  sheet->Build(root);
  return sheet;
}

void ProductUpdatesPromptSheet::Build(XamlRoot const& root) {
  dialog_ = ContentDialog();
  dialog_.XamlRoot(root);
  dialog_.Title(winrt::box_value(Loc("product_updates_prompt_title")));
  // Open Settings is the prompt's one step; Not now leaves everything as it is
  dialog_.PrimaryButtonText(Loc("product_updates_prompt_open"));
  dialog_.DefaultButton(ContentDialogButton::Primary);
  dialog_.CloseButtonText(Loc("not_now"));
  dialog_.Background(colors::SheetBrush());
  theme::Track(dialog_);
  dismiss::CloseOnDismiss(dialog_);
  automation::AutomationProperties::SetAutomationId(dialog_, L"acceptance.product-updates.prompt");
  dialog_.Opened([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->OnOpened();
  });

  TextBlock body;
  body.Text(Loc("product_updates_prompt_body"));
  body.FontSize(14);
  body.Foreground(colors::TextBrush());
  body.TextWrapping(TextWrapping::Wrap);
  body.MinWidth(sheetfit::Width(root, 360));
  body.MaxWidth(440);
  dialog_.Content(body);
}

void ProductUpdatesPromptSheet::OnOpened() {
  if (shown_) return;
  shown_ = true;
  if (reengage_) reengage_->ProductUpdatesPromptShown();
  LogInfo("product updates: the prompt showed");
}

ProductUpdatesPromptSheet::Outcome ProductUpdatesPromptSheet::Settle(ContentDialogResult result) {
  if (!shown_) return Outcome::None;
  if (result == ContentDialogResult::Primary) {
    if (reengage_) reengage_->ProductUpdatesPromptOpened();
    LogInfo("product updates: prompt -> Settings");
    return Outcome::OpenSettings;
  }
  if (reengage_) reengage_->ProductUpdatesPromptDismissed();
  LogInfo("product updates: prompt -> closed");
  return Outcome::Dismissed;
}

}  // namespace urnw
