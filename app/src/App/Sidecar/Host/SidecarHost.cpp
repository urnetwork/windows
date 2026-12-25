// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Host/SidecarHost.h"

#include <tuple>
#include <utility>

#include "Log.h"
#include "Sidecar/Core/StateWords.h"

namespace urnw::sidecar {

SidecarHostSettings DefaultSidecarHostSettings() {
  return {.workers = DefaultWorkersSettings(), .endWaitMillis = 1'000};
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
  view.generation = snapshot->generation;
  if (view.state != "ready" && view.state != "reconnecting") {
    attached_.reset();
  } else if (!attached_ || generation_ != view.generation) {
    // gone again between the two calls: the change that took it brings a snapshot
    urnet::Sidecar sidecar = daemon_->getSidecar();
    attached_ = sidecar ? std::make_shared<const Attached>(Attached{std::move(sidecar), api_}) : nullptr;
    generation_ = view.generation;
  }
  view.sidecar = attached_;
  std::tie(view.networkState, view.networkReason) =
      NetworkState(snapshot->network_start, snapshot->waiting, snapshot->waiting_by);
  return view;
}

SidecarHost::SidecarHost(const SidecarHostSettings& settings, Callbacks callbacks)
    : settings_(settings),
      callbacks_(std::move(callbacks)),
      workers_(settings.workers),
      gate_(MakeLoops(),
            {.openShell = callbacks_.openShell,
             .connection = {.open = callbacks_.openDaemon,
                            .tellForeground = [](const Attached& attached,
                                                 bool foreground) { attached.sidecar.setForeground(foreground); },
                            .attached = callbacks_.bindDevice,
                            .onChanged = {}},
             .onChanged = [this] { OnChanged(); }}) {}

SidecarHost::~SidecarHost() = default;

void SidecarHost::SetSignIn(std::optional<uint64_t> signIn) {
  // what the person who leaves joined with isn't the next one's
  if (joined_.in && (!signIn || (this->signIn() && *this->signIn() != *signIn))) joined_ = {};
  gate_.SetSignIn(signIn);
}

void SidecarHost::SetForeground(bool foreground) { gate_.SetForeground(foreground); }

void SidecarHost::OnDevice() {
  if (callbacks_.bindDevice) gate_.connection().With(callbacks_.bindDevice);
}

void SidecarHost::Do(const std::string& actionId) {
  if (actionId == "retry" || actionId == "update_ur") {
    gate_.connection().Retry();
  } else if (actionId == "update_app") {
    if (callbacks_.updateApp) callbacks_.updateApp();
  } else if (actionId == "restart") {
    gate_.connection().Act([](const DesktopDaemon& daemon) { daemon.restart(); });
  } else if (actionId == "pair") {
    gate_.connection().Act([](const DesktopDaemon& daemon) { daemon.pair(); });
  }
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

bool SidecarHost::AsksToBeLetIn() {
  if (!joined_.in || joined_.asked || joined_.invite.empty() || !signIn()) return false;
  joined_.asked = true;
  return true;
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

void SidecarHost::OnChanged() {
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

bool SidecarHost::End() {
  gate_.SetSignIn(std::nullopt);
  if (workers_.Stop(settings_.endWaitMillis)) return true;
  LogWarn("sidecar: the app ends with a sidecar call still running");
  return false;
}

}  // namespace urnw::sidecar
