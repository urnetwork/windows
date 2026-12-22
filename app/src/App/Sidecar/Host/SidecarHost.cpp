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
  const std::optional<urnet::SidecarDaemonSnapshot> snapshot = daemon_.getSnapshot();
  if (!snapshot) return view;
  view.version = snapshot->version;
  view.state = snapshot->state;
  view.reasonId = snapshot->reason;
  view.actionId = snapshot->action;
  view.busyId = snapshot->busy;
  view.actionErrorId = snapshot->action_error;
  view.generation = snapshot->generation;
  if (view.state != "ready" && view.state != "reconnecting") {
    sidecar_.reset();
  } else if (!sidecar_ || generation_ != view.generation) {
    // gone again between the two calls: the change that took it brings a snapshot
    urnet::Sidecar sidecar = daemon_.getSidecar();
    sidecar_ = sidecar ? std::make_shared<const urnet::Sidecar>(std::move(sidecar)) : nullptr;
    generation_ = view.generation;
  }
  view.sidecar = sidecar_;
  return view;
}

SidecarHost::SidecarHost(const SidecarHostSettings& settings, Callbacks callbacks)
    : settings_(settings),
      callbacks_(std::move(callbacks)),
      workers_(settings.workers),
      gate_(MakeLoops(),
            {.openShell = callbacks_.openShell,
             .connection = {.open = [open = callbacks_.openDaemon](
                                        uint64_t signIn) { return DesktopDaemon(open(signIn)); },
                            .tellForeground = [](const urnet::Sidecar& sidecar,
                                                 bool foreground) { sidecar.setForeground(foreground); },
                            .attached = callbacks_.bindDevice,
                            .onChanged = {}},
             .onChanged = callbacks_.onChanged}) {}

SidecarHost::~SidecarHost() = default;

void SidecarHost::SetSignIn(std::optional<uint64_t> signIn) { gate_.SetSignIn(signIn); }

void SidecarHost::SetForeground(bool foreground) { gate_.SetForeground(foreground); }

void SidecarHost::OnDevice() {
  if (callbacks_.bindDevice) gate_.connection().With(callbacks_.bindDevice);
}

void SidecarHost::Do(const std::string& actionId) {
  if (actionId == "retry") {
    gate_.connection().Retry();
  } else if (actionId == "restart") {
    gate_.connection().Act([](const DesktopDaemon& daemon) { daemon.restart(); });
  } else if (actionId == "pair") {
    gate_.connection().Act([](const DesktopDaemon& daemon) { daemon.pair(); });
  }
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
