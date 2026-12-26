// Who may use one of the person's git repositories, on its own page in Storage: whether the
// Team sees it, and who has access by name, which ends here after a question. The Team's
// Repositories is where the others ask for it, and the approvals are where they are answered.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::storage {

using AccessController = urnet::SidecarTeamProjectsViewController;
using AccessSnapshot = urnet::SidecarTeamProjectsSnapshot;

// Runs a call on the page's controller.
using ActOnAccess = std::function<void(std::function<void(const AccessController&)> act)>;

// The part for the repository of `key` and `name`; nothing while the snapshot is of another
// one, and nothing where it couldn't be read: the rest of the page stays.
void AddRepositoryAccess(std::vector<kit::Item>& items, const AccessSnapshot* now, const std::string& key,
                         const std::string& name, const ActOnAccess& act);

// The question before somebody's access ends, as the snapshot has it.
void ShowAccessEnd(SheetSlot& slot, const kit::FrameworkElement& over, const ScreenContext& context,
                   const AccessSnapshot* now, const std::string& key, const std::string& name, const ActOnAccess& act);

// Three people: one until a day, one on one device alone, and one with no end.
AccessSnapshot SampleAccess(const std::string& key);

}  // namespace urnw::sidecar::storage
