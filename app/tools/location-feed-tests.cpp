// Executable spec for the query as the SDK trims it (App/LocationFeed.h). Run
// on any host with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App location-feed-tests.cpp -o /tmp/lf && /tmp/lf
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string_view>

#include "LocationFeed.h"

namespace {

int failures = 0;

void Check(bool passed, std::string_view name) {
  std::cout << (passed ? "ok   " : "FAIL ") << name << "\n";
  if (!passed) ++failures;
}

}  // namespace

int main() {
  using urnw::TrimLocationQuery;

  Check(TrimLocationQuery("  germ \t") == "germ", "surrounding space is trimmed");
  Check(TrimLocationQuery("   ").empty(), "a box of spaces is the idle list");
  Check(TrimLocationQuery("new york") == "new york", "inner space stays");

  return failures == 0 ? 0 : 1;
}
