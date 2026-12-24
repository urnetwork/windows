// Change to yearly: the sheet that shows what a monthly card plan pays today
// for a year, and the button that pays it (owner, 2026-12-22). The sdk's
// PlanChangeViewController decides everything; PlanChange.h is what the sheet
// has for its state.
//
// The window keeps the sheet while the dialog shows and reads Left() after it
// closed. A payment that was sent is not taken back when the sheet closes, so
// the balance is read again then.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <optional>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "PlanChange.h"
#include "SdkHost.h"

namespace urnw {

class PlanChangeSheet : public std::enable_shared_from_this<PlanChangeSheet> {
 public:
  static std::shared_ptr<PlanChangeSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk);
  ~PlanChangeSheet();

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }
  // why it closed by itself; Stay when the user closed it
  planchange::Leave Left() const { return left_; }

 private:
  explicit PlanChangeSheet(SdkHost& sdk) : sdk_(sdk) {}
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  // the sdk's controller, opened with the sheet; without one the sheet says
  // that nothing was started
  void Open();
  void Apply(planchange::PlanChangeView view);
  void Render();
  void RunCommand();
  winrt::fire_and_forget OpenConfirmation();

  SdkHost& sdk_;
  // the listener goes before its controller
  std::optional<urnet::PlanChangeViewController> controller_;
  std::optional<urnet::Sub> sub_;
  planchange::PlanChangeView view_;
  planchange::Leave left_ = planchange::Leave::Stay;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel lines_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ProgressRing ring_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock message_{nullptr};
};

}  // namespace urnw
