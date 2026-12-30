// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Host/SidecarHost.h"

#include <algorithm>
#include <chrono>
#include <future>
#include <utility>

#include "Log.h"
#include "Sidecar/Areas/Settings/SecretField.h"
#include "Sidecar/Core/StateWords.h"
#include "Sidecar/Shell/Links.h"

namespace urnw::sidecar {

SidecarHostSettings DefaultSidecarHostSettings() { return {.workers = DefaultWorkersSettings()}; }

DesktopHost::DesktopHost(std::shared_ptr<const urnet::SidecarDesktopHost> host) : state_(std::make_shared<State>()) {
  state_->host = std::move(host);
}

std::shared_ptr<urnet::Sub> DesktopHost::addListener(std::function<void()> listener) const {
  state_->changed = listener;
  return std::make_shared<urnet::Sub>(
      state_->host->addListener([listener = std::move(listener)](auto&&...) { listener(); }));
}

void DesktopHost::SetApi(urnet::Api api) const {
  state_->api = api ? std::make_shared<const urnet::Api>(std::move(api)) : nullptr;
}

void DesktopHost::SetSignIn(std::optional<uint64_t> signIn) const {
  state_->signIn = signIn;
  if (state_->changed) state_->changed();
}

void DesktopHost::close() const {
  state_->changed = {};
  state_->shellSub.reset();
  state_->shell = {};
  state_->attached.reset();
  state_->daemon.reset();
}

HostView DesktopHost::getSnapshot() const {
  State& state = *state_;
  HostView view;
  view.version = ++state.reads;
  view.signIn = state.signIn;
  std::optional<urnet::SidecarDesktopHostSnapshot> said = state.host->getSnapshot();
  if (!said) return view;
  if (state.saidVersion != said->version) {
    state.saidVersion = said->version;
    // another network space has another shell, whose badges change without a word of the host
    state.shellSub.reset();
    state.shell = state.host->getShell();
    if (state.shell && state.changed) {
      state.shellSub.emplace(state.shell.addListener([changed = state.changed](auto&&...) { changed(); }));
    }
  }
  if (said->open && state.shell) {
    if (std::optional<urnet::SidecarShellSnapshot> shell = state.shell.getSnapshot()) view.shell = std::move(*shell);
  }

  if (said->session_id == 0) {
    state.attached.reset();
  } else if (!state.attached || state.sessionId != said->session_id) {
    // gone again between the two calls: the change that took it brings a snapshot
    urnet::Sidecar sidecar = state.host->getSidecar(said->session_id);
    state.attached =
        sidecar && state.api ? std::make_shared<const Attached>(Attached{std::move(sidecar), state.api}) : nullptr;
  }
  state.sessionId = said->session_id;

  std::string person = said->network_id + "/" + said->member_id;
  if (!said->daemon) {
    state.daemon.reset();
  } else {
    // a hold counts its snapshots up, so a lower number is another hold's
    if (!state.daemon || person != state.person || said->daemon->version < state.daemonVersion) {
      auto daemon = std::make_shared<const urnet::SidecarDaemon>(state.host->getDaemon());
      state.daemon = *daemon ? std::move(daemon) : nullptr;
    }
    state.daemonVersion = said->daemon->version;
    const urnet::SidecarDaemonSnapshot& hold = *said->daemon;
    view.daemon.state = hold.state;
    view.daemon.reasonId = hold.reason;
    view.daemon.actionId = hold.action;
    view.daemon.helpReasonId = hold.help_reason_id;
    view.daemon.busyId = hold.busy;
    view.daemon.actionErrorId = hold.action_error;
    view.daemon.actionLimit = hold.action_limit;
    view.daemon.inApp = hold.in_app;
    view.daemon.signedOutStorage = hold.signed_out_storage;
    view.daemon.passNeeded = hold.pass_needed;
    if (hold.readable_sign_ins) view.daemon.readableSignIns = *hold.readable_sign_ins;
    if (0 < hold.retry_after_seconds) {
      const auto until = std::chrono::system_clock::now() + std::chrono::seconds(hold.retry_after_seconds);
      view.daemon.retryAtMillis =
          std::chrono::duration_cast<std::chrono::milliseconds>(until.time_since_epoch()).count();
    }
  }
  state.person = std::move(person);
  view.daemon.daemon = state.daemon;
  view.daemon.sidecar = state.attached;
  if (said->state_id == urnet::SidecarAppHostSetUp || said->state_id == urnet::SidecarAppHostWaiting) {
    view.daemon.networkState = said->state_id;
    view.daemon.networkReason = said->reason_id;
  }
  said->daemon.reset();
  view.said = std::move(*said);
  return view;
}

SidecarHost::SidecarHost(const SidecarHostSettings& settings, Callbacks callbacks)
    : callbacks_(std::move(callbacks)),
      workers_(settings.workers),
      loops_(MakeLoops()),
      compute_(loops_),
      holder_(loops_, [this](const HostHolder::SnapshotPtr& view) { OnView(view); }) {}

SidecarHost::~SidecarHost() = default;

void SidecarHost::Start(const std::string& languageTag) {
  if (host_) return;
  urnet::SidecarDesktopHostSettings settings =
      urnet::defaultSidecarDesktopHostSettings().value_or(urnet::SidecarDesktopHostSettings{});
#if defined(_DEBUG)
  settings.developer_switch_allowed = true;
#else
  settings.developer_switch_allowed = false;
#endif
  // no presence signer: Windows has none, and the daemon refuses what needs one in its own words
  auto host = std::make_shared<const urnet::SidecarDesktopHost>(urnet::newSidecarDesktopHost(settings, {}));
  if (!*host) {
    LogError("sidecar: the sdk made no host");
    return;
  }
  host_ = std::move(host);
  host_->setPageOpener(PageOpener(callbacks_.ui));
  host_->setLocale(languageTag);
  holder_.Open([host = host_] { return DesktopHost(host); });
  OnSession();
}

void SidecarHost::OnSession() {
  holder_.Act([tell = callbacks_.tellHost](const DesktopHost& host) {
    if (tell) host.SetApi(tell(host.host()));
  });
}

void SidecarHost::SetSignIn(std::optional<uint64_t> signIn) {
  // what the person who leaves joined with isn't the next one's
  if (joined_.in && (!signIn || (signIn_ && *signIn_ != *signIn))) joined_ = {};
  if (signIn == signIn_) return;
  const bool wasOpen = isOpen();
  // the last person's goes first, with the sidecar it holds
  compute_.Close();
  signIn_ = signIn;
  ++generation_;
  ForgetPerson();
  if (signIn) compute_.Open(ApiOpener());
  holder_.Act([signIn](const DesktopHost& host) { host.SetSignIn(signIn); });
  if (!wasOpen) return;
  Log();
  if (callbacks_.onChanged) callbacks_.onChanged();
}

void SidecarHost::ForgetPerson() {
  view_.shell = {};
  view_.daemon = {};
  view_.said.account_notice_id.clear();
}

void SidecarHost::OnView(const HostHolder::SnapshotPtr& view) {
  const std::shared_ptr<const Attached> before = attached();
  const bool its = view && signIn_ && view->signIn == signIn_;
  view_ = view ? *view : HostView{};
  if (!its) ForgetPerson();
  if (!view) view_.daemon.state = urnet::SidecarDaemonStateUnavailable;
  if (attached() != before) {
    ++generation_;
    compute_.Attach(attached() ? std::shared_ptr<const urnet::Sidecar>(attached(), &attached()->sidecar) : nullptr);
  }
  compute_.SetOn(isOpen());
  Log();
  if (callbacks_.onChanged) callbacks_.onChanged();
  if (view) AskApp(its);
}

void SidecarHost::AskApp(bool itsSignIn) {
  const std::string deleted = view_.said.deleted_network_id;
  if (std::exchange(deletedNetworkId_, deleted) != deleted && !deleted.empty() && callbacks_.networkDeleted) {
    callbacks_.networkDeleted(deleted);
  }
  // nobody who signed in since is signed out
  const int64_t signOut = view_.said.sign_out_id;
  if (!itsSignIn || signOut == 0 || signOut == signOutId_) return;
  signOutId_ = signOut;
  LogInfo("sidecar: the app signs out ({})", signOutNoticeId().empty() ? "nothing to say" : signOutNoticeId());
  if (callbacks_.signOut) callbacks_.signOut();
}

void SidecarHost::BeginSignOut() {
  holder_.Act([](const DesktopHost& host) { host.host().beginSignOut(); });
}

void SidecarHost::SignedOut() {
  holder_.Act([](const DesktopHost& host) { host.host().signedOut(); });
}

void SidecarHost::DismissAccountNotice() {
  view_.said.account_notice_id.clear();
  holder_.Act([](const DesktopHost& host) { host.host().dismissAccountNotice(); });
}

void SidecarHost::SignOutNoticeSeen() {
  view_.said.sign_out_notice_id.clear();
  view_.said.sign_out_notice_name.clear();
  holder_.Act([](const DesktopHost& host) { host.host().noticeSeen(); });
}

void SidecarHost::SetForeground(bool foreground, HWND window) {
  const auto handle = static_cast<int64_t>(reinterpret_cast<intptr_t>(window));
  holder_.Act([foreground, handle](const DesktopHost& host) {
    host.host().setWindow(handle);
    host.host().setForeground(foreground);
  });
}

void SidecarHost::Do(const std::string& actionId) {
  if (actionId == "retry" || actionId == "update_ur") {
    holder_.Act([](const DesktopHost& host) { host.host().retry(); });
  } else if (actionId == "update_app") {
    if (callbacks_.updateApp) callbacks_.updateApp();
  } else if (actionId == "pair") {
    holder_.Act([daemon = daemon().daemon](const DesktopHost&) {
      if (daemon) daemon->pair();
    });
  } else if (actionId == kUnlock) {
    Unlock(nullptr);
  }
}

void SidecarHost::CheckSignIns() {
  holder_.Act([daemon = daemon().daemon](const DesktopHost&) {
    if (daemon) daemon->retry();
  });
}

void SidecarHost::Unlock(std::shared_ptr<const settings::SecretBytes> pass) {
  // the hold that the page showed as they pressed it
  holder_.Act([daemon = daemon().daemon, pass = std::move(pass)](const DesktopHost&) {
    if (!daemon) return;
    std::string typed;
    if (pass) typed.assign(reinterpret_cast<const char*>(pass->data()), static_cast<size_t>(pass->size()));
    // also where the call throws
    const std::shared_ptr<void> cleared(nullptr, [&typed](void*) { ::SecureZeroMemory(typed.data(), typed.size()); });
    daemon->unlock(typed);
  });
}

void SidecarHost::ShowDevices() const {
  if (callbacks_.showDevices) callbacks_.showDevices();
}

void SidecarHost::SwitchNetwork(const std::string& byJwt, std::function<void()> stayed, std::string joinedWith) {
  if (!callbacks_.switchNetwork) return;
  joined_ = {.invite = std::move(joinedWith)};
  callbacks_.switchNetwork(byJwt, [this, at = ++switches_, stayed = std::move(stayed)](bool in) {
    if (!in && stayed) stayed();
    if (at != switches_) return;
    if (!in) {
      joined_ = {};
      return;
    }
    joined_.in = true;
    if (callbacks_.onChanged) callbacks_.onChanged();
  });
}

void SidecarHost::SignInToAccount(std::function<void()> then) const {
  if (callbacks_.signInToAccount) callbacks_.signInToAccount(std::move(then));
}

void SidecarHost::OpenTeamRepair(std::function<void()> returned) const {
  if (callbacks_.openTeamRepair) callbacks_.openTeamRepair(std::move(returned));
}

bool SidecarHost::AsksToBeLetIn() {
  if (!joined_.in || joined_.asked || joined_.invite.empty() || !signIn()) return false;
  joined_.asked = true;
  return true;
}

bool SidecarHost::KeyNeedsBackup(const std::string& networkId) const {
  return callbacks_.keyNeedsBackup && callbacks_.keyNeedsBackup(networkId);
}

void SidecarHost::BackUpKey() const {
  if (callbacks_.backUpKey) callbacks_.backUpKey();
}

void SidecarHost::OpenSignOut(
    std::function<void(const std::shared_ptr<urnet::SidecarSignOutViewController>&)> opened) {
  const auto answer = [ui = callbacks_.ui, opened = std::move(opened)](
                          std::shared_ptr<urnet::SidecarSignOutViewController> controller) {
    ui([opened, controller = std::move(controller)] { opened(controller); });
  };
  holder_.Act(
      [answer](const DesktopHost& host) {
        std::shared_ptr<urnet::SidecarSignOutViewController> controller;
        try {
          controller = std::make_shared<urnet::SidecarSignOutViewController>(host.host().openSignOutViewController());
        } catch (...) {
          LogWarn("sidecar: the question before a sign-out didn't open");
        }
        answer(controller && *controller ? std::move(controller) : nullptr);
      },
      [answer] { answer(nullptr); });
}

std::function<urnet::Api()> SidecarHost::ApiOpener() const {
  return [open = callbacks_.openApi, signIn = signIn()] { return open && signIn ? open(*signIn) : urnet::Api{}; };
}

std::function<void(const urnet::SidecarSupportViewController&)> SidecarHost::LogDeviceGiver() const {
  return [give = callbacks_.giveLogDevice](const urnet::SidecarSupportViewController& controller) {
    if (give) give(controller);
  };
}

std::function<urnet::SidecarDeletedNetworkViewController()> SidecarHost::DeletedNetworkOpener() const {
  return [host = host_] {
    return host ? host->openDeletedNetworkViewController() : urnet::SidecarDeletedNetworkViewController{};
  };
}

std::function<urnet::SidecarLeftDataViewController()> SidecarHost::LeftDataOpener() const {
  return [host = host_] { return host ? host->openLeftDataViewController() : urnet::SidecarLeftDataViewController{}; };
}

void SidecarHost::Log() {
  const DaemonView& view = daemon();
  std::string stands = "closed";
  if (isOpen()) stands = view.reasonId.empty() ? view.state : view.state + ", " + view.reasonId;
  // the sdk looks again every half minute, and says "starting" each time it tries
  const bool again = stands == "starting" && logged_ != "closed";
  if (!again && stands != logged_) {
    LogInfo("sidecar: {}", stands);
    logged_ = std::move(stands);
  }
}

Loops SidecarHost::MakeLoops() const {
  return Loops{.worker = MakeStrand(workers_.Poster()),
               .main = callbacks_.ui,
               .failed = [](const char* call) { LogWarn("sidecar: a view controller's {} failed", call); }};
}

void SidecarHost::BeginEnd(std::chrono::milliseconds budget) {
  urnet::drainSidecarInApp();
  compute_.Close();
  signIn_.reset();
  view_ = {};
  holder_.Close();
  // after the pages' last calls; it blocks until the files are free
  loops_.worker([host = std::exchange(host_, nullptr), end = std::chrono::steady_clock::now() + budget] {
    if (host) {
      const auto closed = std::make_shared<std::promise<void>>();
      host->close([closed](auto&&...) { closed->set_value(); });
      closed->get_future().wait_until(end);
    }
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - std::chrono::steady_clock::now());
    if (!urnet::closeSidecarInApp((std::max)(left.count(), std::chrono::milliseconds::rep{0}))) {
      LogWarn("sidecar: what still runs ends with the process");
    }
  });
}

bool SidecarHost::AwaitEnd(std::chrono::steady_clock::time_point deadline) {
  const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
  if (workers_.Settle((std::max)(left.count(), std::chrono::milliseconds::rep{0}))) return true;
  LogWarn("sidecar: still closing as the app ends");
  return false;
}

}  // namespace urnw::sidecar
