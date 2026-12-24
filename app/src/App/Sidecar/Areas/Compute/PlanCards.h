// What the plans put on other pages: the first suggestions on Burner's and Bot's first
// screen (DESIGN-UI.md T68), what members asked for in Needs you, and the word that an
// indexer's machine is part of the plan.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::compute {

// `own` is the page's urnet::SidecarComputeSuggestion*, and `start` what it leads to. The
// other tab's suggestion leads there. Nothing once all were used or put away. A page that
// shows it draws again when the plans change (Plans::Listen).
void AddFirstSuggestion(std::vector<kit::Item>& items, const ScreenContext& context, const char* own,
                        std::function<void()> start);
// The person did what `own` suggests.
void UseFirstSuggestion(const ScreenContext& context, const char* own);

// Opening one reads the plans again, and never approves a charge.
void AddPlanRequests(std::vector<kit::Item>& items, const ScreenContext& context);

// "" where the network isn't known to have a plan that includes it.
kit::hstring IndexerOfferWords(const ScreenContext& context);

}  // namespace urnw::sidecar::compute
