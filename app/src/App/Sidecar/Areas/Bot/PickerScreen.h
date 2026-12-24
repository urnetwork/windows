// The list of models (DESIGN-UI.md T4), with one combination (T48) or how its tags are
// made (T47) beside it or over it.
//
// The route "T4": "" for the person's own picks, or an argument that ModelLink writes.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>

#include "Sidecar/Areas/Bot/RunLink.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

void AddPicker(Areas& areas, std::shared_ptr<RunLink> link);

}  // namespace urnw::sidecar::bot
