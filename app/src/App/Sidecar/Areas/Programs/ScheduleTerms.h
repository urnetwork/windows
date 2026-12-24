// What a schedule's approval will allow, all of it: what is new first, then what is
// accepted by itself, then when it runs, what it costs, and each thing a run may use or
// reach by its name.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "Sidecar/Areas/Bot/ReviewParts.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// How a branch goes out, and where to: under the branch, in the form and here.
hstring FinishWords(const urnet::SidecarProgramFinish& finish);

void AddScheduleTerms(std::vector<kit::Item>& items, const urnet::SidecarProgramScheduleTerms& terms,
                      const urnet::SidecarReview& review, const ReviewActs& acts,
                      std::function<void(int64_t reviewVersion, bool cheapest)> cheapest);

}  // namespace urnw::sidecar::bot
