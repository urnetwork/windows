// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/ProgramsArea.h"

#include <memory>

#include "Sidecar/Areas/Programs/ArchiveScreen.h"
#include "Sidecar/Areas/Programs/ImportScreen.h"
#include "Sidecar/Areas/Programs/PlanScreen.h"
#include "Sidecar/Areas/Programs/ProgramScreen.h"
#include "Sidecar/Areas/Programs/ProgramsScreen.h"
#include "Sidecar/Areas/Programs/ReviewerLink.h"
#include "Sidecar/Areas/Programs/ReviewerScreen.h"
#include "Sidecar/Areas/Programs/ScheduleScreen.h"
#include "Sidecar/Areas/Programs/SkillImportScreen.h"
#include "Sidecar/Areas/Programs/SkillsScreen.h"
#include "Sidecar/Areas/Programs/TemplateResultsScreen.h"
#include "Sidecar/Areas/Programs/TemplatesScreen.h"

namespace urnw::sidecar::bot {

void AddPrograms(Areas& areas, std::shared_ptr<RunLink> link) {
  AddProgramList(areas, link);
  AddProgram(areas, link);
  AddPlan(areas, link);
  AddSchedule(areas);
  AddArchives(areas);
  AddImport(areas);
  const auto reviewers = std::make_shared<ReviewerLink>();
  AddTemplates(areas, link, reviewers);
  AddReviewer(areas, link, reviewers);
  AddTemplateResults(areas);
  AddSkills(areas);
  AddSkillImport(areas, link);
}

}  // namespace urnw::sidecar::bot
