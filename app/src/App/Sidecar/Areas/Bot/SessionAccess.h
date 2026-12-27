// Who may use one of the person's sessions, on its own page: the answers that wait before
// they go to a teammate, whether the Team sees the session, and who has access by name,
// which ends here after a question. The Team's Shared sessions is where the others ask for
// one, and the approvals are where they are answered (PORTING-AGENT-ASK.md).
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

using AccessController = urnet::SidecarTeamAgentsViewController;
using AccessSnapshot = urnet::SidecarTeamAgentsSnapshot;

// Runs a call on the page's controller.
using ActOnAccess = std::function<void(std::function<void(const AccessController&)> act)>;

// What came of the last act, and the answers that wait for the person: first on the page of
// the session `name`. Nothing while the snapshot is of another one or couldn't be read.
void AddSessionAnswers(std::vector<kit::Item>& items, const AccessSnapshot* now, const std::string& name,
                       const ActOnAccess& act);

// Whether the Team sees it, and who may use it. The same holds.
void AddSessionAccess(std::vector<kit::Item>& items, const AccessSnapshot* now, const std::string& name,
                      const ActOnAccess& act);

// The question before somebody's access ends, as the snapshot has it.
void ShowSessionAccessEnd(SheetSlot& slot, const kit::FrameworkElement& over, const ScreenContext& context,
                          const AccessSnapshot* now, const std::string& name, const ActOnAccess& act);

// The Team sees it, and two people have access: one it works for now, one who only looks.
AccessSnapshot SampleSessionAccess(const std::string& name);
// The same with an answer that waits.
AccessSnapshot SampleSessionAnswer(const std::string& name);

}  // namespace urnw::sidecar::bot
