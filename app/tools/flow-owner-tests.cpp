// Executable spec for the flow-owner lookup's answer (Service/FlowOwner.h):
// it names the PINNED app that owns a flow, as its rule names it, and nothing
// for any other owner, and with no app pinned it answers nothing and does no
// work. That is the seam's contract (sdk reliability_controls.go
// FlowOwnerLookup; connect ip_remote_multi_client.go SetFlowOwnerLookup), which
// Android keeps (MainService.applyPinnedAppLookup). connect reads any answer as
// a pin, so before, every flow this class could attribute was pinned to one
// exit per app. The worker and the tables need Windows; the caches are seeded
// here as a refresh fills them. tests/split_rules_test.go builds and runs it.
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "FlowOwner.h"

namespace urnw {

// The worker and the table reads are FlowOwner.cpp's, which needs Windows.
FlowOwner::~FlowOwner() = default;

// Seeds the caches as a refresh does: a flow's owning pid and the pid's image.
struct FlowOwnerTestAccess {
  static void Seed(FlowOwner& owner, const FlowKey& key, uint32_t pid, const std::string& image) {
    owner.flows_.Put(key, pid);
    owner.exePaths_.Put(pid, image);
  }
};

}  // namespace urnw

using namespace urnw;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << std::endl;
  }
}

FlowKey Flow(uint8_t last, int64_t port) {
  FlowKey key;
  key.version = FlowIpVersion::V4;
  key.protocol = 6;
  key.sourceAddr = {169, 254, 2, 1};
  key.sourcePort = port;
  key.destAddr = {192, 0, 2, last};
  key.destPort = 443;
  return key;
}

}  // namespace

int main() {
  const std::string pinnedRule = "C:\\Program Files\\Example Games\\Game.exe";
  const std::string pinnedImage = "C:\\PROGRAM FILES\\EXAMPLE GAMES\\GAME.EXE";
  const std::string otherImage = "C:\\Program Files\\Example Mail\\mail.exe";

  FlowOwner owner;
  const FlowKey gameFlow = Flow(1, 50001);
  const FlowKey mailFlow = Flow(2, 50002);
  FlowOwnerTestAccess::Seed(owner, gameFlow, 10, pinnedImage);
  FlowOwnerTestAccess::Seed(owner, mailFlow, 20, otherImage);

  std::cout << "nothing pinned\n";
  Check(!owner.HasPinnedApps(), "a new lookup has no pinned app");
  Check(owner.LookupCached(gameFlow).empty() && owner.LookupCached(mailFlow).empty(),
        "with no app pinned a flow it can attribute is answered with no app, so connect pins nothing");
  Check(owner.LookupCached(Flow(3, 50003)).empty() && owner.RefreshRequestCount() == 0,
        "with no app pinned a miss schedules no refresh: no attribution work at all");

  std::cout << "one app pinned\n";
  owner.SetPinnedApps({pinnedRule});
  Check(owner.HasPinnedApps(), "the pinned set is kept");
  Check(owner.LookupCached(gameFlow) == pinnedRule,
        "the pinned app's flow is answered with the rule's own id, whatever case the image reads in");
  Check(owner.LookupCached(mailFlow).empty(), "a flow of an app that is not pinned is answered with no app");
  Check(owner.LookupCached(Flow(3, 50003)).empty() && owner.RefreshRequestCount() == 1,
        "a miss while an app is pinned answers no app and schedules a refresh");

  std::cout << "unpinned again\n";
  owner.SetPinnedApps({});
  Check(!owner.HasPinnedApps() && owner.LookupCached(gameFlow).empty(),
        "an emptied set answers no app again");

  std::cout << gCases << " cases, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
