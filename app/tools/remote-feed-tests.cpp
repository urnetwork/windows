// Executable spec for what SdkHost's session feeds may show (App/RemoteFeed.h):
// nothing while the device remote is down, nothing kept or read across the gap,
// and no read over a newer push. Run against the header the app compiles, on
// any host with a C++20 compiler.
//
//   c++ -std=c++20 -I ../src/App remote-feed-tests.cpp -o /tmp/feed-tests && /tmp/feed-tests
//
// tests/remote_feed_test.go runs it, with negative controls that rewrite a copy
// of the header, and pins SdkHost's use of it.
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>

#include "RemoteFeed.h"

namespace {

using Feed = urnw::RemoteFeed<std::string>;

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

void Shows(const Feed& feed, const std::optional<std::string>& want, const std::string& what) {
  const std::optional<std::string> got = feed.Current();
  Check(got == want, what + ": " + got.value_or("nothing") + ", not " + want.value_or("nothing"));
}

// A service that restarted while slow: the remote drops and comes back, and the
// old level must not show again. It did, until the sync's replay or the read
// landed, and the pill then said "Internet back to normal".
void TestAReadingFromBeforeADropIsForgotten() {
  Feed feed;
  feed.Begin(1);
  Check(feed.NoteRemote(1, true), "the remote comes");
  feed.Note(1, "slow");
  Shows(feed, "slow", "connected");
  Check(!feed.NoteRemote(1, false), "the remote goes");
  Shows(feed, std::nullopt, "down");
  Check(feed.NoteRemote(1, true), "the remote is back: read again");
  Shows(feed, std::nullopt, "back, before anything is said");
  feed.Note(1, "normal");
  Shows(feed, "normal", "back");
}

// The sync replays the level before the remote reads connected: kept.
void TestAReplayBeforeTheRemoteShowsWithIt() {
  Feed feed;
  feed.Begin(1);
  feed.Note(1, "slow");
  Shows(feed, std::nullopt, "not connected yet");
  feed.NoteRemote(1, true);
  Shows(feed, "slow", "connected");
}

// A read taken before a push answers after it: the push is newer.
void TestAReadLosesToAPushSinceIt() {
  Feed feed;
  feed.Begin(1);
  feed.NoteRemote(1, true);
  const std::uint64_t revision = feed.Revision();
  feed.Note(1, "normal");
  Check(!feed.NoteRead(1, revision, "slow"), "the read is older");
  Shows(feed, "normal", "the push stands");
  Check(feed.NoteRead(1, feed.Revision(), "normal, with numbers"), "a read since applies");
  Shows(feed, "normal, with numbers", "read again");
}

// While the remote is down the DeviceRemote answers from its cache. Neither
// while down, nor once it is back, is that the device's reading.
void TestAReadTakenWhileDownIsDropped() {
  Feed feed;
  feed.Begin(1);
  feed.NoteRemote(1, true);
  feed.Note(1, "slow");
  feed.NoteRemote(1, false);
  const std::uint64_t whileDown = feed.Revision();
  Check(!feed.NoteRead(1, whileDown, "slow"), "answered while down");
  feed.NoteRemote(1, true);
  Check(!feed.NoteRead(1, whileDown, "slow"), "answered once back");
  Shows(feed, std::nullopt, "back");
}

// A session that ended, or another's, changes nothing.
void TestAnotherSessionChangesNothing() {
  Feed feed;
  Check(!feed.Note(0, "slow") && !feed.NoteRemote(0, true), "no session");
  feed.Begin(1);
  feed.NoteRemote(1, true);
  feed.Note(1, "slow");
  const std::uint64_t revision = feed.Revision();
  feed.Begin(2);
  Shows(feed, std::nullopt, "a new session starts unknown");
  Check(!feed.Note(1, "slow") && !feed.NoteRemote(1, true) && !feed.NoteRead(1, revision, "slow"),
        "the last one's late calls");
  Shows(feed, std::nullopt, "the last one's late calls change nothing");
  feed.NoteRemote(2, true);
  feed.Note(2, "normal");
  feed.Begin(0);
  Shows(feed, std::nullopt, "ended");
}

}  // namespace

int main() {
  const struct {
    const char* name;
    void (*run)();
  } tests[] = {
      {"a reading from before a drop is forgotten", TestAReadingFromBeforeADropIsForgotten},
      {"a replay before the remote shows with it", TestAReplayBeforeTheRemoteShowsWithIt},
      {"a read loses to a push since it", TestAReadLosesToAPushSinceIt},
      {"a read taken while down is dropped", TestAReadTakenWhileDownIsDropped},
      {"another session changes nothing", TestAnotherSessionChangesNothing},
  };
  for (const auto& test : tests) {
    const int before = gFailures;
    test.run();
    std::cout << (gFailures == before ? "ok   " : "FAIL ") << test.name << "\n";
  }
  std::cout << gCases << " checks, " << gFailures << " failed\n";
  return gFailures == 0 ? 0 : 1;
}
