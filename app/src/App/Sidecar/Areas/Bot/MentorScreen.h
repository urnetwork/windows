// What gets more from an agent's model (DESIGN-UI.md T31): a stronger model beside it
// (T28), its memory, and what always runs.
//
// The route "T31": the id of an agent that is open here, or "" for what every agent
// starts from; and "default_mentor" for the latter as a row of Settings.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

class RunLink;

// The amplifiers that nobody turns off, each in its own words, under their title.
void AddAlwaysOn(std::vector<kit::Item>& items);

void AddMentor(Areas& areas, std::shared_ptr<RunLink> link);

}  // namespace urnw::sidecar::bot
