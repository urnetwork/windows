// How far the work of a run or a program is and whether anything works on it now
// (DESIGN-UI "Program progress and activity"), in the words that its bar in the run, the
// list of programs, a program's page and its plan all have.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// How a run ended. "" for one that goes on.
hstring OutcomeWord(const std::string& outcome);
// "12 of 20 · 1 failed · about 10 min left", "5 open · 14 done in 24 h", "Stopped at 9
// of 20", "No runs yet", and without a plan "12 files read · 3 written", "" before it did
// anything. `page`: on the run's own page, which adds the approvals given and refused.
hstring ProgressWords(const urnet::SidecarWorkStatus& status, bool page = false);
// "12 files read · 3 written · 41 tool calls". "" where the run's device says nothing.
hstring CountsWords(const std::optional<urnet::SidecarWorkCounts>& counts, bool page = false);
// The run reports no plan: what it did stands in the place of the plan's words.
bool HasNoPlan(const urnet::SidecarWorkStatus& status);
// The line over the run says something: a plan, or without one that it works or waits, or
// what it did.
bool ShowsOverRun(const urnet::SidecarWorkStatus& status);
// What it does now, in a word. "" where it isn't known, which is neither idle nor offline.
hstring ActivityWord(const std::string& activity);
// The same with what is known of it: "Running go test · 3 running", "Offline · last seen
// 9 min ago".
hstring ActivityWords(const urnet::SidecarWorkStatus& status);
// Both on one line, in the order they are read. Without a plan what it does now comes
// first: "Idle · active 9 min ago · 12 files read".
hstring WorkLine(const urnet::SidecarWorkStatus& status, const hstring& progress, const hstring& activity);
// The mark of that word beside a name, or that the row leads on where there is none.
kit::End ActivityEnd(const std::string& activity);
// The bar. None where there is nothing to draw.
std::optional<kit::Progress> ProgressOf(const urnet::SidecarWorkStatus& status);

// A run under the row of what it belongs to: its bar and words, which open its plan, and
// what waits there for the person, which opens the run. `name` is that thing's, for a
// screen reader. `whole`: with what the work waits for and the devices that are away.
// None where it has no run.
std::optional<kit::Under> WorkUnder(const urnet::SidecarWorkStatus& status, const hstring& name,
                                    std::function<void()> openPlan, std::function<void()> openRun, bool whole = false);

}  // namespace urnw::sidecar::bot
