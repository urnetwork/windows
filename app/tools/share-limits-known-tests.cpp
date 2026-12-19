// Executable spec for when the sharing limits are known
// (App/ProvideSharePresentation.h, LimitsFeed; tests/change_storms_test.go
// compiles and runs it). A DeviceRemote answers no limits before its first
// sync, and both limits go in one write, so the choice of a speed wrote No
// limit over the monthly limit the owner had set.
//
// SPDX-License-Identifier: MPL-2.0
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>

#include "ProvideSharePresentation.h"

namespace {

int gFailures = 0;

void Check(bool condition, const std::string& what) {
  if (condition) return;
  ++gFailures;
  std::cout << "  FAIL " << what << "\n";
}

struct Status {
  int64_t max_bytes_per_second = 0;
  int64_t monthly_byte_count = 0;
};

constexpr int64_t kFiveMbps = 5 * urnw::provideshare::kBytesPerSecondPerMbps;
constexpr int64_t kTenGib = 10 * urnw::provideshare::kBytesPerGib;

// SdkHost's side of it: what the page was last given, and a write of one limit
// that keeps the other as the remote answers it.
struct Host {
  urnw::provideshare::LimitsFeed<Status> feed;
  std::optional<Status> page;
  int shown = 0;
  Status remote;   // what the remote's getter answers
  Status service;  // what the service's device holds

  void Show() {
    page = feed.Told();
    ++shown;
  }
  void Tell(std::uint64_t generation, std::optional<Status> status) {
    if (feed.Tell(generation, status)) Show();
  }
  void Synced(std::uint64_t generation) {
    if (feed.Synced(generation)) Show();
  }
  void ChooseSpeed(int64_t speed) {
    if (!page || !feed.Known()) return;
    service = remote;
    service.max_bytes_per_second = speed;
  }
};

void AChoiceBeforeTheSyncErasesNothing() {
  Host host;
  host.service = {0, kTenGib};
  host.feed.Begin(1);
  host.Tell(1, Status{});  // the seed: the remote knows nothing yet
  Check(!host.page, "the pickers are hidden until the limits are known");
  host.ChooseSpeed(kFiveMbps);
  Check(host.service.monthly_byte_count == kTenGib, "the monthly limit stands");

  // the sync tells the status, fills the getter and then reports the remote
  host.Tell(1, host.service);
  Check(!host.page, "the status told inside the sync waits for its end");
  host.remote = host.service;
  host.Synced(1);
  Check(host.page && host.page->monthly_byte_count == kTenGib,
        "the sync shows the limits the owner set, with no further event");
  host.ChooseSpeed(kFiveMbps);
  Check(host.service.max_bytes_per_second == kFiveMbps, "a speed is written once they are known");
  Check(host.service.monthly_byte_count == kTenGib, "and the monthly limit stands");
}

void TheLimitsStayKnownWhileTheServiceIsAway() {
  Host host;
  host.feed.Begin(1);
  host.Tell(1, Status{0, kTenGib});
  host.Synced(1);
  host.Synced(1);  // the remote came back
  Check(host.shown == 1, "a reconnect shows nothing again by itself");
  host.Tell(1, Status{kFiveMbps, kTenGib});
  Check(host.page && host.page->max_bytes_per_second == kFiveMbps, "a later status shows at once");
}

// The window opens after the sync: the seed is the first status.
void ASeedAfterTheSyncShows() {
  Host host;
  host.feed.Begin(1);
  host.Synced(1);
  Check(host.shown == 0, "nothing was told, so nothing shows");
  host.Tell(1, Status{0, kTenGib});
  Check(host.page && host.page->monthly_byte_count == kTenGib, "the seed shows");
}

void AnEndedSessionSaysNothing() {
  Host host;
  host.feed.Begin(1);
  host.Synced(1);
  host.feed.Begin(2);
  Check(!host.feed.Known(), "a new session's limits are unknown again");
  host.Synced(1);
  host.Tell(1, Status{0, kTenGib});
  Check(!host.feed.Known() && !host.page, "the ended session's sync and status are dropped");
}

}  // namespace

int main() {
  AChoiceBeforeTheSyncErasesNothing();
  TheLimitsStayKnownWhileTheServiceIsAway();
  ASeedAfterTheSyncShows();
  AnEndedSessionSaysNothing();
  if (gFailures == 0) std::cout << "share limits: all known when shown\n";
  return gFailures == 0 ? 0 : 1;
}
