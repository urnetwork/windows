// Another amount for the monthly plan, over T7 (DESIGN-UI.md, owner decision C44): the plan
// in force, what holds from the renewal, a button for each other plan, and the question
// before a change. All of it is the plans' controller's (Shell/Plans.h); the page keeps
// nothing of it, and every sum, date and sentence is the sdk's.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <vector>

#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Plans.h"

namespace urnw::sidecar::compute {

class PlanChangePage {
 public:
  using Change = urnet::SidecarComputeChange;

  PlanChangePage(kit::FrameworkElement over, const ScreenContext& context)
      : over_(std::move(over)), context_(context) {}

  // Null while it isn't open.
  const Change* shown() const;
  // The page from top to bottom.
  std::vector<kit::Item> Items() const;
  // The question over it, for as long as the controller has one.
  void DrawAsk();

 private:
  void AddPlans(std::vector<kit::Item>& items, const Change& change) const;

  const kit::FrameworkElement over_;
  const ScreenContext context_;
  // last, so it closes while what it draws still stands
  SheetSlot ask_;
};

// The plans' snapshot with this change in it, to look at with no account.
Plans::Snapshot SamplePlanChange(const char* state, const char* ask = "", const char* askState = "",
                                 const char* errorId = "");

}  // namespace urnw::sidecar::compute
