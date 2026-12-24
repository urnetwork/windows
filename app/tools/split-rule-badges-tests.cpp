// Executable spec for the split rules' labels (App/SplitRuleBadges.h): each
// host rule reads as the mode the sdk reads it in. Before, the split-rules sheet
// drew "Local" on every rule, the inspector's Block, Allow and Use-the-tunnel
// rules included. tests/split_rules_test.go builds and runs it.
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdio>
#include <optional>

#include "SplitRuleBadges.h"

using namespace urnw;

namespace {

int failures = 0;

void Expect(const char* what, const char* mode, std::optional<SplitRuleBadge> want) {
  if (SplitRuleBadgeFor(mode) == want) return;
  ++failures;
  std::printf("FAIL: %s\n", what);
}

}  // namespace

int main() {
  Expect("a bypass rule reads Local", "bypass", SplitRuleBadge{"local", SplitRuleTone::Bypass});
  Expect("a Use-the-tunnel rule reads Always tunnel, not Local", "tunnel",
         SplitRuleBadge{"adv_always_tunnel", SplitRuleTone::Tunnel});
  Expect("a pin stays inside the tunnel", "pin", SplitRuleBadge{"adv_always_tunnel", SplitRuleTone::Tunnel});
  Expect("a Block rule reads Blocked, not Local", "block", SplitRuleBadge{"blocked", SplitRuleTone::Block});
  Expect("an Allow rule reads Allowed, not Local", "allow", SplitRuleBadge{"allowed", SplitRuleTone::Tunnel});
  Expect("a mode this build does not know has no badge", "later", std::nullopt);
  std::printf("%s\n", failures == 0 ? "ok" : "failed");
  return failures == 0 ? 0 : 1;
}
