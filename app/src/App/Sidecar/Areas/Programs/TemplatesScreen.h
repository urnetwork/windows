// The templates of the signed release (T50) and the install of one (T51): its choices,
// then all of what it will do, and then what came of it. The same steps update an
// installed one, or change the model that drafts for it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>

#include "Sidecar/Areas/Bot/RunLink.h"
#include "Sidecar/Areas/Programs/ReviewerLink.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

// T51's argument is the ids {"update", program} or {"drafts", program}.
void AddTemplates(Areas& areas, std::shared_ptr<RunLink> link, std::shared_ptr<ReviewerLink> reviewers);

}  // namespace urnw::sidecar::bot
