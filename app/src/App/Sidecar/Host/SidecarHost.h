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
#include <utility>

#include "Sdk.h"
#include "Sidecar/Core/Connection.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Core/Gate.h"
#include "Sidecar/Core/Strand.h"
#include "Sidecar/Host/ComputeBalance.h"

namespace urnw::sidecar::settings {
class SecretBytes;
}

namespace urnw::sidecar {

struct SidecarHostSettings {
  WorkersSettings workers;
  // the least time between two tries of an unpaid Team's set-up that nobody pressed
  std::chrono::steady_clock::duration unpaidTeamRest;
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
  struct View : DaemonView<Attached> {
    // the daemon itself, for a controller that opens from it and needs no sidecar
    // (Screen::HoldFromDaemon): never close it. Null before the first look, and with nobody
    // signed in
    std::shared_ptr<const urnet::SidecarDaemon> daemon;
    // with a sidecar on a computer that isn't in the person's network yet: "set_up" or
    // "waiting", and who can let it in (NetworkState, Core/StateWords.h)
    std::string networkState;
    std::string networkReason;
    // with kUnlock (Core/StateWords.h): only the passphrase that the person set opens the
    // keys, and until when none is tried after too many wrong ones, 0 for no wait
    bool passNeeded = false;
    int64_t retryAtMillis = 0;
    // the limit of the network behind actionErrorId, none for another reason
    std::optional<urnet::SidecarLimitText> actionLimit;
  };

  DesktopDaemon() = default;
  DesktopDaemon(urnet::SidecarDaemon daemon, urnet::Api api)
      : daemon_(std::make_shared<const urnet::SidecarDaemon>(std::move(daemon))),
        api_(std::make_shared<const urnet::Api>(std::move(api))) {}
  explicit operator bool() const { return daemon_ && *daemon_; }

  // Each sidecar has it before anything asks whether a sign-in can begin.
  void SetPageOpener(urnet::SidecarPageOpener opener) { pageOpener_ = std::move(opener); }

  auto addListener(std::function<void()> listener) const {
    return daemon_->addListener([listener = std::move(listener)](auto&&...) { listener(); });
  }
  View getSnapshot() const;
  void start() const {}
  void stop() const {}
  void close() const { daemon_->close(); }

  void retry() const { daemon_->retry(); }
  void pair() const { daemon_->pair(); }
  void unlock(const std::string& pass) const { daemon_->unlock(pass); }
  // The question before this computer is signed out: also where the daemon doesn't answer.
  urnet::SidecarSignOutViewController openSignOut() const { return daemon_->openSignOutViewController(); }

 private:
  // shared with the pages that opened from it, whose controllers end when it is closed
  std::shared_ptr<const urnet::SidecarDaemon> daemon_;
  std::shared_ptr<const urnet::Api> api_;
  urnet::SidecarPageOpener pageOpener_;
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
    // SdkHost::OpenSignedOutDaemon, off the UI thread
    std::function<urnet::SidecarDaemon()> openSignedOutDaemon;
    // SdkHost::BindForwardingDevice, off the UI thread
    std::function<void(const urnet::Sidecar&)> bindDevice;
    // SdkHost::GiveLogDevice, off the UI thread: whose service adds its logs to a message to
    // support
    std::function<void(const urnet::SidecarSupportViewController&)> giveLogDevice;
    // looks for a newer release of this app, and shows the person what it found
    std::function<void()> updateApp;
    // shows the network's devices, the list the app has always had
    std::function<void()> showDevices;
    // signs this network out and in to another of the person's, by its token. They are asked
    // first about what this computer would lose; `done` hears on the UI thread whether they
    // are in, and false too where they keep this one after all.
    std::function<void(const std::string& byJwt, std::function<void(bool in)> done)> switchNetwork;
    // asks the person to sign in to their account again, on a device that stays signed in,
    // and runs `then` once they did
    std::function<void(std::function<void()> then)> signInToAccount;
    // the page where an Owner repairs the sign-in of a Team whose own provider keeps them
    // out, alone over everything; `returned` runs once they closed it
    std::function<void(std::function<void()> returned)> openTeamRepair;
    // whether the network has a key on this computer whose phrase isn't known to be saved,
    // and the page that saves it (BittensorKeyStore.h)
    std::function<bool(const std::string& networkId)> keyNeedsBackup;
    std::function<void()> backUpKey;
    // AppController::DeletingTeam and TeamNotDeleted
    std::function<std::function<void(std::string networkId)>(const std::string& networkId)> deletingTeam;
    std::function<void()> teamNotDeleted;
    // AppController::LeavingTeam
    std::function<std::function<void(std::string networkId)>(const std::string& networkId, const std::string& name)>
        leavingTeam;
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
  // Opens this computer's keys, as the person pressed it: with the passphrase they typed,
  // or with none, by what Windows keeps for them. It goes to the daemon and nowhere else.
  void Unlock(std::shared_ptr<const settings::SecretBytes> pass);
  // Once a Team's plan is on: tries again to set this computer up where that was refused
  // because nobody had bought it yet (kTeamUnpaid, Core/StateWords.h). True if it tries;
  // false, and nothing done, in every other state.
  bool SetUpUnpaidTeam();

