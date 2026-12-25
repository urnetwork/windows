// The app's one hold on this computer's sidecar daemon, for the person signed in.
// The sdk's SidecarDaemon does the work: it runs the daemon in this process where the
// person's own `ur` runs none, looks again by itself, attaches, and says where that
// stands and what the person can do about it. Here is only when there is one, and
// that nothing of the last person's outlives them:
//
// - One SidecarDaemon for each sign-in, held by a ControllerHolder: opened and
//   closed off the UI thread in order, so the next never opens before the last is
//   closed, and a snapshot read for the last one is not drawn.
// - generation() moves with every sign-in and every sidecar. What opened a
//   controller at another generation opens it again.
// - The sidecar is told whether the window is in front. A window that is closed to
//   the tray closes nothing: agents work while nobody looks.
//
// Pure and header-only: tools/sidecar-core-tests.cpp runs it over a fake daemon.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

#include "ControllerHolder.h"

namespace urnw::sidecar {

// The sdk's SidecarDaemonSnapshot with the Sidecar it goes with.
template <class Sidecar>
struct DaemonView {
  int64_t version = 0;
  // starting, ready, reconnecting or unavailable
  std::string state = "starting";
  // why, where it is unavailable
  std::string reasonId;
  // the one thing the person can do about it, "" for nothing
  std::string actionId;
  // why the person signed in has no sidecar, for Support's form, also while the daemon
  // starts again: "" with one, before the first look and with nobody signed in
  std::string helpReasonId;
  // the action under way, and why the last one failed
  std::string busyId;
  std::string actionErrorId;
  // this process runs the daemon; false while the person's own ur does, or none runs
  bool inApp = false;
  // of the sidecar: another one is another number
  int64_t generation = 0;
  // null unless it is ready or reconnecting
  std::shared_ptr<const Sidecar> sidecar;
};

// `Daemon` is the sdk's SidecarDaemon, or a fake of it: what a ControllerHolder
// takes, whose snapshot is a DaemonView or has one's fields and more, with retry().
template <class Daemon, class Sidecar>
class Connection {
 public:
  using View = std::decay_t<decltype(std::declval<const Daemon&>().getSnapshot())>;
  using SignIn = uint64_t;

  struct Callbacks {
    // off the UI thread; an empty one where the sign-in has passed meanwhile
    std::function<Daemon(SignIn)> open;
    // tells the sidecar, off the UI thread, where the window is
    std::function<void(const Sidecar&, bool foreground)> tellForeground;
    // a new sidecar is there, off the UI thread
    std::function<void(const Sidecar&)> attached;
    // view() changed
    std::function<void()> onChanged;
  };

  Connection(Loops loops, Callbacks callbacks)
      : callbacks_(std::move(callbacks)),
        daemon_(std::move(loops), [this](const auto& view) { OnView(view); }) {}

  Connection(const Connection&) = delete;
  Connection& operator=(const Connection&) = delete;

  // The person signed in, or nobody.
  void SetSignIn(std::optional<SignIn> signIn) {
    if (signIn == signIn_) return;
    signIn_ = signIn;
    const bool had = view_.sidecar != nullptr;
    view_ = {};
    ++generation_;
    if (signIn) {
      daemon_.Open([open = callbacks_.open, signIn = *signIn] { return open(signIn); });
    } else {
      daemon_.Close();
    }
    if (had && callbacks_.onChanged) callbacks_.onChanged();
  }

  void SetForeground(bool foreground) {
    if (foreground_ == foreground) return;
    foreground_ = foreground;
    TellForeground();
    // whatever was fixed meanwhile was fixed while the window was away
    if (foreground && !view_.sidecar) Retry();
  }

  void Retry() {
    Act([](const Daemon& daemon) { daemon.retry(); });
  }
  // An action of the daemon's, in order, off the UI thread. `otherwise` where there is none
  // (ControllerHolder.h).
  void Act(std::function<void(const Daemon&)> action, std::function<void()> otherwise = {}) {
    daemon_.Act(std::move(action), std::move(otherwise));
  }

  // Calls the sidecar in order with the daemon's own calls, off the UI thread.
  void With(std::function<void(const Sidecar&)> call) {
    if (!view_.sidecar) return;
    daemon_.Act([sidecar = view_.sidecar, call = std::move(call)](const Daemon&) { call(*sidecar); });
  }

  const View& view() const { return view_; }
  const std::shared_ptr<const Sidecar>& sidecar() const { return view_.sidecar; }
  uint64_t generation() const { return generation_; }

 private:
  void OnView(const std::shared_ptr<const View>& view) {
    const std::shared_ptr<const Sidecar> before = view_.sidecar;
    if (view) {
      view_ = *view;
    } else {
      view_ = {};
      view_.state = "unavailable";
    }
    if (view_.sidecar != before) {
      ++generation_;
      if (view_.sidecar) {
        if (callbacks_.attached) With(callbacks_.attached);
        TellForeground();
      }
    }
    if (callbacks_.onChanged) callbacks_.onChanged();
  }

  void TellForeground() {
    if (!callbacks_.tellForeground) return;
    With([tell = callbacks_.tellForeground, foreground = foreground_](const Sidecar& sidecar) {
      tell(sidecar, foreground);
    });
  }

  const Callbacks callbacks_;
  std::optional<SignIn> signIn_;
  bool foreground_ = false;
  View view_;
  uint64_t generation_ = 0;
  // last, so its close is asked for while the rest still stands
  ControllerHolder<Daemon, View> daemon_;
};

}  // namespace urnw::sidecar
