// T63 to T67 on one sheet: the plans, the next one, credits, what a member asks for, what
// keeping a file costs, and a machine of the network's own. The shell has it, over
// whatever screen is open, and it shows what the plans' controller says (Shell/Plans.h).
// Under what scrolls stand what is said of the payment and why the button is off, so a
// price and a refusal are always beside the press that they are about.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/TiersScreen.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Plans.h"

namespace urnw::sidecar::compute {

// What still renews in another store beside the compute plan, each a row that opens where
// it is ended. The controller names none before a compute plan is paid for.
void AddOtherRenewals(std::vector<kit::Item>& items, const std::shared_ptr<Plans>& plans);
// Said where a plan is changed or ended elsewhere and that page didn't open.
void AddManageFailed(std::vector<kit::Item>& items, const Plans::Snapshot& now);

class PlanSheet {
 public:
  // `context` is the shell's own, whose links lead away from what stands under the sheet.
  PlanSheet(kit::FrameworkElement over, ScreenContext context);
  ~PlanSheet();
  PlanSheet(const PlanSheet&) = delete;
  PlanSheet& operator=(const PlanSheet&) = delete;

  // For a dialog of the app's in its place. What the controller has open stays so, and
  // the sheet is back once the plans say so.
  void Close(std::function<void()> then) { slot_.Close(std::move(then)); }

 private:
  using Snapshot = Plans::Snapshot;
  using Items = std::vector<kit::Item>;

  void Draw();
  // The person is done with it. `then` runs once it is gone.
  void Leave(std::function<void()> then = {});
  void Act(std::function<void(const Plans::Controller&)> act) { context_.plans->Act(std::move(act)); }

  SheetParts Parts(const Snapshot& now);
  void AddBody(Items& items, const Snapshot& now);
  void AddChoice(Items& items, const Snapshot& now);
  void AddComparison(Items& items, const Snapshot& now);
  void AddUpgrade(Items& items, const Snapshot& now);
  void AddElsewhere(Items& items, const Snapshot& now);
  void AddCredits(Items& items, const Snapshot& now);
  void AddInvoice(Items& items, const urnet::SidecarComputeInvoice& invoice);
  void AddInForce(Items& items, const Snapshot& now);
  void AddUnsettled(Items& items, const Snapshot& now);
  void AddFoot(SheetParts& sheet, const Snapshot& now);
  void AddWayOn(Items& foot, const Snapshot& now);
  void StepCredits(int direction);
  void ShowTimeLeft();
  kit::Action CopyOf(const kit::hstring& label, const kit::hstring& text);

  const kit::FrameworkElement over_;
  ScreenContext context_;
  Plans::Listening listening_;
  // the sheet the person left, while the snapshot that says so is still to come
  std::string left_;
  // another dialog of the app's stands in the way: that is not the person's no
  bool refused_ = false;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer retry_{nullptr};
  // the comparison of the plans is open
  bool compares_ = false;
  // what is left of a coin's quote, each second while it shows
  int64_t expiresMillis_ = 0;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock timeLeft_{nullptr};
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer clock_{nullptr};
  // last, so they close while what they draw still stands
  SheetSlot slot_;
  bot::TiersOverAct tiers_;
};

}  // namespace urnw::sidecar::compute
