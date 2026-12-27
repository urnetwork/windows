// "Erase from the record" (owner decision 1614): finds a session, a message or one entry of the
// person's record, says what goes and what stays, and erases it for good by their yes.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::settings {

// The route: "" to find what to erase, or one of the arguments below.
inline constexpr const char* kRecordErase = "record_erase";
// A session, by any of its runs.
std::string EraseSessionArgument(const std::string& runId);
// A message of a run, by what the record keeps of it (SidecarThreadRow's entry_ids).
std::string EraseMessageArgument(const std::string& runId, const std::string& entryIds);
// An entry of the Team's record.
std::string EraseEntryArgument(const std::string& logId, const std::string& entryId);

void AddRecordErase(Areas& areas);

}  // namespace urnw::sidecar::settings
