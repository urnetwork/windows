// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/ProgramsArea.h"

#include <memory>

#include "Sidecar/Areas/Programs/ImportScreen.h"
#include "Sidecar/Areas/Programs/PlanScreen.h"
#include "Sidecar/Areas/Programs/ProgramScreen.h"
#include "Sidecar/Areas/Programs/ProgramsScreen.h"

namespace urnw::sidecar::bot {

void AddPrograms(Areas& areas, std::shared_ptr<RunLink> link) {
  AddProgramList(areas, link);
  AddProgram(areas, link);
  AddPlan(areas, link);
  AddImport(areas);
}

}  // namespace urnw::sidecar::bot
