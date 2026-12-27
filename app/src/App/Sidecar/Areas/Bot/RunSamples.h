// The run (T1) as the previews show it, drawn from values written here.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

void AddRunSamples(Areas& areas);
// The same thread for other pages that show one: at work with a question that waits on the
// person, or as it ended.
urnet::SidecarThreadSnapshot SampleThread(bool asks);
// One with jobs beside the agent and messages that wait, where one could not be taken back.
urnet::SidecarThreadSnapshot SampleJobs();

}  // namespace urnw::sidecar::bot
