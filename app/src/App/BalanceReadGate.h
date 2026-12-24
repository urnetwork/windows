// The subscription balance read in flight and its deadline (the
// SubscriptionBalanceStore half that needs no WinRT, so it is testable on any
// host: tools/balance-read-gate-tests.cpp). It mirrors the linux app's
// BalanceReadGate.hpp and the fetch deadline of the sdk's
// SubscriptionBalanceViewController, which the other apps read through.
//
// One read is in flight at a time; a caller that asks meanwhile shares it. The
// store used to mark it with a flag that only the read's answer cleared, so a
// read whose answer never came back (a callback the sdk dropped, a TryEnqueue
// that did not queue) kept every later read out, the 30 s poll and Try again
// included, and the Account figures read "0 B" for the whole session (monitor
// alert 213, found on linux, the same flag here).
//
// Now each read has a number and a deadline, 20 s and then a verdict. A read
// still out at its deadline is given up as failed, so the figures show the
// failure with Try again and the next read may start. Its answer can still
// arrive: a balance is applied when it is newer than any applied (a slow link
// still shows one), and a failure is dropped, since the deadline already said
// so. A read answered after a newer one was applied is dropped too: the
// figures never go back.
//
// Header-only and WinRT-free.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>

namespace urnw {

// How long a balance read may go unanswered before it counts as failed.
inline constexpr int64_t kBalanceReadDeadlineMillis = 20 * 1000;

class BalanceReadGate {
 public:
  // What the store does with a read's answer.
  enum class Answer {
    Apply,  // the read in flight answered, or a balance newer than any applied
    Drop,   // a failure of a read given up at its deadline, or an older balance
  };

  // A read starts: its number, or 0 while one is in flight, whose answer serves
  // this caller too.
  uint64_t Begin() {
    if (inFlight_ != 0) return 0;
    inFlight_ = ++lastBegun_;
    return inFlight_;
  }

  bool InFlight() const { return inFlight_ != 0; }

  // Read `read`'s deadline passed. True when it was still in flight: it is
  // given up as failed, and the next read may begin. False once it answered or
  // the session started over.
  bool Expire(uint64_t read) {
    if (read == 0 || read != inFlight_) return false;
    inFlight_ = 0;
    return true;
  }

  // Read `read` answered, `ok` with a balance.
  Answer Answered(uint64_t read, bool ok) {
    const bool current = read != 0 && read == inFlight_;
    if (current) inFlight_ = 0;
    if (!ok) return current ? Answer::Apply : Answer::Drop;
    if (read <= lastApplied_) return Answer::Drop;
    lastApplied_ = read;
    return Answer::Apply;
  }

  // A new session (sign-in, sign-out): nothing in flight, and no read of the
  // session before applies. The numbers keep counting, so none of its reads
  // ever matches again.
  void Reset() {
    inFlight_ = 0;
    lastApplied_ = lastBegun_;
  }

 private:
  uint64_t lastBegun_ = 0;
  uint64_t inFlight_ = 0;
  uint64_t lastApplied_ = 0;
};

}  // namespace urnw
