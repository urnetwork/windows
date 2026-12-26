// The gate over the sidecar's screens, and the connection behind it.
//
// Whether the shell is open is the sdk's one rule for every app, its
// SidecarShellViewController's: each sign-in opens one, and until its snapshot
// says open the default stands, which is closed. While it is closed no daemon is
// looked for or started, no screen is made, and the app is what it was. A snapshot
// that closes it, a sign-out and another sign-in close the daemon at once.
//
// The controller counts the badges and the migration bar from the attached
// Sidecar, and lets go of it before it is closed: both are held on one strand, so
// what is asked first is done first.
//
// UI thread only. Header-only: tools/sidecar-core-tests.cpp runs it over fakes.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>

#include "Connection.h"
#include "ControllerHolder.h"

namespace urnw::sidecar {

// `Shell` is the sdk's SidecarShellViewController and `Snapshot` its snapshot, or
// fakes of them; `Daemon` and `Sidecar` are Connection's.
template <class Shell, class Snapshot, class Daemon, class Sidecar>
class Gate {
 public:
  using DaemonConnection = Connection<Daemon, Sidecar>;
  using SignIn = uint64_t;

  struct Callbacks {
    // off the UI thread; an empty one where the sign-in has passed meanwhile
    std::function<Shell(SignIn)> openShell;
    // but for its onChanged, which is the gate's
    typename DaemonConnection::Callbacks connection;
    // shell() or connection().view() changed
    std::function<void()> onChanged;
    // the sidecar that the controllers beside the gate's may hold, null before that one closes:
    // what they ask of `loops` in it is done before the close
    std::function<void(const std::shared_ptr<const Sidecar>&)> onSidecar = {};
  };

  // `loops` serves the controller and the daemon, in order.
  Gate(Loops loops, Callbacks callbacks)
      : openShell_(std::move(callbacks.openShell)),
        onChanged_(std::move(callbacks.onChanged)),
        onSidecar_(std::move(callbacks.onSidecar)),
        connection_(loops, Listening(std::move(callbacks.connection))),
        shell_(loops, [this](const auto& snapshot) { OnShell(snapshot); }) {}

  Gate(const Gate&) = delete;
  Gate& operator=(const Gate&) = delete;

  // What the controller last said of this sign-in, else the closed gate.
  const Snapshot& shell() const { return snapshot_; }
  bool isOpen() const { return signIn_ && snapshot_.open; }

  void SetSignIn(std::optional<SignIn> signIn) {
    if (signIn == signIn_) return;
    const bool wasOpen = isOpen();
    signIn_ = signIn;
    snapshot_ = {};
    Follow();
    if (signIn) {
      shell_.Open([open = openShell_, signIn = *signIn] { return open(signIn); });
    } else {
      shell_.Close();
    }
    if (wasOpen && onChanged_) onChanged_();
  }
  std::optional<SignIn> signIn() const { return signIn_; }

  // The window came to the front, or left it: the network's answer may have
  // changed meanwhile.
  void SetForeground(bool foreground) {
    if (foreground && !foreground_) {
      shell_.Act([](const Shell& shell) { shell.refreshAvailability(); });
    }
    foreground_ = foreground;
    connection_.SetForeground(foreground);
  }

  DaemonConnection& connection() { return connection_; }
  const DaemonConnection& connection() const { return connection_; }

 private:
  typename DaemonConnection::Callbacks Listening(typename DaemonConnection::Callbacks callbacks) {
    callbacks.onChanged = [this] {
      Attach(connection_.sidecar());
      if (onChanged_) onChanged_();
    };
    return callbacks;
  }

  void OnShell(const std::shared_ptr<const Snapshot>& snapshot) {
    snapshot_ = snapshot ? *snapshot : Snapshot{};
    Follow();
    if (onChanged_) onChanged_();
  }

  void Follow() {
    if (!isOpen()) Attach(nullptr);
    connection_.SetSignIn(isOpen() ? signIn_ : std::nullopt);
  }

  void Attach(const std::shared_ptr<const Sidecar>& sidecar) {
    if (sidecar == attached_) return;
    attached_ = sidecar;
    shell_.Act([sidecar](const Shell& shell) {
      if (sidecar) {
        shell.attachSidecar(*sidecar);
      } else {
        shell.attachSidecar(Sidecar{});
      }
    });
    if (onSidecar_) onSidecar_(sidecar);
  }

  const std::function<Shell(SignIn)> openShell_;
  const std::function<void()> onChanged_;
  const std::function<void(const std::shared_ptr<const Sidecar>&)> onSidecar_;
  std::optional<SignIn> signIn_;
  bool foreground_ = false;
  Snapshot snapshot_;
  // the sidecar the controller has
  std::shared_ptr<const Sidecar> attached_;
  DaemonConnection connection_;
  // last, so it closes first: before the sidecar it holds
  ControllerHolder<Shell, Snapshot> shell_;
};

}  // namespace urnw::sidecar
