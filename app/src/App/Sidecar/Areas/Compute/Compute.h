// The compute balance (DESIGN-UI.md T7) and the machines in the person's own cloud (CL1 to
// CL10), pages of Account, and the sheets that sell compute, which the shell shows
// (PlanSheet.h).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::compute {

void AddBalance(Areas& areas);
// T7 by itself, for a window without the shell (Shell/LonePage.h).
std::shared_ptr<Screen> MakeBalance(const ScreenContext& context);
// Each state of the plans' sheet, for a preview.
void AddPlanSamples(Areas& areas);
void AddCloudSetup(Areas& areas);
void AddCloudMachines(Areas& areas);

}  // namespace urnw::sidecar::compute
