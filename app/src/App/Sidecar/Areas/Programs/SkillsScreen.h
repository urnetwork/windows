// The skills: the person's imports, then the release's own by category, and with a search what
// SkillHub's library on this device has (T54); one of them or a link's, whole before it is
// imported (T55, T56).
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

// T54 takes no argument, T55 a skill's key. T56 takes none for a link that is typed here,
// or the ids {"link", link}, {"file", path, sha256}, or {"copy", name, "featured"} for a
// copy of a skill and {"copy", name} for one of an import.
void AddSkills(Areas& areas);

}  // namespace urnw::sidecar::bot
