// What an agent is doing and what was said between agents, in words and on a sheet, for
// the harnesses (T2), an agent (T8) and the agents' feed (T5).
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// The person's own agents and the harnesses' give the same ids.
hstring AgentStateWords(const std::string& state, bool retired = false, bool stopped = false);
kit::Dot AgentDot(const std::string& state, bool retired = false);
kit::End AgentStatus(const std::string& state, bool retired = false, bool stopped = false);

// "Unverified", or "" for a sender that was checked.
hstring UnverifiedWords(bool verified);
// "build1, checker"
hstring NamesText(const std::optional<urnet::StringList>& names);
// Who wrote it.
hstring SenderWords(const urnet::SidecarFeedRow& row);
hstring SenderWords(const urnet::SidecarFeedReply& reply);
// What was said, or that it is withheld.
hstring MessageWords(const std::string& text, bool withheld);
// Whom a thread is to, and what to know of it.
hstring ThreadFacts(const urnet::SidecarFeedRow& row);

// A thread, whole: its first message and the replies to it.
SheetParts ThreadSheet(const urnet::SidecarFeedRow& thread);

}  // namespace urnw::sidecar::bot
