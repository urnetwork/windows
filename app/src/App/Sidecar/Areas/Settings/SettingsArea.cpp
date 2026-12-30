// The sidecar's pages of Settings (DESIGN-UI.md UI-87).
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/RecordErase.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Areas/Settings/SkillLibrary.h"

namespace urnw::sidecar {

void AddSettings(Areas& areas) {
  settings::AddApprovals(areas);
  settings::AddAutoApprovals(areas);
  settings::AddLastingApprovals(areas);
  settings::AddSettingsToConfirmPage(areas);
  settings::AddRemovedDeletionsPage(areas);
  settings::AddHiddenTextsPage(areas);
  settings::AddDisclosures(areas);
  settings::AddOtherDevices(areas);
  settings::AddConnections(areas);
  settings::AddCalendars(areas);
  settings::AddMemory(areas);
  settings::AddSkillLibrary(areas);
  settings::AddAssistants(areas);
  settings::AddRecordErase(areas);
  settings::AddPrivacy(areas);
  settings::AddPrivateInput(areas);
}

}  // namespace urnw::sidecar
