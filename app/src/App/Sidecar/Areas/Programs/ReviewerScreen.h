// T69: who reviews a run's work before it is delivered, for the person's own runs, one
// agent, one program, or a template that is not installed yet. The choice is quoted
// whole, and nothing is saved before that is accepted.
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

// The route's argument is an agent's name, the ids {"program", id}, what a ReviewerLink
// gave, or "" for the person's default.
void AddReviewer(Areas& areas, std::shared_ptr<RunLink> link, std::shared_ptr<ReviewerLink> reviewers);

}  // namespace urnw::sidecar::bot
