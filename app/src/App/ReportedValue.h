// A value the app asks the device for once and that a listener reports too: the
// destination the tray's status says and whether the session is connected
// (SdkHost::BootstrapSession), and the selected location the lists mark
// (SdkHost::SubscribeStats).
//
// The listener is added first and the question asked after it, so no change is
// missed. But a report comes on a thread of its own, and one that comes while
// the question is being answered is newer than the answer. So the answer
// counts only until the first report; after one, the newest report is told
// again in its place.
//
// Each subscription has one of its own, which its listener keeps: a late report
// of a listener already removed says nothing about another one's question.
//
// Pure standard C++ (tools/reported-value-tests.cpp). Safe for concurrent use.
// `tell` runs under the lock, so what was told last is the newest: it must not
// wait for a lock a caller holds, nor come back here.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <mutex>
#include <optional>
#include <utility>

namespace urnw {

template <class T>
class ReportedValue {
 public:
  explicit ReportedValue(std::function<void(const T&)> tell) : tell_(std::move(tell)) {}

  // The listener reported `value`.
  void Reported(T value) {
    std::scoped_lock lock(mutex_);
    reported_ = std::move(value);
    tell_(*reported_);
  }

  // The question, asked after the listener was added, was answered `answer`.
  void Answered(T answer) {
    std::scoped_lock lock(mutex_);
    tell_(reported_ ? *reported_ : answer);
  }

 private:
  std::mutex mutex_;
  std::optional<T> reported_;  // the newest report, none before the first
  const std::function<void(const T&)> tell_;
};

// A state told from two threads: the tunnel's, which the service's own statuses
// tell as they come, and the app too, composed from what the service said last
// (SdkHost::SessionStatus). One composed just before a status came could be
// told after it, and the tray went back to the state from before. So a state is
// composed and told in one piece, and whoever tells a new one has stored what
// composing reads: the state told last is the newest.
//
// `tell` and `compose` run under the lock, as above. Mutex is the spec's to
// replace.
template <class State, class Mutex = std::mutex>
class ToldState {
 public:
  // Before the first Tell.
  void SetTell(std::function<void(const State&)> tell) { tell_ = std::move(tell); }

  // Tells `state`. What composing reads of it is stored before.
  void Tell(const State& state) {
    TellComposed([&state]() -> const State& { return state; });
  }

  // Tells the state `compose` makes of what is stored now.
  template <class Compose>
  void TellComposed(const Compose& compose) {
    std::scoped_lock lock(mutex_);
    if (tell_) tell_(compose());
  }

 private:
  Mutex mutex_;
  std::function<void(const State&)> tell_;
};

}  // namespace urnw
