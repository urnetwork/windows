// A task in a session of another harness that is open on one of the person's devices
// (T19 to T22): a line for it, its harness's prompt, and what a task needs before it
// goes to one. The sdk's SidecarAttachedRunsViewController says what may be done.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Bot/RunCards.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// Asks something of the controller of those runs, on its worker.
using AsksAttached = std::function<void(std::function<void(const urnet::SidecarAttachedRunsViewController&)>)>;

// Why something wasn't taken, by its SidecarAttachedFailed* id.
hstring AttachedFailureWords(const std::string& reason);
// Where a run is, in a word.
hstring AttachedStateWords(const urnet::SidecarAttachedRun& run);
kit::Row AttachedRow(const urnet::SidecarAttachedRun& run, std::function<void()> press);

// Whether its harness's prompt waits for an answer that can be given here.
bool AsksHere(const urnet::SidecarAttachedRun& run);
// The prompt as its harness shows it, whole, with Deny and Allow for this once: in T1,
// and with the same words on the run's own page.
WaitingCard PromptCard(const urnet::SidecarAttachedRun& run, const AsksAttached& ask);
hstring PromptTitle(const urnet::SidecarAttachedRun& run);
std::vector<kit::Action> PromptActions(const urnet::SidecarAttachedRun& run, const AsksAttached& ask);
// Why the answer wasn't taken. "" where it was.
hstring PromptFailure(const urnet::SidecarAttachedRun& run);

// The runs that T1 shows over what is typed: a line for each of the last few that ask
// nothing here, and a way to all of them. Nothing for none. `few` is off where the
// window is low: then there is the way alone.
void AddAttached(std::vector<kit::Item>& items, const urnet::SidecarAttachedRunsSnapshot& snapshot, bool few,
                 const std::function<void(const std::string& key)>& open);

// The task that is written for an open session, before one is sent.
struct AttachedTask {
  std::string text;
  std::function<void(const std::string& text)> edited;
  std::function<void()> send;
};
// The one sheet of a send, in each of its steps: the task, which session, and why it
// couldn't be sent. `send` is null before there is one. Who can read the work comes once
// before a first one, on a sheet of its own (TiersScreen.h).
SheetParts AttachedSendSheet(const urnet::SidecarAttachedSend* send, const AttachedTask& task,
                             const AsksAttached& ask);

// For a preview.
urnet::SidecarAttachedRunsSnapshot SampleAttached();
urnet::SidecarAttachedSend SampleAttachedSend(const char* step);

}  // namespace urnw::sidecar::bot
