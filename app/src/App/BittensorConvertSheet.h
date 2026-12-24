// Convert to TAO: the sheet that converts the SN25α of the payout key on this
// device, from the payout card's link.
//
// The sdk decides everything (urnet::BittensorConvertViewController): it reads
// the amount as typed, prices it, sends it once, and picks a conversion that
// was sent up again when the next sheet opens. The sheet owns the controller:
// opened with it, closed with it. It draws the snapshot
// (BittensorConvertPresentation.h) and writes the amount field only when the
// sdk sets it.
//
// Plain C++ helpers like BittensorKeySheets: every method runs on the UI thread,
// and control handlers capture the sheet weakly.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <optional>
#include <string>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "BittensorConvertPresentation.h"
#include "Sdk.h"
#include "SheetParts.h"

namespace urnw {

class BittensorConvertSheet : public std::enable_shared_from_this<BittensorConvertSheet> {
 public:
  // Null if the sdk opened no controller on `space`.
  static std::shared_ptr<BittensorConvertSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root,
      winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue, urnet::NetworkSpace const& space);
  ~BittensorConvertSheet();

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }

  // The window came to the front.
  void CheckNow();
  void CloseNow();

 private:
  BittensorConvertSheet() = default;

  bool Open(winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue,
            urnet::NetworkSpace const& space);
  void CloseController();
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  void BuildForm();
  // The conversion changed: the snapshot is read and drawn again.
  void Refresh();
  void OnAmountTyped();
  void OnUseMax();
  void OnAction();

  // One figure of the form: its label, and its value or a placeholder of it.
  struct FigureRow {
    winrt::Microsoft::UI::Xaml::Controls::Grid row{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock value{nullptr};
    winrt::Microsoft::UI::Xaml::FrameworkElement placeholder{nullptr};
  };
  static FigureRow MakeFigure(winrt::hstring const& label);
  static void SetFigure(FigureRow const& row, btconvert::Figure figure, std::string const& text);

  std::optional<urnet::BittensorConvertViewController> controller_;
  std::optional<urnet::Sub> sub_;
  btconvert::Snapshot snapshot_;
  btconvert::AmountField field_;
  bool closed_ = false;

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock title_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock body_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel form_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox amountBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button maxButton_{nullptr};
  FigureRow balance_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock taoBalance_{nullptr};
  FigureRow receive_;
  FigureRow minimum_;
  FigureRow fee_;
  FigureRow price_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock feeNote_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock remainderNote_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock error_{nullptr};
  sheetparts::BusyButton action_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel disclaimer_{nullptr};
  std::string disclaimerId_;
};

}  // namespace urnw
