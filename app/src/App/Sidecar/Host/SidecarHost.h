// The app's hold on the sdk's SidecarDesktopHost, which has this computer's Sidecar for
// as long as the app runs (sdk sidecar_desktop_host.go).
//
// The services live in this process and go on with the window closed, until the app ends
// (owner decision, 2026-12-24); where the person's own `ur` runs them already, those are
// used. The sdk's host reads the sign-in itself. It opens the shell and the Sidecar, says
// where they stand, when the app signs its person out and what is said of it then. This
// class passes in what only the app knows, brings the answers onto the UI thread, and
// keeps the pages of one sign-in from the next one's: what it says of a person is drawn
// only for the sign-in that the app itself has (SdkHost's auth epoch).
//
// On the UI thread, but for what MakeLoops gives.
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
#include <vector>

#include "Sdk.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Core/Strand.h"
#include "Sidecar/Host/ComputeBalance.h"

namespace urnw::sidecar::settings {
class SecretBytes;
}

namespace urnw::sidecar {

struct SidecarHostSettings {
  WorkersSettings workers;
};

SidecarHostSettings DefaultSidecarHostSettings();

// What a screen's controller opens on: the Sidecar, and the signed-in member's Api with
// it. The Sidecar is the host's: never close it.
struct Attached {
  urnet::Sidecar sidecar;
  std::shared_ptr<const urnet::Api> api;

  // for a call that takes the sidecar alone
  operator const urnet::Sidecar&() const { return sidecar; }
};

// The hold on ur's daemon, as the pages without a Sidecar draw it: the sdk's
// SidecarDaemonSnapshot, with what a page needs beside it.
struct DaemonView {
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
  // the limit of the network behind actionErrorId, none for another reason
  std::optional<urnet::SidecarLimitText> actionLimit;
  // this process runs the daemon; false while the person's own ur does, or none runs
  bool inApp = false;
  // a computer that is out of the network and still keeps its storage
  bool signedOutStorage = false;
  // null unless it is ready or reconnecting
  std::shared_ptr<const Attached> sidecar;
  // the daemon itself, for a controller that opens from it and needs no sidecar
  // (Screen::HoldFromDaemon): never close it. Null before the first look, and with nobody
  // signed in
  std::shared_ptr<const urnet::SidecarDaemon> daemon;
  // with a sidecar on a computer that isn't in the person's network yet: the host's state
  // "set_up" or "waiting", and its reason
  std::string networkState;
  std::string networkReason;
  // with kUnlock (Core/StateWords.h): only the passphrase that the person set opens the
  // keys, and until when none is tried after too many wrong ones, 0 for no wait
  bool passNeeded = false;
  int64_t retryAtMillis = 0;
  // the apps and browser extensions on this computer that keep the account's sign-in
  // where other programs can read it, each until it is repaired
  std::vector<urnet::SidecarDaemonReadableSignIn> readableSignIns;
};

// What the sdk's host said last.
struct HostView {
  // counts the reads: each one is drawn
  int64_t version = 0;
  // the app's sign-in as it was read (SidecarHost::SetSignIn)
  std::optional<uint64_t> signIn;
  // but for its daemon, which is below
  urnet::SidecarDesktopHostSnapshot said;
  urnet::SidecarShellSnapshot shell;
  DaemonView daemon;
};

// The sdk's SidecarDesktopHost as a ControllerHolder takes it. The host itself lasts as
// long as the app and is SidecarHost's to close: this closes nothing.
class DesktopHost {
 public:
  DesktopHost() = default;
  explicit DesktopHost(std::shared_ptr<const urnet::SidecarDesktopHost> host);
  explicit operator bool() const { return state_ && state_->host && *state_->host; }

  std::shared_ptr<urnet::Sub> addListener(std::function<void()> listener) const;
  HostView getSnapshot() const;
  void start() const {}
  void stop() const {}
  void close() const;

  const urnet::SidecarDesktopHost& host() const { return *state_->host; }
  // The Api of the network space that the host was given last.
  void SetApi(urnet::Api api) const;
  // What is read from now on is for this sign-in of the app's.
  void SetSignIn(std::optional<uint64_t> signIn) const;

 private:
  // The holder's worker alone uses it.
  struct State {
    std::shared_ptr<const urnet::SidecarDesktopHost> host;
    std::shared_ptr<const urnet::Api> api;
    std::optional<uint64_t> signIn;
    std::function<void()> changed;
    int64_t reads = 0;
    // of the host's last snapshot
    std::optional<int64_t> saidVersion;
    urnet::SidecarShellViewController shell;
    std::optional<urnet::Sub> shellSub;
    // of whom the hold is, and its last snapshot's version
    std::string person;
    int64_t daemonVersion = 0;
    std::shared_ptr<const urnet::SidecarDaemon> daemon;
    int64_t sessionId = 0;
    std::shared_ptr<const Attached> attached;
  };
  std::shared_ptr<State> state_;
};

class SidecarHost {
 public:
  struct Callbacks {
    // onto the UI thread; false once the app is quitting
    Post ui;
    // SdkHost::TellSidecarHost, off the UI thread: gives the host the network space and the
    // device of this moment, and answers that space's Api, empty for none
    std::function<urnet::Api(const urnet::SidecarDesktopHost&)> tellHost;
    // SdkHost::OpenMemberApi, off the UI thread: empty where the sign-in has passed
    // meanwhile
    std::function<urnet::Api(uint64_t signIn)> openApi;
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
    // the app ends its sign-in now, without a question
    std::function<void()> signOut;
    // the person had this network deleted here, and the Sidecar's own data of it is gone:
    // the app erases what it keeps by it itself
    std::function<void(const std::string& networkId)> networkDeleted;
    // the shell, or where the daemon stands, changed
    std::function<void()> onChanged;
  };

