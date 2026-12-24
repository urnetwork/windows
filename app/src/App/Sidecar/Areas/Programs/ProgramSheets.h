// The sheets over a program's page (T14): what a run of it is given, what each of its
// agents is told before the person trusts it, and what refining its runs costs and shows.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "Sidecar/Areas/Bot/ReviewParts.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

struct RunFormActs {
  std::function<void(const std::string& name, const std::string& value)> input;
  // the person picks a time, or the program's own holds again
  std::function<void(bool picks)> pickDue;
  std::function<void(int64_t atMillis)> due;
  std::function<void()> start;
};
// `picksDue`: the person asked for a time of their own. `starts`: it is being started.
SheetParts RunFormSheet(const urnet::SidecarProgramRunForm& form, bool picksDue, bool starts, bool failed,
                        const RunFormActs& acts);
SheetParts TrustSheet(const urnet::SidecarProgramSnapshot& now, const ReviewActs& acts);
// `on`: what the person asked for, whose terms may still be on their way.
SheetParts RefineSheet(const urnet::SidecarProgramSnapshot& now, bool on, const ReviewActs& acts);

}  // namespace urnw::sidecar::bot
