// The rows the sidecar adds to Settings (DESIGN-UI.md UI-87), and their pages, each
// added by its own file. A page's route is its row's id in the sdk's shell
// controller.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "PageContext.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::settings {

using pages::Loc;

void AddApprovals(Areas& areas);
void AddAutoApprovals(Areas& areas);
// What the person allowed for longer than one time.
inline constexpr const char* kLastingApprovals = "lasting_approvals";
void AddLastingApprovals(Areas& areas);
// What waits for the person since a device was removed.
void AddSettingsToConfirmPage(Areas& areas);
// What a removed device had deleted.
void AddRemovedDeletionsPage(Areas& areas);
// What a removed device had erased of the conversations.
void AddHiddenTextsPage(Areas& areas);
void AddDisclosures(Areas& areas);
void AddOtherDevices(Areas& areas);
void AddConnections(Areas& areas);
void AddCalendars(Areas& areas);
void AddMemory(Areas& areas);
// Assistants from outside, and which of them were let in.
void AddAssistants(Areas& areas);
void AddPrivacy(Areas& areas);
// Its previews: the shell has the dialog itself (PrivateInput.h).
void AddPrivateInput(Areas& areas);

}  // namespace urnw::sidecar::settings