  SidecarHost(const SidecarHostSettings& settings, Callbacks callbacks);
  ~SidecarHost();

  SidecarHost(const SidecarHost&) = delete;
  SidecarHost& operator=(const SidecarHost&) = delete;

  // Makes the sdk's host, once the sdk is up. `languageTag` is the app's own language.
  void Start(const std::string& languageTag);

  // What the sdk's shell controller last said: the tabs with their badges, the rows
  // of Settings, the areas, the migration bar. The closed gate until it has said
  // more.
  const urnet::SidecarShellSnapshot& shell() const { return view_.shell; }
  bool isOpen() const { return signIn_ && view_.shell.open; }

  // The signed-in session, by SdkHost's auth epoch, or none.
  void SetSignIn(std::optional<uint64_t> signIn);
  std::optional<uint64_t> signIn() const { return signIn_; }
  // The app begins to end its sign-in, and is done with it.
  void BeginSignOut();
  void SignedOut();
  // The window came to the front or left it. In front, Windows' own password prompt
  // opens over it.
  void SetForeground(bool foreground, HWND window);
  // The network space or the session's device is another one.
  void OnSession();

  // What the account says while this computer stays signed in, a SidecarAccountNotice*
  // value, until the person closes it.
  const std::string& accountNoticeId() const { return view_.said.account_notice_id; }
  void DismissAccountNotice();
  // This computer is being cleared of a network that the person just had deleted.
  bool erasing() const { return view_.said.erasing; }
  // What the sign-in page says of the last sign-out, a SidecarSignOutNotice* value with the
  // name that goes with it, until it was said.
  const std::string& signOutNoticeId() const { return view_.said.sign_out_notice_id; }
  const std::string& signOutNoticeName() const { return view_.said.sign_out_notice_name; }
  void SignOutNoticeSeen();

  // Where the daemon stands, for StateWords.h. "starting" until the first look.
  const DaemonView& daemon() const { return view_.daemon; }
  // The daemon's action for the person, by its id: the ones DaemonActionKey has a
  // button for. The others the person does elsewhere, and this does nothing for them.
  void Do(const std::string& actionId);
  // Opens this computer's keys, as the person pressed it: with the passphrase they typed,
  // or with none, by what Windows keeps for them. It goes to the daemon and nowhere else.
  void Unlock(std::shared_ptr<const settings::SecretBytes> pass);
  // Looks again at what keeps a readable sign-in, as the person pressed it.
  void CheckSignIns();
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
  // Opens the question before a sign-out (Shell/SignOutAsk.h). It answers on the UI thread,
  // with null where nothing is open to ask about; the caller closes what it gets, off that
  // thread.
  void OpenSignOut(std::function<void(const std::shared_ptr<urnet::SidecarSignOutViewController>&)> opened);

  // The open sidecar with the member's Api, or null: gate closed, signed out, or none
  // here.
  const std::shared_ptr<const Attached>& attached() const { return view_.daemon.sidecar; }
  // Another number for each sign-in and each sidecar: what opened a controller at another one
  // opens it again.
  uint64_t generation() const { return generation_; }
  // Mail and Bot stop on this computer when the app ends: the person's own ur, which
  // would go on, does not have them.
  bool endsWithApp() const { return !attached() || daemon().inApp; }

  // The signed-in member's Api, for a controller that is there without a sidecar. The
  // answer is called off the UI thread, and is empty once the sign-in has passed.
  std::function<urnet::Api()> ApiOpener() const;
  // Gives a support page's controller the device of the session, whose service keeps logs of
  // its own. Called off the UI thread; nothing where there is no device.
  std::function<void(const urnet::SidecarSupportViewController&)> LogDeviceGiver() const;
  // The sign-in page's two controllers, off the UI thread: the page of each network that is
  // gone, and what earlier sign-ins left here. Each shows nothing where there is nothing.
  std::function<urnet::SidecarDeletedNetworkViewController()> DeletedNetworkOpener() const;
  std::function<urnet::SidecarLeftDataViewController()> LeftDataOpener() const;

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

  using HostHolder = ControllerHolder<DesktopHost, HostView>;

  // Null where there is no host.
  void OnView(const HostHolder::SnapshotPtr& view);
  // Asks the app to do what the host waits for, each once.
  void AskApp(bool itsSignIn);
  // Nothing of a person is drawn.
  void ForgetPerson();
  // Writes where the daemon stands into the app's log, by the sdk's ids.
  void Log();

  const Callbacks callbacks_;
  Workers workers_;
  std::string logged_ = "closed";
  Joined joined_;
  // counts the changes of network, so that a late answer is told from the last one's
  uint64_t switches_ = 0;
  std::optional<uint64_t> signIn_;
  uint64_t generation_ = 0;
  HostView view_;
  // the sign-out that the app was last asked for, and the network it last erased its notes of
  int64_t signOutId_ = 0;
  std::string deletedNetworkId_;
  // the host's, and its end after its last call
  const Loops loops_;
  std::shared_ptr<const urnet::SidecarDesktopHost> host_;
  // on the host's loops too
  ComputeBalance compute_;
  // last, so it closes before what its callback uses
  HostHolder holder_;
};

}  // namespace urnw::sidecar
