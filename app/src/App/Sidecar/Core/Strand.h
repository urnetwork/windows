// A few threads for the sdk's calls, and strands over them. Every call into the
// sdk crosses the C ABI, takes the sdk's locks and turns its answer to and from
// JSON, so none runs on the UI thread. A strand runs its tasks one at a time in
// the order they were posted: a controller opens, is read, is told what the
// person did and closes on one, so its actions reach it in the order made.
//
// Workers starts a thread when none is free and lets it go when nothing is
// queued. Stop refuses tasks from outside and lets what is queued run, and what
// that queues in turn, up to a limit: a quit closes what is open, and an sdk call
// can outlast the app's patience. What has not started by then is dropped, and a
// thread left behind holds only shared state.
//
// Pure and header-only: tools/sidecar-core-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

#include "Posting.h"

namespace urnw::sidecar {

struct WorkersSettings {
  int maxThreadCount = 0;
};

inline WorkersSettings DefaultWorkersSettings() { return {.maxThreadCount = 4}; }

class Workers {
 public:
  explicit Workers(const WorkersSettings& settings) : shared_(std::make_shared<Shared>()) {
    shared_->maxThreadCount = settings.maxThreadCount;
  }
  ~Workers() { Stop(0); }

  Workers(const Workers&) = delete;
  Workers& operator=(const Workers&) = delete;

  // Runs a task on one of the threads. The copy outlives this object safely.
  Post Poster() const {
    return [shared = shared_](Task task) {
      std::scoped_lock lock(shared->stateLock);
      if (shared->dropping || (shared->stopping && Running() != shared.get())) return false;
      shared->tasks.push_back(std::move(task));
      if (shared->maxThreadCount <= shared->threadCount) return true;
      ++shared->threadCount;
      std::thread([shared] { Loop(*shared); }).detach();
      return true;
    };
  }

  // Refuses tasks from outside and waits for what is queued. Whether all of it ran
  // before the wait ran out; what didn't goes on.
  bool Settle(int64_t waitMillis) {
    std::unique_lock lock(shared_->stateLock);
    shared_->stopping = true;
    return shared_->idle.wait_for(lock, std::chrono::milliseconds(waitMillis),
                                  [this] { return shared_->threadCount == 0; });
  }

  // Settle, and what has not started by then is dropped.
  bool Stop(int64_t waitMillis) {
    const bool ran = Settle(waitMillis);
    std::deque<Task> dropped;
    std::unique_lock lock(shared_->stateLock);
    shared_->dropping = true;
    dropped.swap(shared_->tasks);
    lock.unlock();
    return ran;
  }

 private:
  struct Shared {
    int maxThreadCount = 1;
    std::mutex stateLock;
    std::condition_variable idle;
    std::deque<Task> tasks;
    int threadCount = 0;
    bool stopping = false;
    bool dropping = false;
  };

  // Whose task this thread runs, null outside one.
  static const Shared*& Running() {
    static thread_local const Shared* running = nullptr;
    return running;
  }

  static void Loop(Shared& shared) {
    Running() = &shared;
    for (;;) {
      Task task;
      {
        std::scoped_lock lock(shared.stateLock);
        if (shared.tasks.empty()) {
          if (--shared.threadCount == 0) shared.idle.notify_all();
          return;
        }
        task = std::move(shared.tasks.front());
        shared.tasks.pop_front();
      }
      try {
        task();
      } catch (...) {
        // a task handles its own failures; one that throws must not end the app
      }
      // released off the lock: it may hold the last reference to an sdk handle
      task = nullptr;
    }
  }

  const std::shared_ptr<Shared> shared_;
};

// A Post whose tasks run one at a time, in order, on the threads of `over`.
inline Post MakeStrand(Post over) {
  struct Shared {
    explicit Shared(Post over) : over(std::move(over)) {}
    const Post over;
    std::mutex stateLock;
    std::deque<Task> tasks;
    bool running = false;

    // One task a turn, so a busy strand leaves the threads to the others.
    static void Turn(const std::shared_ptr<Shared>& shared) {
      Task task;
      {
        std::scoped_lock lock(shared->stateLock);
        task = std::move(shared->tasks.front());
        shared->tasks.pop_front();
      }
      try {
        task();
      } catch (...) {
      }
      task = nullptr;
      {
        std::scoped_lock lock(shared->stateLock);
        if (shared->tasks.empty()) {
          shared->running = false;
          return;
        }
      }
      if (!shared->over([shared] { Turn(shared); })) shared->Drop();
    }

    void Drop() {
      std::deque<Task> dropped;
      {
        std::scoped_lock lock(stateLock);
        dropped.swap(tasks);
        running = false;
      }
    }
  };
  return [shared = std::make_shared<Shared>(std::move(over))](Task task) {
    {
      std::scoped_lock lock(shared->stateLock);
      shared->tasks.push_back(std::move(task));
      if (shared->running) return true;
      shared->running = true;
    }
    if (shared->over([shared] { Shared::Turn(shared); })) return true;
    shared->Drop();
    return false;
  };
}

}  // namespace urnw::sidecar
