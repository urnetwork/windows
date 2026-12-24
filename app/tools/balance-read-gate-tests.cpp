// Executable spec for the subscription balance read in flight and its deadline
// (App/BalanceReadGate.h; monitor alert 213, found on linux). A read whose
// answer never came back (a callback the sdk dropped, a TryEnqueue that did
// not queue) left the store's in-flight flag set, every later read returned at
// once, and the Account figures stayed as they were for the whole session. Now
// a read still out at its 20 s deadline is given up as failed, the next read
// may start, and its late answer is applied only when it is a balance newer
// than any applied. The store's wiring through the gate is read as text by
// tests/balance_read_gate_test.go. Run on any host with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App balance-read-gate-tests.cpp -o /tmp/balance-read-gate-tests && /tmp/balance-read-gate-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <string>

#include "BalanceReadGate.h"

using urnw::BalanceReadGate;
using urnw::kBalanceReadDeadlineMillis;

namespace {

// failed and run checks, for the summary line
int gFailures = 0;
int gCases = 0;

// Counts one check, and prints `what` when it does not hold.
void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << std::endl;
  }
}

// The report: the balance read's answer never came back. Before, the store's
// flag was set by the read and cleared only by its answer, so every later read
// (the 30 s poll, Try again, a window show) returned at once, for good.
void TestAReadWithNoAnswerIsGivenUpAtItsDeadline() {
  // control: the rule before this change
  bool loadingBefore = false;
  const auto fetchBefore = [&loadingBefore]() -> bool {
    if (loadingBefore) return false;  // returned at once
    loadingBefore = true;             // cleared only by the answer
    return true;
  };
  Check(fetchBefore(), "control: the first read starts");
  bool everyLaterReadKeptOut = true;
  for (int poll = 0; poll < 100; ++poll) everyLaterReadKeptOut &= !fetchBefore();
  Check(everyLaterReadKeptOut, "control: with no answer, every later read was kept out");

  BalanceReadGate gate;
  const uint64_t first = gate.Begin();
  Check(first != 0, "the first read starts");
  Check(gate.InFlight(), "and is in flight");
  Check(gate.Begin() == 0, "a caller meanwhile shares the read in flight");
  Check(gate.Expire(first), "no answer by its deadline: given up as failed");
  Check(!gate.InFlight(), "nothing is in flight after the deadline");
  Check(!gate.Expire(first), "the deadline fails it once");
  const uint64_t second = gate.Begin();
  Check(second != 0 && second != first, "the next poll or Try again reads again");
  Check(gate.Answered(second, /*ok=*/true) == BalanceReadGate::Answer::Apply,
        "and its answer lands as ever");
  Check(!gate.InFlight(), "nothing is in flight after the answer");
  Check(kBalanceReadDeadlineMillis == 20 * 1000, "the deadline is 20 s");
}

// An answer that comes back is the read's as before: a failure is applied
// (the plan and the figures turn failed), a balance is applied, and the
// deadline after it changes nothing.
void TestTheAnswerInFlightIsApplied() {
  BalanceReadGate gate;
  const uint64_t failed = gate.Begin();
  Check(gate.Answered(failed, /*ok=*/false) == BalanceReadGate::Answer::Apply,
        "a failure in flight is applied");
  Check(!gate.InFlight(), "and ends the read");
  Check(!gate.Expire(failed), "its deadline after it changes nothing");

  const uint64_t loaded = gate.Begin();
  Check(gate.Answered(loaded, /*ok=*/true) == BalanceReadGate::Answer::Apply,
        "a balance in flight is applied");
  Check(!gate.Expire(loaded), "its deadline after it changes nothing");
}

// A read given up at its deadline can still answer. A balance newer than any
// applied lands (a slow link still shows one), its failure is dropped (the
// deadline said so already), and a balance older than one applied is dropped:
// the figures never go back.
void TestAnAnswerAfterItsDeadline() {
  BalanceReadGate gate;
  const uint64_t a = gate.Begin();
  Check(gate.Expire(a), "a read runs past its deadline");
  Check(gate.Answered(a, /*ok=*/false) == BalanceReadGate::Answer::Drop,
        "its late failure is dropped");

  const uint64_t b = gate.Begin();
  Check(gate.Expire(b), "another read runs past its deadline");
  const uint64_t c = gate.Begin();
  Check(gate.Answered(b, /*ok=*/true) == BalanceReadGate::Answer::Apply,
        "its late balance lands while nothing newer has");
  Check(gate.InFlight(), "and the newer read stays in flight");
  Check(gate.Begin() == 0, "which a caller still shares");
  Check(gate.Answered(c, /*ok=*/true) == BalanceReadGate::Answer::Apply,
        "the newer read lands after it");
  Check(!gate.InFlight(), "nothing is in flight after it");

  const uint64_t d = gate.Begin();
  Check(gate.Expire(d), "a read runs past its deadline");
  const uint64_t e = gate.Begin();
  Check(gate.Answered(e, /*ok=*/true) == BalanceReadGate::Answer::Apply,
        "a newer read lands first");
  Check(gate.Answered(d, /*ok=*/true) == BalanceReadGate::Answer::Drop,
        "the older balance after it is dropped");
}

// A sign-in or sign-out starts over: nothing is in flight, and no read of the
// session before is applied or expires, even one that was still out.
void TestANewSessionForgetsTheReadsBefore() {
  BalanceReadGate gate;
  const uint64_t before = gate.Begin();
  gate.Reset();
  Check(!gate.InFlight(), "a new session has nothing in flight");
  Check(!gate.Expire(before), "the session before's read does not expire into it");
  Check(gate.Answered(before, /*ok=*/true) == BalanceReadGate::Answer::Drop,
        "nor does its balance land");
  Check(gate.Answered(before, /*ok=*/false) == BalanceReadGate::Answer::Drop,
        "nor its failure");
  const uint64_t now = gate.Begin();
  Check(now != 0 && now != before, "this session's first read starts at once");
  Check(gate.Answered(now, /*ok=*/true) == BalanceReadGate::Answer::Apply,
        "and its answer lands");
}

}  // namespace

// Runs every case, prints the summary, and fails on any failed check.
int main() {
  TestAReadWithNoAnswerIsGivenUpAtItsDeadline();
  TestTheAnswerInFlightIsApplied();
  TestAnAnswerAfterItsDeadline();
  TestANewSessionForgetsTheReadsBefore();
  std::cout << (gCases - gFailures) << "/" << gCases << " balance read gate checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