  // Team's: the network's devices, and another of the person's networks in this one's
  // place. After the second this sign-in is over, and every page with it, but where the
  // person `stayed`: they are asked first about what this computer would lose.
  void ShowDevices() const;
  // `joinedWith` is the invitation that the person joined that Team with, or nothing: the
  // server knows no more than its first part, and this device asks to be let in with the
  // whole of it. It is a secret: held for this process alone until the page that asks
  // takes it, and dropped where they didn't get in or signed out.
  void SwitchNetwork(const std::string& byJwt, std::function<void()> stayed, std::string joinedWith = {});
  void SignInToAccount(std::function<void()> then) const;
  void OpenTeamRepair(std::function<void()> returned) const;
  // True once, as the person is in the Team that they joined: the page that asks comes by
  // itself then.
  bool AsksToBeLetIn();
  std::string TakeJoinedWith() { return joined_.in ? std::exchange(joined_, {}).invite : std::string(); }

  // Before the Team of this sign-in is deleted: whether that takes a key that nobody can
  // get back, and where it is saved.
  bool KeyNeedsBackup(const std::string& networkId) const;
  void BackUpKey() const;
  // The person confirmed that deletion. What comes back is for the sdk to call once the
  // server deleted the Team, on any thread: the app then erases what this computer has of
  // it and signs out. TeamNotDeleted where the server refused.
  std::function<void(std::string networkId)> DeletingTeam(const std::string& networkId) const;
  void TeamNotDeleted() const;
  // The person confirmed that they leave the Team. What comes back is for the sdk to call
  // once they are out, on any thread: the app then signs out, and says that they left. It
  // erases nothing: the Team is still there, and nobody asked for that.
  std::function<void(std::string networkId)> LeavingTeam(const std::string& networkId, const std::string& name) const;

  // Opens the daemon's sign-out (Shell/SignOutAsk.h). It answers on the UI thread, with
  // null where nobody is there to ask; the caller closes what it gets, off that thread.
  void OpenSignOut(std::function<void(const std::shared_ptr<urnet::SidecarSignOutViewController>&)> opened);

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
  // Gives a support page's controller the device of the session, whose service keeps logs of
  // its own. Called off the UI thread; nothing where there is no device.
  std::function<void(const urnet::SidecarSupportViewController&)> LogDeviceGiver() const;
  // The daemon while nobody is signed in, which the caller closes. The answer is called
  // off the UI thread, and is empty once somebody is.
  std::function<urnet::SidecarDaemon()> SignedOutDaemonOpener() const { return callbacks_.openSignedOutDaemon; }

  // The signed-in member's compute balance, for the bars that draw it. It is there without
  // a sidecar on this computer, and only while the gate is open.
  ComputeBalance& compute() { return compute_; }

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
  struct Joined {
    std::string invite;
    // they are signed in to that Team
    bool in = false;
    // the page that asks was opened
    bool asked = false;
  };

  // Writes where the daemon stands into the app's log, by the sdk's ids.
  void OnChanged();

  const SidecarHostSettings settings_;
  const Callbacks callbacks_;
  Workers workers_;
  std::string logged_ = "closed";
  Joined joined_;
  // the last such try as the window came to the front
  std::chrono::steady_clock::time_point triedUnpaidTeam_{};
  // counts the changes of network, so that a late answer is told from the last one's
  uint64_t switches_ = 0;
  // the gate's, and the daemon's end after its last call
  const Loops loops_;
  Gate<urnet::SidecarShellViewController, urnet::SidecarShellSnapshot, DesktopDaemon, Attached> gate_;
  // on the gate's loops too
  ComputeBalance compute_;
};

}  // namespace urnw::sidecar
