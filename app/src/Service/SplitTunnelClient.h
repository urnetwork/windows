// User-mode client for the split-tunnel driver. On Open() it registers + starts
// the kernel driver on demand (the MSI ships only SplitTunnel.sys next to the
// service; the service owns the driver's lifecycle), opens its device, and
// pushes the excluded-app set and physical-interface addresses via IOCTL.
// Close() unloads + deregisters it. If the driver isn't shipped or won't load,
// all operations are graceful no-ops so the tunnel still works, and Open() says
// why (Common/AppSplit.h): the service reports it in every status, so the app
// shows per-app split tunneling as unavailable instead of drawing rules that
// nothing applies.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "AppSplit.h"

namespace urnw {

class SplitTunnelClient {
 public:
  SplitTunnelClient() = default;
  ~SplitTunnelClient();

  SplitTunnelClient(const SplitTunnelClient&) = delete;
  SplitTunnelClient& operator=(const SplitTunnelClient&) = delete;

  // MOVABLE so a teardown can take ownership of the open device away from the
  // long-lived member and close it somewhere the caller is not obliged to wait
  // for. Close() ends in StopAndRemoveDriverService(), which is SCM RPC
  // (OpenSCManager/ControlService/DeleteService) and can block; on the shutdown
  // path that has to happen inside the bounded teardown worker, not on the
  // thread that owes the operator their network back. See
  // TunnelController::StopLocked phase 2 and the ownership contract in
  // StopBudget.h.
  //
  // The moved-FROM client is left empty (device_ == nullptr), so it is inert:
  // IsAvailable() is false, every ioctl is a no-op, and its eventual destructor
  // reaches only the idempotent SCM cleanup.
  SplitTunnelClient(SplitTunnelClient&& other) noexcept
      : device_(other.device_), manageDriverService_(other.manageDriverService_) {
    other.device_ = nullptr;
  }
  SplitTunnelClient& operator=(SplitTunnelClient&& other) noexcept {
    if (this != &other) {
      Close();
      device_ = other.device_;
      manageDriverService_ = other.manageDriverService_;
      other.device_ = nullptr;
    }
    return *this;
  }

  // Load the driver and open its device. Returns per-app split tunneling's
  // availability as this load says (appsplit::StateAfterLoad): Available with
  // the device open, else Unavailable with the reason and the Windows error of
  // the step that failed, every op disabled. A client whose device is already
  // open keeps it, loads nothing and answers Available: a session's prepare
  // stage could run again with the same client (a stale provider proof did,
  // before capture at Connect), and a second open used to replace the handle
  // without closing it (see the definition).
  appsplit::State Open();
  // Before any load: whether the driver's image is installed beside the
  // service (appsplit::StateBeforeLoad). Loads nothing.
  static appsplit::State InstalledState();
  bool IsAvailable() const { return device_ != nullptr && device_ != INVALID_HANDLE_VALUE; }
  void Close();

  bool SetEnabled(bool enabled);
  // Select denylist (false) vs allowlist (true) redirect mode - see Ioctl.h.
  bool SetMode(bool allowlist);
  // Physical interface addresses excluded flows rebind to (network byte order).
  bool SetPhysicalAddresses(uint32_t ifIndex4, const uint8_t addr4[4],
                            uint32_t ifIndex6, const uint8_t addr6[16]);
  // Replace the excluded image-path set (full paths, matched case-insensitively).
  bool SetExcludedPaths(const std::vector<std::string>& utf8Paths);
  bool Clear();

  // Selftest only: a client holding `device` as if Open() had opened it, that
  // never registers, starts, stops or deletes the driver service, so a test of
  // what Open() and Close() do with the device changes nothing on the machine.
  // `device` is any handle the test made; Close() closes it.
  static SplitTunnelClient ForTest(void* device) {
    SplitTunnelClient client;
    client.device_ = device;
    client.manageDriverService_ = false;
    return client;
  }
  void* DeviceForTest() const { return device_; }

 private:
  bool Ioctl(uint32_t code, void* input, uint32_t inputSize);
  void* device_ = nullptr;  // HANDLE
  // Whether Open() and Close() load and unload the driver service. False only
  // for ForTest.
  bool manageDriverService_ = true;
};

}  // namespace urnw
