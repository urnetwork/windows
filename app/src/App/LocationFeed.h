// The query as the SDK trims it, for the searches that still ask the Api
// themselves: Settings' excluded locations and the Advanced editor's Fixed IP
// backup. The location list's notice and its retry rule are the SDK's
// (LocationsViewController's GetSnapshot and SetQuery); tools/location-feed-
// tests.cpp runs this on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cctype>
#include <string>

namespace urnw {

// Trimmed as LocationsViewController::FilterLocations trims, so a box holding
// only spaces is the idle list and not a search for " ".
inline std::string TrimLocationQuery(std::string query) {
  const auto notSpace = [](unsigned char c) { return !std::isspace(c); };
  query.erase(query.begin(), std::find_if(query.begin(), query.end(), notSpace));
  query.erase(std::find_if(query.rbegin(), query.rend(), notSpace).base(), query.end());
  return query;
}

}  // namespace urnw
