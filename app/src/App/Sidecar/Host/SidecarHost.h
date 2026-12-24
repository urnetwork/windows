// The app's sidecar, and the gate over all its screens.
//
// Agents, mail and files live in the sidecar daemon, which the sdk runs in this
// process and which goes on with the window closed, until the app ends (owner
// decision, 2026-12-24). Where the person's own `ur` runs one already, that one is
// used and none is run here. For the signed-in session the app holds one
// SidecarDaemon to it (Core/Connection.h; the sdk attaches and keeps the keys). The
// gate is the sdk's one rule for every app, from its shell controller (Core/Gate.h):
// closed until that says open, and until then no daemon is looked for or run and the
// app is what it was.
//
// Who may do what, which states exist and what they say are the sdk's; this class
// connects and closes. On the UI thread, but for what MakeLoops gives.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "Sdk.h"
#include "Sidecar/Core/Connection.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Core/Gate.h"
#include "Sidecar/Core/Strand.h"

namespace urnw::sidecar {

struct SidecarHostSettings {
  WorkersSettings workers;
};

SidecarHostSettings DefaultSidecarHostSettings();

// What a screen's controller opens on: the daemon's sidecar, and the signed-in
// member's Api with it. The sidecar is the daemon's: never close it.
struct Attached {
  urnet::Sidecar sidecar;
  std::shared_ptr<const urnet::Api> api;

  // for a call that takes the sidecar alone
  operator const urnet::Sidecar&() const { return sidecar; }
};

// The sdk's SidecarDaemon as a ControllerHolder takes it: it has no start or stop
// of its own, and each snapshot comes with its Sidecar. The Sidecar is the
// daemon's; nothing here closes it.
class DesktopDaemon {
 public:
  using View = DaemonView<Attached>;

  DesktopDaemon() = default;
  DesktopDaemon(urnet::SidecarDaemon daemon, urnet::Api api)
      : daemon_(std::move(daemon)), api_(std::make_shared<const urnet::Api>(std::move(api))) {}
  explicit operator bool() const { return static_cast<bool>(daemon_); }

  auto addListener(std::function<void()> listener) const {
    return daemon_.addListener([listener = std::move(listener)](auto&&...) { listener(); });
  }
  View getSnapshot() const;
  void start() const {}
  void stop() const {}
  void close() const { daemon_.close(); }

  void retry() const { daemon_.retry(); }
  void pair() const { daemon_.pair(); }

 private:
  urnet::SidecarDaemon daemon_;
  std::shared_ptr<const urnet::Api> api_;
  // the sidecar given last, so the same one stays the same pointer
  mutable int64_t generation_ = 0;
  mutable std::shared_ptr<const Attached> attached_;
};

class SidecarHost {
 public:
  struct Callbacks {
    // onto the UI thread; false once the app is quitting
    Post ui;
    // SdkHost::OpenSidecarShell, off the UI thread: empty where the sign-in has
    // passed meanwhile
    std::function<urnet::SidecarShellViewController(uint64_t signIn)> openShell;
    // SdkHost::OpenSidecarDaemon, off the UI thread: empty where the sign-in has
    // passed meanwhile
    std::function<DesktopDaemon(uint64_t signIn)> openDaemon;
    // SdkHost::OpenMemberApi, off the UI thread: empty where the sign-in has passed
    // meanwhile
    std::function<urnet::Api(uint64_t signIn)> openApi;
    // SdkHost::BindForwardingDevice, off the UI thread
    std::function<void(const urnet::Sidecar&)> bindDevice;
    // looks for a newer release of this app, and shows the person what it found
    std::function<void()> updateApp;
    // shows the network's devices, the list the app has always had
    std::function<void()> showDevices;
    // signs this network out and in to another of the person's, by its token
    std::function<void(const std::string& byJwt)> switchNetwork;
    // the shell, or where the daemon stands, changed
    std::function<void()> onChanged;
  };

  SidecarHost(const SidecarHostSettings& settings, Callbacks callbacks);
  ~SidecarHost();

  SidecarHost(const SidecarHost&) = delete;
  SidecarHost& operator=(const SidecarHost&) = delete;

  // What the sdk's shell controller last said: the tabs with their badges, the rows
  // of Settings, the areas, the migration bar. The closed gate until it has said
  // more.
  const urnet::SidecarShellSnapshot& shell() const { return gate_.shell(); }
  bool isOpen() const { return gate_.isOpen(); }

  // The signed-in session, by SdkHost's auth epoch, or none.
  void SetSignIn(std::optional<uint64_t> signIn);
  std::optional<uint64_t> signIn() const { return gate_.signIn(); }
  // The window came to the front or left it. In front, Windows' own password prompt
  // opens over it.
  void SetForeground(bool foreground, HWND window);
  // The session's device was made: the sidecar's forwarding goes through it.
  void OnDevice();

  // Where the daemon stands, for StateWords.h. "starting" until the first look.
  const DesktopDaemon::View& daemon() const { return gate_.connection().view(); }
  // The daemon's action for the person, by its id: the ones DaemonActionKey has a
  // button for. The others the person does elsewhere, and this does nothing for them.
  void Do(const std::string& actionId);

  // Team's: the network's devices, and another of the person's networks in this one's
  // place. After the second this sign-in is over, and every page with it.
  void ShowDevices() const;
  void SwitchNetwork(const std::string& byJwt) const;

  // The open sidecar with the member's Api, or null: gate closed, signed out, or none
  // here.
  const std::shared_ptr<const Attached>& attached() const { return gate_.connection().sidecar(); }
  uint64_t generation() const { return gate_.connection().generation(); }
  // Mail and Bot stop on this computer when the app ends: the person's own ur, which
  // would go on, does not have them.
  bool endsWithApp() const { return !attached() || daemon().inApp; }

  // The signed-in member's Api, for a controller that is there without a sidecar. The
  // answer is called off the UI thread, and is empty once the sign-in has passed.
  std::function<urnet::Api()> ApiOpener() const;

  // For one ControllerHolder: a strand of its own, and the UI thread.
  Loops MakeLoops() const;

  // The app is ending and its pages are gone: the sidecar takes no more work,
  // finishes the act under way and closes, off the UI thread, in `budget`. The
  // person's own ur goes on.
  void BeginEnd(std::chrono::milliseconds budget);
  // Waits for that until `deadline`. False if it still runs: the caller must then
  // outlive it, as the process does.
  bool AwaitEnd(std::chrono::steady_clock::time_point deadline);

 private:
  // Writes where the daemon stands into the app's log, by the sdk's ids.
  void OnChanged();

  const SidecarHostSettings settings_;
  const Callbacks callbacks_;
  Workers workers_;
  std::string logged_ = "closed";
  // the gate's, and the daemon's end after its last call
  const Loops loops_;
  Gate<urnet::SidecarShellViewController, urnet::SidecarShellSnapshot, DesktopDaemon, Attached> gate_;
};

}  // namespace urnw::sidecar
