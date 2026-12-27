// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Host/SidecarHost.h"

#include <algorithm>
#include <tuple>
#include <utility>

#include "Log.h"
#include "Sidecar/Areas/Settings/SecretField.h"
#include "Sidecar/Core/StateWords.h"
#include "Sidecar/Shell/Links.h"

namespace urnw::sidecar {

SidecarHostSettings DefaultSidecarHostSettings() {
  return {.workers = DefaultWorkersSettings(), .unpaidTeamRest = std::chrono::minutes(1)};
}

DesktopDaemon::View DesktopDaemon::getSnapshot() const {
  View view;
  view.daemon = daemon_;
  const std::optional<urnet::SidecarDaemonSnapshot> snapshot = daemon_->getSnapshot();
  if (!snapshot) return view;
  view.version = snapshot->version;
  view.state = snapshot->state;
  view.reasonId = snapshot->reason;
  view.actionId = snapshot->action;
  view.helpReasonId = snapshot->help_reason_id;
  view.busyId = snapshot->busy;
  view.actionErrorId = snapshot->action_error;
  view.actionLimit = snapshot->action_limit;
  view.inApp = snapshot->in_app;
  view.generation = snapshot->generation;
  if (view.state != "ready" && view.state != "reconnecting") {
    attached_.reset();
  } else if (!attached_ || generation_ != view.generation) {
    // gone again between the two calls: the change that took it brings a snapshot
    urnet::Sidecar sidecar = daemon_->getSidecar();
    if (sidecar && pageOpener_) sidecar.setPageOpener(pageOpener_);
    attached_ = sidecar ? std::make_shared<const Attached>(Attached{std::move(sidecar), api_}) : nullptr;
    generation_ = view.generation;
  }
  view.sidecar = attached_;
  std::tie(view.networkState, view.networkReason) =
      NetworkState(snapshot->network_start, snapshot->waiting, snapshot->waiting_by);
  view.passNeeded = snapshot->pass_needed;
  if (0 < snapshot->retry_after_seconds) {
    const auto until = std::chrono::system_clock::now() + std::chrono::seconds(snapshot->retry_after_seconds);
    view.retryAtMillis = std::chrono::duration_cast<std::chrono::milliseconds>(until.time_since_epoch()).count();
  }
  return view;
}

SidecarHost::SidecarHost(const SidecarHostSettings& settings, Callbacks callbacks)
    : settings_(settings),
      callbacks_(std::move(callbacks)),
      workers_(settings.workers),
      loops_(MakeLoops()),
      gate_(loops_,
            {.openShell = callbacks_.openShell,
             .connection = {.open =
                                [open = callbacks_.openDaemon, ui = callbacks_.ui](uint64_t signIn) {
                                  DesktopDaemon daemon = open ? open(signIn) : DesktopDaemon();
                                  daemon.SetPageOpener(PageOpener(ui));
                                  return daemon;
                                },
                            .tellForeground = [](const Attached& attached,
                                                 bool foreground) { attached.sidecar.setForeground(foreground); },
                            .attached = callbacks_.bindDevice,
                            .onChanged = {}},
             .onChanged = [this] { OnChanged(); },
             .onSidecar =
                 [this](const std::shared_ptr<const Attached>& attached) {
                   compute_.Attach(attached ? std::shared_ptr<const urnet::Sidecar>(attached, &attached->sidecar)
                                            : nullptr);
                 }}),
      compute_(loops_) {}

SidecarHost::~SidecarHost() = default;

void SidecarHost::SetSignIn(std::optional<uint64_t> signIn) {
  // what the person who leaves joined with isn't the next one's
  if (joined_.in && (!signIn || (this->signIn() && *this->signIn() != *signIn))) joined_ = {};
  const bool changes = signIn != this->signIn();
  // the last person's goes first, with the sidecar it holds
  if (changes) compute_.Close();
  gate_.SetSignIn(signIn);
  if (changes && signIn) compute_.Open(ApiOpener());
}

void SidecarHost::SetForeground(bool foreground, HWND window) {
  urnet::setSidecarInAppPromptWindow(foreground ? static_cast<int64_t>(reinterpret_cast<intptr_t>(window)) : 0);
  gate_.SetForeground(foreground);
  // they may have paid in their browser, or somebody else did. Each try makes a client for
  // this computer and removes it again, so a window that comes and goes waits between two
  const auto now = std::chrono::steady_clock::now();
  if (!foreground || now - triedUnpaidTeam_ < settings_.unpaidTeamRest) return;
  if (SetUpUnpaidTeam()) triedUnpaidTeam_ = now;
}

void SidecarHost::OnDevice() {
  if (callbacks_.bindDevice) gate_.connection().With(callbacks_.bindDevice);
}

void SidecarHost::Do(const std::string& actionId) {
  if (actionId == "retry" || actionId == "update_ur") {
    gate_.connection().Retry();
  } else if (actionId == "update_app") {
    if (callbacks_.updateApp) callbacks_.updateApp();
  } else if (actionId == "pair") {
    gate_.connection().Act([](const DesktopDaemon& daemon) { daemon.pair(); });
  } else if (actionId == kUnlock) {
    Unlock(nullptr);
  }
}

void SidecarHost::Unlock(std::shared_ptr<const settings::SecretBytes> pass) {
  gate_.connection().Act([pass = std::move(pass)](const DesktopDaemon& daemon) {
    std::string typed;
    if (pass) typed.assign(reinterpret_cast<const char*>(pass->data()), static_cast<size_t>(pass->size()));
    // also where the call throws
    const std::shared_ptr<void> cleared(nullptr, [&typed](void*) { ::SecureZeroMemory(typed.data(), typed.size()); });
    daemon.unlock(typed);
  });
}

bool SidecarHost::SetUpUnpaidTeam() {
  // the sdk clears the refusal as the next try begins
  if (daemon().actionErrorId != kTeamUnpaid || !daemon().busyId.empty()) return false;
  Do("pair");
  return true;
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

std::function<void(std::string)> SidecarHost::DeletingTeam(const std::string& networkId) const {
  return callbacks_.deletingTeam ? callbacks_.deletingTeam(networkId) : [](std::string) {};
}

std::function<void(std::string)> SidecarHost::LeavingTeam(const std::string& networkId, const std::string& name) const {
  return callbacks_.leavingTeam ? callbacks_.leavingTeam(networkId, name) : [](std::string) {};
}

void SidecarHost::TeamNotDeleted() const {
  if (callbacks_.teamNotDeleted) callbacks_.teamNotDeleted();
}

void SidecarHost::OpenSignOut(
    std::function<void(const std::shared_ptr<urnet::SidecarSignOutViewController>&)> opened) {
  const auto answer = [ui = callbacks_.ui, opened = std::move(opened)](
                          std::shared_ptr<urnet::SidecarSignOutViewController> controller) {
    ui([opened, controller = std::move(controller)] { opened(controller); });
  };
  gate_.connection().Act(
      [answer](const DesktopDaemon& daemon) {
        std::shared_ptr<urnet::SidecarSignOutViewController> controller;
        try {
          controller = std::make_shared<urnet::SidecarSignOutViewController>(daemon.openSignOut());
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

void SidecarHost::OnChanged() {
  compute_.SetOn(isOpen());
  const DesktopDaemon::View& view = daemon();
  std::string stands = "closed";
  if (isOpen()) stands = view.reasonId.empty() ? view.state : view.state + ", " + view.reasonId;
  // the sdk looks again every half minute, and says "starting" each time it tries
  const bool again = stands == "starting" && logged_ != "closed";
  if (!again && stands != logged_) {
    LogInfo("sidecar: {}", stands);
    logged_ = std::move(stands);
  }
  if (callbacks_.onChanged) callbacks_.onChanged();
}

Loops SidecarHost::MakeLoops() const {
  return Loops{.worker = MakeStrand(workers_.Poster()),
               .main = callbacks_.ui,
               .failed = [](const char* call) { LogWarn("sidecar: a view controller's {} failed", call); }};
}

void SidecarHost::BeginEnd(std::chrono::milliseconds budget) {
  urnet::drainSidecarInApp();
  compute_.Close();
  gate_.SetSignIn(std::nullopt);
  // after the daemon's own handle has closed; it blocks until the files are free
  loops_.worker([millis = static_cast<int64_t>(budget.count())] {
    if (!urnet::closeSidecarInApp(millis)) LogWarn("sidecar: what still runs ends with the process");
  });
}

bool SidecarHost::AwaitEnd(std::chrono::steady_clock::time_point deadline) {
  const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
  if (workers_.Settle((std::max)(left.count(), std::chrono::milliseconds::rep{0}))) return true;
  LogWarn("sidecar: still closing as the app ends");
  return false;
}

}  // namespace urnw::sidecar
