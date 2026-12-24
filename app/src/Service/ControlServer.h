// Bridges the control pipe to the TunnelController: parses requests, drives the
// tunnel, and pushes state-change events back to the app.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "PipeAccess.h"
#include "PipeServer.h"
#include "ServiceDiagnostics.h"
#include "TunnelController.h"

namespace urnw {

class ControlServer {
 public:
  // Clamp this whole process to rpc-only: every start_tunnel is served as
  // StartMode::RpcOnly whatever it asked for, so no request from any client can
  // make this instance write a route. Set from `urnetworkd console --rpc-only`
  // BEFORE Start(). The clamp is one-way — nothing turns it back off — so a
  // process launched this way cannot become able to touch the network later.
  void ClampToRpcOnly() { tunnel_.ClampToRpcOnly(); }

  // Staged bring-up: every start_tunnel stops after step N of 8 and unwinds
  // through the ordinary teardown. Set from `urnetworkd console
  // --stop-after=<N>` BEFORE Start(), like the clamp above and for the same
  // reason — the flag must be in force before the pipe can accept a request,
  // not consulted per request. See TunnelController::SetStopAfterStep; it
  // narrows the sequence and can never widen it, including past the rpc-only
  // clamp when both are set.
  void SetStopAfterStep(int step) { tunnel_.SetStopAfterStep(step); }
  // The kept kill switch at start, before the pipe serves
  // (TunnelController::RestoreKillSwitchFloor).
  void RestoreKillSwitchFloor() { tunnel_.RestoreKillSwitchFloor(); }

  // See TunnelController::CheckClock.
  bool CheckClock() { return tunnel_.CheckClock(); }

  bool Start();
  // The service's stop. `systemStop`: an administrator's stop (main.cpp
  // StopIsSystemStop, ServiceStop.h), which lifts the kill switch's floor until
  // the user connects (TunnelController::SystemStop); otherwise
  // TunnelController::Stop, which keeps the lockdown floor.
  void Stop(bool systemStop = false);

 private:
  nlohmann::json Handle(const nlohmann::json& request);
  void PushState();
  // What the service holds for its controller now (pipeaccess::Gate).
  pipeaccess::ServiceActivity Activity();

  // The lines "send feedback with logs" uploads, written at the RPC boundary:
  // every pushed state (PushState), every start_tunnel and every upload_logs
  // the service carries. Declared first, so it is destroyed last: a push from
  // the pipe or the tunnel can reach it until both are gone.
  ServiceDiagnostics diagnostics_;
  TunnelController tunnel_;
  // The interactive user this service serves; the pipe's accept thread alone
  // reads and changes it, through the admission set in Start().
  pipeaccess::Gate gate_;
  PipeServer pipe_;
};

}  // namespace urnw
