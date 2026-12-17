// Executable spec for a start connect waiting on its balance
// (App/StartConnectWait.h, owner report 2026-10-16): the sdk's start gate
// reads a stale balance and answers the gesture once it has. The wait shows as
// connecting; a repeated tap does not stack; a disconnect or a sign-out during
// the wait ends it, and the start never connects then, even when the gate's
// answer was already on its way; a refused start goes back to the reported
// status before the upgrade path opens; an admitted one keeps connecting into
// its connect with no step back in between. Run on any host with a C++20
// compiler:
//
//   c++ -std=c++20 -I ../src/App start-connect-wait-tests.cpp -o /tmp/scw && /tmp/scw
//
// The host is modeled as SdkHost runs it (AdmitStartConnect, WaitForGate,
// StartGateAnswered, BlockedByBalance, TellStartWaitOutcome, CancelStartWait,
// Disconnect, Logout), and those lines are pinned in SdkHost.cpp by
// tests/start_connect_wait_test.go. The sdk's gate is modeled as it answers a
// waiting gesture: once, ending the one before it when a newer gesture comes,
// with its answer posted to the UI thread, where it runs later. Nothing here
// waits on a clock.
//
// SPDX-License-Identifier: MPL-2.0

#include <functional>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "StartConnectWait.h"

using urnw::StartConnectWait;
using urnw::StartWaitChange;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

std::string Join(const std::vector<std::string>& items) {
  std::string out;
  for (const std::string& item : items) {
    if (!out.empty()) out += ", ";
    out += item;
  }
  return "[" + out + "]";
}

const char* Name(StartWaitChange change) {
  switch (change) {
    case StartWaitChange::Waiting: return "waiting";
    case StartWaitChange::Admitted: return "admitted";
    case StartWaitChange::Ended: return "ended";
  }
  return "?";
}

// The sdk start gate's answer to a gesture (ConnectStartGate.AdmitConnect).
enum class Gate { Admitted, Blocked, Waiting };

// SdkHost's start gate and its connect entry point, with the sdk's gate and
// the UI thread's queue. `events` records what the views were told and what
// reached the sdk, in order.
struct Host {
  StartConnectWait wait;
  // what the sdk answers a gesture now
  Gate gate = Gate::Waiting;
  // the sdk's one waiting gesture: the token its answer goes with
  bool sdkWaiting = false;
  std::uint64_t sdkToken = 0;
  // answers posted to the UI thread, not run yet
  std::vector<std::function<void()>> posted;
  std::function<void()> waitAgain;
  bool retrying = false;  // SdkHost::RetryRefusedConnect
  std::vector<std::string> events;

  void Tell(StartWaitChange change) { events.push_back(Name(change)); }

  // SdkHost::TellStartWaitOutcome
  void TellOutcome(bool admitted) {
    StartWaitChange change = StartWaitChange::Ended;
    if (wait.TakeOutcome(admitted, change)) Tell(change);
  }

  // the sdk answers its waiting gesture, posted to the UI thread
  void SdkAnswer(const std::string& answer) {
    if (!sdkWaiting) return;
    sdkWaiting = false;
    const std::uint64_t token = sdkToken;
    posted.push_back([this, token, answer] { GateAnswered(token, answer); });
  }

  // the UI thread runs what was posted
  void RunPosted() {
    auto run = std::move(posted);
    posted.clear();
    for (auto& f : run) f();
  }

  // SdkHost::WaitForGate
  std::uint64_t WaitForGate(std::function<void()> again) {
    const auto token = wait.Begin();
    waitAgain = std::move(again);
    Tell(StartWaitChange::Waiting);
    return token;
  }

  // SdkHost::StartGateAnswered
  void GateAnswered(std::uint64_t token, const std::string& answer) {
    if (!wait.Settle(token)) return;
    auto again = std::move(waitAgain);
    waitAgain = nullptr;
    if (answer == "ADMITTED") {
      retrying = true;
      if (again) again();
      retrying = false;
      StartWaitChange change = StartWaitChange::Ended;
      if (wait.TakeUnanswered(change)) Tell(change);
      return;
    }
    if (answer == "BLOCKED") {
      Blocked();
      return;
    }
    TellOutcome(false);
  }

  // SdkHost::BlockedByBalance
  void Blocked() {
    TellOutcome(false);
    events.push_back("upgrade path");
  }

  // SdkHost::AdmitStartConnect: a newer gesture ends the sdk's waiting one
  bool Admit(std::function<void()> again) {
    if (retrying) {
      TellOutcome(true);
      return true;
    }
    SdkAnswer("ENDED");
    switch (gate) {
      case Gate::Admitted:
        TellOutcome(true);
        return true;
      case Gate::Blocked:
        Blocked();
        return false;
      case Gate::Waiting:
        sdkWaiting = true;
        sdkToken = WaitForGate(std::move(again));
        return false;
    }
    return false;
  }

  // SdkHost::ConnectBestAvailable
  void Connect() {
    if (!Admit([this] { Connect(); })) return;
    events.push_back("connect");
  }

  // SdkHost::CancelStartWait: the sdk's waiting gesture ends too. An answer
  // already on its way is stopped by the wait's token alone.
  void CancelWait() {
    SdkAnswer("ENDED");
    if (wait.Cancel()) Tell(StartWaitChange::Ended);
  }

  // SdkHost::Disconnect
  void Disconnect() {
    CancelWait();
    events.push_back("disconnect");
  }

