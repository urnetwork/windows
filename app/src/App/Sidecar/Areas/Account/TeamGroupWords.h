// A role that follows a group of the sign-in provider: who loses it by that, said before
// anybody signs it, and that one given by hand goes again.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::account {

using GroupPeople = std::optional<urnet::SidecarTeamGroupPersonList>;

// Why this person can't be given the role now or still has it, and until when they keep it
// for its keys. "" for nothing.
kit::hstring GroupPersonNote(const urnet::SidecarTeamGroupPerson& person);

// Who loses the role as it begins to follow the group, each by the whole address, and that a
// sign-in which names no groups counts as in none.
void AddGroupLosses(std::vector<kit::Item>& items, const GroupPeople& losing, bool bySignIn);

// Beside a role that is given by hand. Nothing where it follows no group.
void AddFollowsGroup(std::vector<kit::Item>& items, const kit::hstring& role, const std::string& group);

}  // namespace urnw::sidecar::account
