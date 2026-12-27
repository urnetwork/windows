// What the pages of a teammate's session say by ids: the Team's Shared sessions, the own
// session's page in the Bot, and a request for one among the approvals. All that they know
// and do is the sdk's (sidecar_team_agents_view_controller.go), whose "agent" is here a
// session, whole.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::account {

// The person of a sentence: their address, or where the network has none their device.
std::wstring TeammateIn(const std::string& personName, const std::string& deviceName);
// The program that a session runs in, one with no name of its own too.
std::wstring HarnessIn(const std::string& harnessName);
// "Claude Code on Ben's laptop", or the one of them that is known.
kit::hstring SessionPlaceText(const std::string& harnessName, const std::string& deviceName);
// A SidecarAgentLevel* value; "" for nothing and for one that isn't known here.
kit::hstring SessionLevelText(const std::string& levelId);
// What somebody may do there, until when, and up to which amount.
kit::hstring SessionAccessText(const std::string& levelId, int64_t untilMillis, const std::string& limitText);
// Why something wasn't done, "" for "".
kit::hstring SharedSessionError(const std::string& errorId, const std::string& answeredOnName);

// What came of the last act, once, with Dismiss; nothing for none.
void AddSharedSessionNotice(std::vector<kit::Item>& items, const std::optional<urnet::SidecarTeamAgentNotice>& notice,
                            std::function<void()> dismiss);

// What another person or their session wrote: words in quotes, and never a link.
kit::hstring QuotedText(const std::string& text);

}  // namespace urnw::sidecar::account
