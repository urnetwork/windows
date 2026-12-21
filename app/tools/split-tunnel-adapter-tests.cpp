// Executable spec for the Windows split tunnel adapter's pure half
// (App/SplitTunnelAdapter.h): the sdk's plan, as the service enforces it. The
// sdk decides every set (NewSplitTunnelPlan; sdk split_tunnel_plan.go and its
// tests); the adapter names them in the service's terms. tests/split_rules_test.go
// builds and runs it.
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdio>
#include <optional>
#include <string>
#include <vector>

#include "SplitTunnelAdapter.h"

using namespace urnw::splitadapter;

namespace {

// urnet::SplitTunnelPlan's fields the adapter reads.
struct Plan {
  std::string AppMode;
  std::optional<std::vector<std::string>> BypassAppIds;
  std::optional<std::vector<std::string>> TunnelAppIds;
  std::optional<std::vector<std::string>> PinnedAppIds;
  std::optional<std::vector<std::string>> BypassHostRoutes;
};

int failures = 0;

void Expect(bool ok, const char* what) {
  if (ok) return;
  ++failures;
  std::printf("FAIL: %s\n", what);
}

}  // namespace

int main() {
  const std::string game = "C:\\Program Files\\Example Games\\game.exe";
  const std::string browser = "C:\\Program Files\\Example Browser\\browser.exe";
  const std::string bank = "C:\\Program Files\\Example Bank\\bank.exe";

  Expect(RulesOf(Plan{"none", {}, {}, {}, {}}) == ServiceRules{},
         "no app rule: the driver gets no app and every app uses the tunnel");
  Expect(RulesOf(Plan{"denylist", std::vector<std::string>{game}, {}, {}, {}}) ==
             ServiceRules{{game}, false, {}, {}},
         "denylist: the bypass apps are the driver's redirect set");
  Expect(RulesOf(Plan{"allowlist", {}, std::vector<std::string>{browser, bank},
                      std::vector<std::string>{bank}, {}}) ==
             ServiceRules{{browser, bank}, true, {bank}, {}},
         "allowlist: the tunnel apps (the included and the pinned) are the keep-set, the pins "
         "ride along");
  Expect(RulesOf(Plan{"allowlist", {}, std::vector<std::string>{}, {}, {}}) == ServiceRules{},
         "an empty keep-set is never sent as allowlist mode, which would let every app out");
  Expect(RulesOf(Plan{"denylist", std::vector<std::string>{game}, std::vector<std::string>{browser}, {}, {}})
                 .paths == std::vector<std::string>{game},
         "each mode reads its own set only");
  // the plan's bypass host routes reach the firewall, which lifts them in every
  // state, the kill switch's included (sdk phase 1b); no app rule needed
  Expect(RulesOf(Plan{"none", {}, {}, {},
                      std::vector<std::string>{"192.0.2.10", "198.51.100.0/24", "2001:db8::1"}})
                 .bypassRoutes == std::vector<std::string>{"192.0.2.10", "198.51.100.0/24", "2001:db8::1"},
         "the plan's bypass host routes are the firewall's, as the sdk gives them");

  std::printf("%s\n", failures == 0 ? "ok" : "failed");
  return failures == 0 ? 0 : 1;
}
