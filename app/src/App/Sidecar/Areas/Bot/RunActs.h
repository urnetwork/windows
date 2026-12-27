// What the person does to one thing inside a run that goes on (T25), here (T1) or on
// another device (T9): stop one job of it, and take back a message that the agent hasn't
// been given. The run itself goes on, so neither asks first.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

using RunActs = std::optional<urnet::SidecarRunActs>;

// The jobs that the person told to stop, until they have.
const std::vector<std::string>& StoppingJobs(const RunActs& acts);
bool IsStoppingJob(const RunActs& acts, const std::string& jobId);

// The messages that wait, in the order in which the agent is given them. `takeBack` for the
// person's own, null where a session elsewhere takes none back.
void AddQueued(std::vector<kit::Item>& items, const std::optional<urnet::SidecarQueuedMessageList>& queued,
               const RunActs& acts, std::function<void(const std::string& messageId)> takeBack);
// The same as one text, which another message, or another way to it, changes.
std::vector<std::string> QueuedEdition(const std::optional<urnet::SidecarQueuedMessageList>& queued);

// Why the last act did nothing.
void AddRunActFailed(std::vector<kit::Item>& items, const RunActs& acts);

}  // namespace urnw::sidecar::bot
