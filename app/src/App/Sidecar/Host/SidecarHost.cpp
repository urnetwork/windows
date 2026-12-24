// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Host/SidecarHost.h"

#include <algorithm>
#include <utility>

#include "Log.h"

namespace urnw::sidecar {

SidecarHostSettings DefaultSidecarHostSettings() {
  return {.workers = DefaultWorkersSettings()};
}

DesktopDaemon::View DesktopDaemon::getSnapshot() const {
  View view;
  const std::optional<urnet::SidecarDaemonSnapshot> snapshot = daemon_.getSnapshot();
  if (!snapshot) return view;
  view.version = snapshot->version;
  view.state = snapshot->state;
  view.reasonId = snapshot->reason;
  view.actionId = snapshot->action;
  view.helpReasonId = snapshot->help_reason_id;
  view.busyId = snapshot->busy;
  view.actionErrorId = snapshot->action_error;
  view.inApp = snapshot->in_app;
  view.generation = snapshot->generation;
  if (view.state != "ready" && view.state != "reconnecting") {
    attached_.reset();
  } else if (!attached_ || generation_ != view.generation) {
    // gone again between the two calls: the change that took it brings a snapshot
    urnet::Sidecar sidecar = daemon_.getSidecar();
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
      loops_(MakeLoops()),
      gate_(loops_,
            {.openShell = callbacks_.openShell,
             .connection = {.open = callbacks_.openDaemon,
                            .tellForeground = [](const Attached& attached,
                                                 bool foreground) { attached.sidecar.setForeground(foreground); },
                            .attached = callbacks_.bindDevice,
                            .onChanged = {}},
             .onChanged = [this] { OnChanged(); }}) {}

SidecarHost::~SidecarHost() = default;

void SidecarHost::SetSignIn(std::optional<uint64_t> signIn) { gate_.SetSignIn(signIn); }

void SidecarHost::SetForeground(bool foreground, HWND window) {
  urnet::setSidecarInAppPromptWindow(foreground ? static_cast<int64_t>(reinterpret_cast<intptr_t>(window)) : 0);
  gate_.SetForeground(foreground);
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
  }
}

void SidecarHost::ShowDevices() const {
  if (callbacks_.showDevices) callbacks_.showDevices();
}

void SidecarHost::SwitchNetwork(const std::string& byJwt) const {
  if (callbacks_.switchNetwork) callbacks_.switchNetwork(byJwt);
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

void SidecarHost::BeginEnd(std::chrono::milliseconds budget) {
  urnet::drainSidecarInApp();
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
