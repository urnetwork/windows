// Carries the network's routes from the sdk's listener to the thread that installs them.
//
// The listener runs on a thread of the sdk, and a call of it can outlive the session: it may not take the session's
// lock (a teardown holds that while it waits for the sdk) and may not reach the controller. So it only leaves the
// newest list here, under a small lock of its own, and TunnelController's worker applies it under the session's.
// Each session's listener speaks under that session's number; a late word of an earlier one is dropped.
//
// Portable (app/tools/network-routes-tests.cpp).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace urnw::net {

class NetworkRoutesFeed {
 public:
  struct Work {
    uint64_t session = 0;
    // the list as the sdk told it; nothing for "ask the device again"
    std::optional<std::vector<std::string>> routes;
  };

  // A session begins; what an earlier one left is dropped.
  uint64_t Begin() {
    std::scoped_lock lock(mutex_);
    pending_.reset();
    return session_ = ++lastSession_;
  }
  void End() {
    std::scoped_lock lock(mutex_);
    pending_.reset();
    session_ = 0;
  }
  bool Current(uint64_t session) const {
    std::scoped_lock lock(mutex_);
    return session != 0 && session == session_;
  }

  // The listener's word: in place of whatever waits.
  void Tell(uint64_t session, std::vector<std::string> routes) {
    Leave(Work{session, std::move(routes)}, std::chrono::milliseconds{0}, /*replace=*/true);
  }
  // Read the device again after `delay`, unless something waits by then.
  void AskAgainAfter(uint64_t session, std::chrono::milliseconds delay) {
    Leave(Work{session, std::nullopt}, delay, /*replace=*/false);
  }
  // Work that could not be done yet, unless something newer waits.
  void Retry(Work work, std::chrono::milliseconds delay) { Leave(std::move(work), delay, /*replace=*/false); }

  // The next work that is due. Nothing once stopped.
  std::optional<Work> Wait() {
    std::unique_lock lock(mutex_);
    for (;;) {
      if (stopped_) return std::nullopt;
      if (!pending_) {
        wake_.wait(lock);
      } else if (const Clock::time_point due = due_; Clock::now() < due) {
        wake_.wait_until(lock, due);
      } else {
        return std::exchange(pending_, std::nullopt);
      }
    }
  }
  void Stop() {
    {
      std::scoped_lock lock(mutex_);
      stopped_ = true;
      session_ = 0;
      pending_.reset();
    }
    wake_.notify_all();
  }

 private:
  using Clock = std::chrono::steady_clock;

  void Leave(Work work, std::chrono::milliseconds delay, bool replace) {
    {
      std::scoped_lock lock(mutex_);
      if (stopped_ || work.session == 0 || work.session != session_ || (pending_ && !replace)) return;
      pending_ = std::move(work);
      due_ = Clock::now() + delay;
    }
    wake_.notify_all();
  }

  mutable std::mutex mutex_;
  std::condition_variable wake_;
  uint64_t session_ = 0;  // 0 between sessions
  uint64_t lastSession_ = 0;
  std::optional<Work> pending_;
  Clock::time_point due_{};
  bool stopped_ = false;
};

}  // namespace urnw::net
