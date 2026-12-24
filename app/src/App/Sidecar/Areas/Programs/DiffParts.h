// What a change takes out and puts in, line by line, on a card: each line's sign stands
// beside its colour. And another's text whole, as a model or a repository will have it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// `added` and `removed` are what a screen reader calls each side, "Added" and "Removed"
// where they are empty.
kit::Item DiffItem(std::string key, const std::vector<urnet::SidecarDiffLine>& lines, const hstring& added = {},
                   const hstring& removed = {});
// "+12 -3"
kit::Item CountsItem(std::string key, int64_t added, int64_t removed);
// The whole of it, exactly.
kit::Item CodeItem(std::string key, const std::string& text);

}  // namespace urnw::sidecar::bot
