// Unsaved work (DESIGN-UI.md T85), from Left open: the folders of sessions whose work is on
// this computer only, with what is in each and what becomes of it. A push that is ready is
// looked at whole before it is sent, as an agent's is, and a folder goes only after the
// person read what goes with it.
//
// The route "T85", with no argument.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

void AddKept(Areas& areas);

}  // namespace urnw::sidecar::bot
