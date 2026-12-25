// The sheets over a run (T1): compact it (T11), what another model costs a session that
// is under way, the whole of what a run asks the person to accept (T22), another time
// for its deadline, a call's whole output, the run's details (T33), and what the next
// session starts with.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Sidecar/Areas/Bot/RunCards.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// Asks something of the run's controller, on its worker.
using AsksRun = std::function<void(std::function<void(const urnet::SidecarBotRunViewController&)>)>;

// `focus` holds what the person types for the summary to keep.
SheetParts CompactSheet(const urnet::SidecarBotRunCompact& compact, const std::shared_ptr<std::string>& focus,
                        const AsksRun& run);

SheetParts ModelChangeSheet(const urnet::SidecarBotRunModelChange& change, const AsksRun& run);

// It isn't offered before it is read, and the yes is to the edition that shows.
SheetParts DisclosureSheet(const urnet::SidecarRunRequest& request, const RunCardActs& acts);

// All of what a delivery would send, as the run wrote it.
SheetParts RequestSheet(const std::string& text);

SheetParts DueSheet(const urnet::SidecarRunCard& card, int64_t dueMillis, std::function<void(int64_t dueMillis)> picked,
                    std::function<void()> save);

// A part of the output at a time; `part` asks for the one that starts at an offset.
SheetParts OutputSheet(const urnet::SidecarThreadOutput& output, std::function<void(int64_t offset)> part);

// `deadline` is null where nothing is known of it.
SheetParts DetailsSheet(const urnet::SidecarBotRunSession& session, const urnet::SidecarRunDeadlineSnapshot* deadline,
                        const RunCardActs& acts);

struct NextSessionWays {
  std::function<void()> fallback;
  std::function<void()> amplifiers;
};
SheetParts NextSessionSheet(const urnet::SidecarBotRunNext& next, const AsksRun& run, NextSessionWays ways);

}  // namespace urnw::sidecar::bot
