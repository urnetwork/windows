// The skill library's page in Settings, and the words of what went wrong with it for the other
// places that have it: an agent's page (T8) and Featured skills (T54).
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>

#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::settings {

// Why an act wasn't done, by its id and the core's own text. "" for none. `failed` says that it
// wasn't, before that text.
kit::hstring SkillLibraryProblem(const std::string& errorId, const std::string& errorText,
                                 const char* failed = "go_app_error_failed");

void AddSkillLibrary(Areas& areas);

}  // namespace urnw::sidecar::settings