  // SdkHost::Logout
  void SignOut() {
    CancelWait();
    events.push_back("sign out");
  }

  int Count(const std::string& event) const {
    int n = 0;
    for (const auto& e : events) n += e == event;
    return n;
  }
};

void TestATapWaitingOnItsBalanceShowsConnectingThenConnects() {
  Host host;
  host.Connect();
  Check(host.events == std::vector<std::string>{"waiting"},
        "a tap on a stale balance shows connecting at once: " + Join(host.events));
  Check(host.wait.Waiting(), "the start waits");
  host.SdkAnswer("ADMITTED");
  host.RunPosted();
  Check(host.events == std::vector<std::string>{"waiting", "admitted", "connect"},
        "admitted: connecting is kept into the connect, with no step back: " +
            Join(host.events));
  Check(!host.wait.Waiting(), "the wait is over");
}

void TestARepeatedTapDoesNotStack() {
  Host host;
  host.Connect();
  host.Connect();
  host.Connect();
  host.SdkAnswer("ADMITTED");
  host.RunPosted();
  Check(host.Count("connect") == 1 && host.Count("ended") == 0,
        "three taps during one wait connect once, and the older taps' answers tell nothing: " +
            Join(host.events));
  Check(host.Count("admitted") == 1, "and say admitted once: " + Join(host.events));
}

void TestADisconnectDuringTheWaitEndsIt() {
  Host host;
  host.Connect();
  // the gate admitted it, and its answer is on its way to the UI thread
  host.SdkAnswer("ADMITTED");
  host.Disconnect();
  Check(host.events == std::vector<std::string>{"waiting", "ended", "disconnect"},
        "the disconnect ends the wait and the view goes back: " + Join(host.events));
  host.RunPosted();
  Check(host.Count("connect") == 0,
        "the start never connects after the user's disconnect: " + Join(host.events));
}

void TestASignOutDuringTheWaitEndsIt() {
  Host host;
  host.Connect();
  host.SdkAnswer("ADMITTED");
  host.SignOut();
  host.RunPosted();
  Check(host.Count("connect") == 0,
        "the start never connects after the sign-out, though the gate's answer was "
        "already on its way: " +
            Join(host.events));
  Check(host.Count("ended") == 1, "the view goes back once: " + Join(host.events));
}

void TestARefusedStartGoesBackBeforeTheUpgradePath() {
  Host host;
  host.Connect();
  host.SdkAnswer("BLOCKED");
  host.RunPosted();
  Check(host.events == std::vector<std::string>{"waiting", "ended", "upgrade path"},
        "refused: back to the reported status before the upgrade path opens: " +
            Join(host.events));
  Check(host.Count("connect") == 0, "and nothing connects");
}

void TestAnAdmittedStartRunsPastTheGate() {
  Host host;
  host.Connect();
  host.SdkAnswer("ADMITTED");
  // the gate would read the balance again now: the answer stands
  host.gate = Gate::Waiting;
  host.RunPosted();
  Check(host.events == std::vector<std::string>{"waiting", "admitted", "connect"},
        "an admitted start connects past the gate, never waiting again: " + Join(host.events));
}

void TestAStartTheGateEndsGoesBack() {
  Host host;
  host.Connect();
  // a newer tap the gate admits at once ends the waiting one
  host.gate = Gate::Admitted;
  host.Connect();
  host.RunPosted();
  Check(host.Count("connect") == 1, "the newer tap connects once: " + Join(host.events));
  Check(!host.wait.Waiting(), "the ended wait is over: " + Join(host.events));
}

void TestARetryThroughTheWaitIsOneGesture() {
  Host host;
  // the connect page's Retry: its gesture disconnects, then connects
  host.sdkWaiting = true;
  host.sdkToken = host.WaitForGate([&host] {
    host.Disconnect();
    host.Connect();
  });
  host.SdkAnswer("ADMITTED");
  host.RunPosted();
  Check(host.events ==
            std::vector<std::string>{"waiting", "disconnect", "admitted", "connect"},
        "a retry's own disconnect does not end the start it is part of: " +
            Join(host.events));
}

void TestAGestureThatReturnsFirstGoesBack() {
  Host host;
  // a re-click of the location already connected returns before the gate
  host.sdkWaiting = true;
  host.sdkToken = host.WaitForGate([] {});
  host.SdkAnswer("ADMITTED");
  host.RunPosted();
  Check(host.events == std::vector<std::string>{"waiting", "ended"},
        "a start that never reaches the gate goes back once: " + Join(host.events));
}

void TestATapThatDidNotWaitTellsNothing() {
  Host host;
  host.gate = Gate::Admitted;
  host.Connect();
  host.Disconnect();
  Check(host.events == std::vector<std::string>{"connect", "disconnect"},
        "a gesture that did not wait tells the views nothing: " + Join(host.events));
}

}  // namespace

int main() {
  TestATapWaitingOnItsBalanceShowsConnectingThenConnects();
  TestARepeatedTapDoesNotStack();
  TestADisconnectDuringTheWaitEndsIt();
  TestASignOutDuringTheWaitEndsIt();
  TestARefusedStartGoesBackBeforeTheUpgradePath();
  TestAnAdmittedStartRunsPastTheGate();
  TestAStartTheGateEndsGoesBack();
  TestARetryThroughTheWaitIsOneGesture();
  TestAGestureThatReturnsFirstGoesBack();
  TestATapThatDidNotWaitTellsNothing();
  std::cout << (gCases - gFailures) << "/" << gCases << " start connect wait checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
