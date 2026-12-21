// Executable spec for the split rules' labels (App/SplitRuleBadges.h): each
// host rule reads as what it does. Before, the split-rules sheet drew "Local" on
// every rule, the inspector's Block, Allow and Use-the-tunnel rules included.
// tests/split_rules_test.go builds and runs it.
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdio>
#include <vector>

#include "SplitRuleBadges.h"

using namespace urnw;

namespace {

int failures = 0;

void Expect(const char* what, SplitRuleFacts facts, std::vector<SplitRuleBadge> want) {
  if (SplitRuleBadges(facts) == want) return;
  ++failures;
  std::printf("FAIL: %s\n", what);
}

}  // namespace

int main() {
  Expect("a bypass rule reads Local", {.hasRoute = true, .routeLocal = true},
         {{"local", SplitRuleTone::Bypass}});
  Expect("a Use-the-tunnel rule reads Always tunnel, not Local", {.hasRoute = true},
         {{"adv_always_tunnel", SplitRuleTone::Tunnel}});
  Expect("a Block rule reads Blocked, not Local", {.hasBlock = true, .block = true},
         {{"blocked", SplitRuleTone::Block}});
  Expect("an Allow rule reads Allowed, not Local", {.hasBlock = true},
         {{"allowed", SplitRuleTone::Tunnel}});
  Expect("the Route-locally offer's rule reads Allowed and Local",
         {.hasBlock = true, .hasRoute = true, .routeLocal = true},
         {{"allowed", SplitRuleTone::Tunnel}, {"local", SplitRuleTone::Bypass}});
  Expect("a pin stays inside the tunnel", {.hasRoute = true, .pin = true},
         {{"adv_always_tunnel", SplitRuleTone::Tunnel}});
  Expect("Local wins over a pin, as connect resolves them", {.hasRoute = true, .routeLocal = true, .pin = true},
         {{"local", SplitRuleTone::Bypass}});
  std::printf("%s\n", failures == 0 ? "ok" : "failed");
  return failures == 0 ? 0 : 1;
}
