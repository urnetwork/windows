// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Host/SidecarHost.h"

#include <utility>

#include "Log.h"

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

void SidecarHost::SwitchNetwork(const std::string& byJwt, std::string joinedWith) {
  if (!callbacks_.switchNetwork) return;
  joined_ = {.invite = std::move(joinedWith)};
  callbacks_.switchNetwork(byJwt, [this, at = ++switches_](bool in) {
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
