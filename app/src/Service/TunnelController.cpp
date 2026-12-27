// SPDX-License-Identifier: MPL-2.0
#include "TunnelController.h"

#include <chrono>
#include <fstream>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>   // AF_INET / AF_INET6
#include <windows.h>

#include "ConsoleArgs.h"  // ClampStopAfterStep — the flag's own bounds
#include "Heartbeat.h"    // the lock-free state mirror the heartbeat reads
#include "Ids.h"
#include "Log.h"
#include "LogUpload.h"   // the log upload's device and its refusals
#include "Paths.h"
#include "ProvideLifecycle.h"  // the provider-only device's refusals
#include "SplitConnections.h"  // the split rules' process tree, connections and resets
#include "StopBudget.h"   // the shutdown budgets and the abandonable teardown
#include "TeardownPolicy.h"  // the floor a teardown leaves, by who began it
#include "Strings.h"
#include "ThreadGuard.h"
#include "Version.h"
#include "WintunError.h"

namespace urnw {
namespace {

constexpr DWORD kRingCapacity = 0x400000;  // 4 MiB (power of two, within wintun bounds)

// What the flow-owner lookup did while it was installed: how many new flows
// it was asked about, how many it pinned, how many waited for a table read
// and how many of those ran out of time (each one a pinned app's flow that
// may have gone unpinned).
void LogFlowOwnerStats(const FlowOwner::Stats& stats) {
  LogInfo("split: flow-owner lookup answered {} flow(s): {} pinned, {} waited for a read, {} "
          "timed out; {} read(s), {} row(s) left out",
          stats.lookups, stats.pinnedAnswers, stats.waits, stats.timeouts, stats.reads,
          stats.droppedRows);
}

std::filesystem::path ExeDir() {
  wchar_t buf[MAX_PATH];
  DWORD n = ::GetModuleFileNameW(nullptr, buf, MAX_PATH);
  return std::filesystem::path(std::wstring(buf, n)).parent_path();
}

int64_t NowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// The log upload flight's clock: it bounds how long an upload may run, which a
// wall clock that jumps would misjudge.
int64_t SteadyMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// How long the service's teardown waits for a log upload's thread to come out
// of the sdk's call (the zip): past it the process exits around it.
constexpr std::chrono::milliseconds kLogUploadReturnBudget{2000};

// What the sdk's upload callback needs to end the upload. Owned by the call
// once the sdk took it, freed by the callback.
struct LogUploadReport {
  std::shared_ptr<logupload::Flight> flight;
  int64_t uploadId = 0;
  const char* carrierName = "";
  // tells the standalone device's waiter that the upload reported; empty for
  // the session's and the provider-only device
  std::function<void()> reported;
};

// The sdk's upload callback (urnet_upload_logs_cb), on an SDK thread: the
// server's answer or the post's error ends the upload in the flight, whose
// finish hook pushes the status.
void OnLogUploadReport(void* userData, const char* resultJson, const char* error) {
  std::unique_ptr<LogUploadReport> report(static_cast<LogUploadReport*>(userData));
  logupload::FlightState state = logupload::FlightState::Uploaded;
  if (error != nullptr) {
    state = logupload::FlightState::Failed;
    LogWarn("logs: the log upload ({} device) failed: {}", report->carrierName, error);
  } else if (resultJson != nullptr) {
    try {
      const auto result = nlohmann::json::parse(resultJson).get<urnet::UploadLogsResult>();
      if (result.error) {
        state = logupload::FlightState::Refused;
        LogWarn("logs: the log upload ({} device) was refused: {}", report->carrierName,
                result.error->message);
      }
    } catch (const std::exception& e) {
      state = logupload::FlightState::Failed;
      LogWarn("logs: the log upload's ({} device) answer did not parse: {}",
              report->carrierName, e.what());
    }
  }
  if (state == logupload::FlightState::Uploaded) {
    LogInfo("logs: the log upload ({} device) finished", report->carrierName);
  }
  if (report->reported) report->reported();
  report->flight->Finish(report->uploadId, state);
}

// The upload's own thread (logupload::Flight::Run): the sdk zips this process's
// log files, with the app's under app/, and starts the post to
// /log/{feedback_id}/upload. The call goes through the c abi by the device's
// handle, which the flight keeps valid until it returns, so that nothing of
// TunnelController is touched here. The sdk reads the app's files through its
// own duplicates of their handles before the call returns
// (DeviceLocal.UploadLogsWithFiles), so they are closed right after it.
void UploadLogsOnDevice(const std::shared_ptr<logupload::Flight>& flight, int64_t uploadId,
                        uint64_t deviceHandle, const std::string& feedbackId,
                        const char* carrierName, const std::function<void()>& reported,
                        AppLogHandles& appLogFiles) {
  urnet::UploadLogsFileList uploadLogsFiles;
  for (const AppLogHandles::File& file : appLogFiles.Files()) {
    urnet::UploadLogsFile uploadLogsFile;
    uploadLogsFile.Source = applogs::kAppLogFilesSource;
    uploadLogsFile.Name = file.name;
    uploadLogsFile.FileDescriptor = static_cast<int64_t>(reinterpret_cast<intptr_t>(file.handle));
    uploadLogsFiles.push_back(std::move(uploadLogsFile));
  }
  const std::string uploadLogsFilesJson = nlohmann::json(uploadLogsFiles).dump();
  auto report = std::make_unique<LogUploadReport>();
  report->flight = flight;
  report->uploadId = uploadId;
  report->carrierName = carrierName;
  report->reported = reported;
  char* error = nullptr;
  const bool started = urnet_device_local_upload_logs_with_files(
      deviceHandle, feedbackId.c_str(), uploadLogsFilesJson.c_str(), &OnLogUploadReport,
      report.get(), &error);
  appLogFiles.CloseAll();
  if (started) {
    // the callback owns it now
    report.release();
    return;
  }
  const std::string message = error != nullptr ? error : "the device is gone";
  if (error != nullptr) urnet_free_string(error);
  LogWarn("logs: the log upload ({} device) did not start: {}", carrierName, message);
  if (reported) reported();
  flight->Finish(uploadId, logupload::FlightState::Failed);
}

std::vector<uint8_t> ReadFileBytes(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return {};
  return std::vector<uint8_t>(std::istreambuf_iterator<char>(f),
                              std::istreambuf_iterator<char>());
}

void WriteFileBytes(const std::filesystem::path& p, const std::vector<uint8_t>& b) {
  std::ofstream f(p, std::ios::binary | std::ios::trunc);
  if (f) f.write(reinterpret_cast<const char*>(b.data()), b.size());
}

// Registry-style GUID text. Hand-rolled rather than StringFromGUID2, which
// lives behind combaseapi.h — the service has no other reason to pull COM in.
std::string GuidText(const GUID& g) {
  return std::format(
      "{{{:08X}-{:04X}-{:04X}-{:02X}{:02X}-{:02X}{:02X}{:02X}{:02X}{:02X}{:02X}}}",
      g.Data1, g.Data2, g.Data3, g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3],
      g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
}

std::string Join(const std::vector<std::string>& parts) {
  std::string out;
  for (const auto& p : parts) {
    if (!out.empty()) out += ",";
    out += p;
  }
  return out;
}

// UTF-8 image paths as the firewall's app ids take them.
std::vector<std::wstring> WidePaths(const std::vector<std::string>& paths) {
  std::vector<std::wstring> out;
  out.reserve(paths.size());
  for (const auto& p : paths) out.push_back(Widen(p));
  return out;
}

}  // namespace

TunnelController::TunnelController()
    : logUploadFlight_(std::make_shared<logupload::Flight>(NowMillis())),
      sdkVersion_(urnet::version()) {
  storageDir_ = StorageRoot(/*isService=*/true);
  // The split rules the app last sent, before anything reads the firewall's
  // config: the kept kill switch arms at service start (RestoreKillSwitchFloor)
  // with the apps and hosts the user sends directly already let out.
  LoadSplitRules();
  // And the last network's own routes, which that floor holds off the LAN.
  LoadNetworkRoutes();
  // An upload's end pushes the status that carries it, as a transition does.
  logUploadFlight_->SetOnFinished([this] { NotifyStateChanged(); });
  // Before any connect, the driver's image says whether per-app split
  // tunneling can work at all; a release install without it reads unavailable
  // from the first status, so the app never offers rules nothing can apply.
  const appsplit::State appSplit = SplitTunnelClient::InstalledState();
  appSplit_.store(appSplit);
  LogInfo("split-tunnel: per-app split tunneling {} before any load ({})",
          appsplit::ToString(appSplit.availability),
          appSplit.reason == appsplit::Reason::None ? "the driver is installed"
                                                    : appsplit::ToString(appSplit.reason));
}

TunnelController::~TunnelController() {
  // First: the hook reaches into this object, and no call of it may run once
  // it is going.
  logUploadFlight_->ClearOnFinished();
  // The orphaned-hold watch reaches into this object too (ReleaseOrphanedHold);
  // it is stopped before anything it reads goes. Its one wait on mutex_ is
  // timed, so the join is bounded.
  {
    std::scoped_lock lock(heldOrphanMutex_);
    heldOrphanStop_ = true;
  }
  heldOrphanWake_.notify_all();
  if (heldOrphanThread_.joinable()) heldOrphanThread_.join();
  // The split rules' watch applies the policy through this object; its wait
  // on mutex_ is timed, so the join is bounded.
  {
    std::scoped_lock lock(splitRulesMutex_);
    splitWatchStop_ = true;
  }
  splitWatchWake_.notify_all();
  if (splitWatchThread_.joinable()) splitWatchThread_.join();
  // The same for the thread that installs the network's own routes.
  networkRoutesFeed_->Stop();
  if (networkRoutesThread_.joinable()) networkRoutesThread_.join();
  Stop();
  // A log upload still zipping is given a moment to come out of the sdk's
  // call, and no more: it holds nothing of this object, and the service's exit
  // must not wait on a disk.
  if (!logUploadFlight_->WaitReturned(kLogUploadReturnBudget)) {
    LogWarn("logs: a log upload was still zipping when the service stopped");
  }
}

std::optional<urnet::DeviceLocalKeyMaterial> TunnelController::LoadKeyMaterial() {
  auto seed = ReadFileBytes(storageDir_ / L"client_key_seed.bin");
  auto cert = ReadFileBytes(storageDir_ / L"provide_cert.pem");
  auto key = ReadFileBytes(storageDir_ / L"provide_key.pem");
  if (seed.empty() || cert.empty() || key.empty()) return std::nullopt;
  return urnet::newDeviceLocalKeyMaterial(
      seed.data(), static_cast<int32_t>(seed.size()), cert.data(),
      static_cast<int32_t>(cert.size()), key.data(),
      static_cast<int32_t>(key.size()));
}

void TunnelController::PersistKeyMaterial(const urnet::DeviceLocalKeyMaterial& km) {
  WriteFileBytes(storageDir_ / L"client_key_seed.bin", km.getClientKeySeed());
  WriteFileBytes(storageDir_ / L"provide_cert.pem", km.getProvideTlsCertificatePem());
  WriteFileBytes(storageDir_ / L"provide_key.pem", km.getProvideTlsPrivateKeyPem());
}

urnet::NetworkSpace TunnelController::ImportNetworkSpaceLocked(
    const std::string& networkSpaceJson) {
  if (!spaceManager_) {
    spaceManager_ =
        urnet::newNetworkSpaceManager(Narrow(SdkStorageDir(true).wstring()));
  }
  urnet::NetworkSpace space = spaceManager_->importNetworkSpaceFromJson(networkSpaceJson);
  // The client info this process's Api for the space carries: every device
  // built on it signs in and connects with that Api's (server
  // session/REVOKE-UI-FINAL.md §1.13), and the app's own Api, which the app
  // sets, is in another process. The service ships with the app, so this
  // build's version and distribution are the app's. Its own best effort: an
  // sdk that refuses it reports an unknown device, and must not cost the
  // start.
  try {
    space.getApi().setClientInfo(
        urnet::newClientInfoWithDistribution("windows", version::kString, urnet::ClientDistributionWindows));
  } catch (const std::exception& e) {
    LogWarn("tunnel: setting the client info failed: {}", e.what());
  }
  // Where set_provide_extender writes with no device running. Its own best
  // effort: a key that cannot be read costs that write, never this start.
  try {
    lastSpaceKey_ = space.getKey();
  } catch (const std::exception&) {
    lastSpaceKey_.reset();
  }
  return space;
}

urnet::DeviceLocal TunnelController::NewDeviceLocked(const urnet::NetworkSpace& space,
                                                     const std::string& byJwt,
                                                     const std::string& deviceDescription,
                                                     const std::string& deviceSpec,
                                                     const std::string& appVersion,
                                                     const std::string& instanceId,
                                                     const char* who) {
  auto km = LoadKeyMaterial();
  // The device target comes from the measured host's memory tier, and the
  // same cached measurement chose the process budget at startup, so the
  // target and the budget backing it are always one tier.
  const int64_t memoryTargetByteCount = DeviceMemoryTargetByteCount();
  LogInfo("{} constructing DeviceLocal ({} identity, {} MiB memory target)", who,
          km ? "persisted" : "new", memoryTargetByteCount / (1024 * 1024));
  if (km) {
    return urnet::newDeviceLocalWithMemoryTarget(space, byJwt, deviceDescription, deviceSpec,
                                                 appVersion, instanceId,
                                                 /*enable_rpc=*/false, *km,
                                                 memoryTargetByteCount);
  }
  // An empty key material (handle 0) is nil in the SDK: new identity.
  urnet::DeviceLocal device = urnet::newDeviceLocalWithMemoryTarget(
      space, byJwt, deviceDescription, deviceSpec, appVersion, instanceId,
      /*enable_rpc=*/false, urnet::DeviceLocalKeyMaterial{}, memoryTargetByteCount);
  PersistKeyMaterial(device.getKeyMaterial());
  return device;
}

void TunnelController::ClampToRpcOnly() {
  rpcOnlyClamp_.store(true);
  LogWarn("tunnel: CLAMPED TO RPC-ONLY for the life of this process. Every "
          "start_tunnel will be served as rpc-only whatever it requests: no "
          "wintun adapter, and this process will not write a route or a dns "
          "entry no matter what any client asks for.");
}

void TunnelController::SetStopAfterStep(int step) {
  const int clamped = ClampStopAfterStep(step);
  if (clamped != step) {
    // Unreachable from the parser, which rejects anything outside 1..8 rather
    // than normalising it. Loud anyway: the direction of the clamp is a safety
    // property, and a silent correction here would hide a caller that computed
    // the step wrongly — including one that computed 0 and meant "no stop".
    LogError("tunnel: --stop-after was given the out-of-range step {}; clamping "
             "to {} (towards the EARLIER stop). Out of range is never read as "
             "'run all eight steps'.",
             step, clamped);
  }
  stopAfterStep_.store(clamped);
  LogWarn("tunnel: STAGED BRING-UP: every start_tunnel served by this process "
          "will stop after step {}/8 and unwind through the ordinary teardown. "
          "{} This flag only ever stops the sequence EARLIER — it enables "
          "nothing, and it does not lift the rpc-only clamp if one is in force.",
          clamped,
          clamped >= 6 ? std::string("Capture goes in at connect, with the "
                                     "pump and split routing prepared first.")
              : std::format("Steps {}/8 to 8/8 will not run.", clamped + 1));
}

std::wstring TunnelController::ServiceImagePath() {
  wchar_t buf[MAX_PATH];
  DWORD n = ::GetModuleFileNameW(nullptr, buf, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) return {};
  return std::wstring(buf, n);
}

std::wstring TunnelController::AppImagePath() {
  std::error_code ec;
  const std::filesystem::path app = ExeDir() / L"URnetwork.exe";
  if (!std::filesystem::exists(app, ec)) return {};
  return app.wstring();
}

std::wstring TunnelController::DnsClientImagePath() {
  wchar_t buf[MAX_PATH];
  const UINT n = ::GetSystemDirectoryW(buf, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) return {};
  return std::wstring(buf, n) + L"\\svchost.exe";
}

WfpConfig TunnelController::BaseWfpConfig() const {
  WfpConfig cfg;
  // Must track the route set: the routes send these ranges out the physical
  // NIC, so the firewall has to permit them or the LAN silently dies. Both are
  // built from net::kLocalBypassV4 (NetPolicy.h).
  cfg.allow_lan = true;
  // Every state, a v4-only tunnel's included (owner, 2026-12-21: IPv6 inside
  // the tunnel).
  cfg.block_ipv6_off_tunnel = true;
  cfg.service_image_path = ServiceImagePath();
  // Install-derived identity, permitted in Armed, Connecting and Connected
  // (P20). Armed remains independent of session state: this path is derived
  // from the install directory, never from a session or an RPC peer.
  cfg.app_image_path = AppImagePath();
  // The user's split rules, in every state (owner decisions, 2026-12-21): the
  // apps and the hosts the user sends directly go out directly, Armed
  // included, and Include mode holds only the included apps. Not session
  // state: the service keeps them across sessions and its own restarts.
  const split::Rules rules = FirewallSplitRules();
  cfg.app_split_include_mode = rules.include_mode;
  cfg.app_split_paths = WidePaths(rules.app_paths);
  cfg.bypass_routes = rules.bypass_routes;
  cfg.dns_client_image_path = DnsClientImagePath();
  // The network's own routes, in every state too: held off the LAN with the
  // tunnel down or changing. Not session state either (TunnelNetworkRoutes.cpp).
  cfg.network_routes = HeldNetworkRoutes();
  return cfg;
}

bool TunnelController::ApplyWfpLocked(WfpState state) {
  // FIRST, BEFORE ANYTHING IS INSTALLED. A watchdog from a previous window must
  // be fully stopped — and any Apply it had already entered must have finished —
  // before this transition installs anything. Cancelling AFTER the apply would
  // leave a race in which a stale watchdog's "narrow to Armed" lands just after
  // our "widen to Connecting" and silently closes the window we are opening.
  // Cancel joins, so on the far side of this line no other thread is in
  // WfpPolicy at all.
  CancelConnectingWatchdogLocked();
  if (state == WfpState::Off) {
    wfp_.Revert();
    // No live policy, so no floor to outlive it either.
    SyncPersistentFloorLocked();
    // The second funnel for the status mirror (see SetStateLocked): a firewall
    // transition changes what the app is told about this machine WITHOUT
    // changing the tunnel state, and the app's disconnect rule reads wfp_state
    // directly — "the machine is captured" is routes OR a policy in force.
    PublishStatusLocked();
    return true;
  }
  WfpConfig cfg = BaseWfpConfig();
  cfg.tun_luid = (state == WfpState::Connected && adapter_)
                     ? adapter_->Luid().Value
                     : 0;
  cfg.tunnel_resolvers_v4 =
      state == WfpState::Connected ? appliedResolvers_ : std::vector<std::string>{};
  // The v6 half follows what NetworkConfig actually installed, so the firewall
  // and the route table describe the same tunnel: a v6 floor with the tun and
  // the v6 resolvers lifted through it only when the tun really carries v6.
  cfg.tunnel_ipv6 =
      state == WfpState::Connected && netConfig_ != nullptr && netConfig_->AppliedIpv6();
  cfg.tunnel_resolvers_v6 =
      cfg.tunnel_ipv6 ? appliedResolversV6_ : std::vector<std::string>{};
  // CONNECTING ONLY. There is no tunnel resolver yet. The bound SDK normally
  // resolves in-process and matches the exact service-image permit, but a
  // Windows/system fallback lookup before that bind is active leaves through
  // Dnscache in svchost.exe. This address-scoped path keeps that transition
  // recoverable without widening the idle Armed policy.
  //
  // Deliberately NOT read for Armed. The permit it produces is address-scoped
  // and therefore machine-wide, and Armed is the idle state — nothing is
  // resolving, so there is nothing to strand, and installing it would open
  // plaintext DNS for every process on the box for as long as the kill switch is
  // on. See WfpPolicy.cpp filter 9b.
  //
  // Read fresh on entry to every attempt, so a roam cannot leave a stale permit
  // behind.
  if (state == WfpState::Connecting) {
    cfg.host_resolvers_v4 =
        NetworkConfig::HostResolversV4(adapter_ ? adapter_->Luid() : NET_LUID{});
    if (cfg.host_resolvers_v4.empty()) {
      LogWarn("wfp: this host has no usable IPv4 resolver on any adapter, so "
              "the connecting policy has no DNS path to permit for our own name "
              "resolution. The port-53 hard block stands down for the length of "
              "this attempt rather than leaving it unable to resolve — see the "
              "wfp warning that follows for exactly what that opens.");
    } else {
      LogInfo("wfp: connecting-state compatibility DNS path = the host's own "
              "resolvers [{}] (read fresh; Windows fallback lookups leave "
              "Dnscache in svchost and cannot be permitted by our app id)",
              Join(cfg.host_resolvers_v4));
    }
  }
  if (cfg.service_image_path.empty()) {
    // Rank-1 exemption. Without an app id we would install a policy that blocks
    // our own transport, and the machine would be armed with no way back except
    // an elevated revert. Refuse to install anything at all instead.
    LogError("wfp: cannot resolve this executable's path; REFUSING to install a "
             "policy that would block our own service");
    return false;
  }
  // The app permit, at both edges, and only where it applies. Not fatal when
  // absent: the app then behaves exactly as it did before this existed (its
  // sockets stay in the tun), which is worse but not broken.
  if (state != WfpState::Off) {
    if (cfg.app_image_path.empty()) {
      LogWarn("wfp: URnetwork.exe was not found next to this executable, so the "
              "UI process gets NO firewall permit. Its platform traffic stays "
              "inside the tunnel while connected — if the tunnel has no working "
              "exit, the UI cannot reach the platform to say so.");
    } else {
      LogInfo("wfp: permitting the UI process ({}) on the physical NIC for the "
              "kill switch, the connection attempt and the session (P20: the "
              "app's own API calls are never held). It pairs with the app "
              "binding its own sdk egress off the tun while one is up. Armed "
              "permits urnetworkd and this image and nothing else.",
              Narrow(cfg.app_image_path));
    }
  }
  const bool ok = wfp_.Apply(state, cfg);
  // The persistent floor follows the live policy it backs (kill switch on),
  // whether the apply took or not: it is built from wfp_'s state as it stands.
  SyncPersistentFloorLocked();
  // Whether it took or not: the mirror must carry what wfp_ actually holds, and
  // a FAILED apply is exactly the state the app must not be told is protection.
  PublishStatusLocked();
  // Arm the watchdog on the way IN. Every other transition has already cancelled
  // it at the top, so this one branch is the whole lifecycle. Keyed off the
  // RESULT and not the argument, so a Connecting that failed to install does not
  // leave a timer waiting to narrow a policy that was never widened.
  if (ok && state == WfpState::Connecting) ArmConnectingWatchdogLocked();
  return ok;
}

// THE ORPHANED HOLD (owner decision 2026-12-16; TeardownPolicy.h). Every
// write of the held flag goes through here, so the watch always knows when a
// hold began: a new hold starts its clock, a renewed one keeps the clock it
// had (no reconnect captured in between), and a released one stops it. Lock
// free of mutex_: the lock-free escapes hold here too. heldOrphanMutex_ is a
// leaf.
void TunnelController::SetHeldForReconnect(bool held) {
  const bool was = heldForReconnect_.exchange(held);
  {
    std::scoped_lock lock(heldOrphanMutex_);
    if (held && (!was || heldSinceMillis_ < 0)) {
      heldSinceMillis_ = SteadyMillis();
    } else if (!held) {
      heldSinceMillis_ = -1;
    }
    ++heldGeneration_;
    if (held && !heldOrphanStop_ && !heldOrphanThread_.joinable())
      heldOrphanThread_ = StartGuardedThread("held-orphan", [this] { RunHeldOrphanWatch(); });
  }
  heldOrphanWake_.notify_all();
}

// The watch: sleeps until the held floor's window runs out (or the hold
// changes), then releases it as the app quitting would. Never holds
// heldOrphanMutex_ across the release, which takes mutex_.
void TunnelController::RunHeldOrphanWatch() {
  std::unique_lock lock(heldOrphanMutex_);
  for (;;) {
    if (heldOrphanStop_) return;
    if (heldSinceMillis_ < 0 && startGateUntilMillis_ < 0) {
      heldOrphanWake_.wait(lock, [&] {
        return heldOrphanStop_ || heldSinceMillis_ >= 0 || startGateUntilMillis_ >= 0;
      });
      continue;
    }
    const int64_t now = SteadyMillis();
    const bool orphaned =
        heldSinceMillis_ >= 0 && HeldReconnectOrphaned(heldSinceMillis_, now, teardownSettings_);
    // The balance gate's hold has its own, shorter window (kStartGateHoldMillis).
    const bool gateExpired = startGateUntilMillis_ >= 0 && now >= startGateUntilMillis_;
    if (!orphaned && !gateExpired) {
      const uint64_t generation = heldGeneration_;
      int64_t waitMillis = heldSinceMillis_ < 0
                               ? startGateUntilMillis_ - now
                               : heldSinceMillis_ + teardownSettings_.heldReconnectOrphanMillis - now;
      if (startGateUntilMillis_ >= 0 && startGateUntilMillis_ - now < waitMillis)
        waitMillis = startGateUntilMillis_ - now;
      heldOrphanWake_.wait_for(lock, std::chrono::milliseconds(waitMillis > 0 ? waitMillis : 0),
                               [&] { return heldOrphanStop_ || heldGeneration_ != generation; });
      continue;
    }
    if (orphaned) {
      lock.unlock();
      const bool settled = ReleaseOrphanedHold();
      lock.lock();
      // The session lock was wedged: look again a whole window later rather
      // than spin on it.
      if (!settled && heldSinceMillis_ >= 0) heldSinceMillis_ = SteadyMillis();
      continue;
    }
    startGateUntilMillis_ = -1;
    lock.unlock();
    const bool settled = ExpireStartGateHold();
    lock.lock();
    // the session lock was wedged: look again a whole window later
    if (!settled && startGateUntilMillis_ < 0)
      startGateUntilMillis_ = SteadyMillis() + kStartGateHoldMillis;
  }
}

// Release a held floor nothing reconnected: the app is treated as having quit
// (FloorAfterOrphanedHold). True when nothing is left to do; false when the
// session lock could not be taken in budget.
bool TunnelController::ReleaseOrphanedHold() {
  std::unique_lock<std::timed_mutex> lock(mutex_, std::defer_lock);
  if (!lock.try_lock_for(kStopLockBudget)) {
    LogWarn("tunnel: a held floor's reconnect window ran out, but the session lock "
            "is busy; looking again later");
    return false;
  }
  int64_t heldSince = -1;
  {
    std::scoped_lock held(heldOrphanMutex_);
    heldSince = heldSinceMillis_;
  }
  // Reconnected, reconnecting, or held anew since the watch looked: not ours.
  if (!heldForReconnect_.load() || state_ == proto::TunnelState::Up ||
      state_ == proto::TunnelState::Preparing || state_ == proto::TunnelState::Starting ||
      !HeldReconnectOrphaned(heldSince, SteadyMillis(), teardownSettings_))
    return true;
  const TeardownFloor floor =
      FloorAfterOrphanedHold(KillSwitchInForce(), wfp_.State() != WfpState::Off);
  LogWarn("tunnel: nothing reconnected the held session within {}s, so it is treated "
          "as the app having quit: {}",
          teardownSettings_.heldReconnectOrphanMillis / 1000,
          floor == TeardownFloor::Arm
              ? "the kill switch is on, so the floor stays armed (lockdown) until the "
                "user connects or turns the switch off"
              : "the kill switch is off, so the firewall is lifted and traffic takes the "
                "ordinary route");
  SetHeldForReconnect(false);
  if (floor == TeardownFloor::Arm) {
    ApplyWfpLocked(WfpState::Armed);  // re-syncs the persistent floor
  } else if (floor == TeardownFloor::Lift) {
    ApplyWfpLocked(WfpState::Off);  // and removes it
  }
  PublishStatusLocked();
  lock.unlock();
  NotifyStateChanged();
  return true;
}

// --- the balance gate's hold (TeardownPolicy.h; owner 2026-12-18) ------------
//
// The app's connect waits on a stale balance read before it sends
// start_tunnel (Common/BalanceGate.h, up to 5 s), and Connect has been pressed:
// the user's traffic is held meanwhile, kill switch on or off. The armed floor,
// not Connecting: nothing of this service resolves while the app waits, and
// the app's own calls, its balance read and sign-in included, are permitted by
// image (P20). With the kill switch off there is no persistent floor (the floor
// follows the switch), so a service that dies meanwhile gives the ordinary
// route, as any crash with the switch off does.

void TunnelController::SetStartGateDeadline(int64_t untilMillis) {
  {
    std::scoped_lock lock(heldOrphanMutex_);
    startGateUntilMillis_ = untilMillis;
    ++heldGeneration_;
    if (untilMillis >= 0 && !heldOrphanStop_ && !heldOrphanThread_.joinable())
      heldOrphanThread_ = StartGuardedThread("held-orphan", [this] { RunHeldOrphanWatch(); });
  }
  heldOrphanWake_.notify_all();
}

bool TunnelController::HoldForStartGate() {
  std::scoped_lock lock(mutex_);
  const bool inProgress =
      state_ == proto::TunnelState::Starting || proto::IsSessionLive(state_);
  const bool rpcOnly = rpcOnlyClamp_.load() || state_ == proto::TunnelState::RpcOnly;
  if (!StartGateHolds(inProgress, heldForReconnect_.load(), rpcOnly)) {
    LogInfo("tunnel: the app's connect waits for its balance; nothing to hold here "
            "(state={}, held_for_reconnect={}, rpc_only={})",
            proto::ToString(state_), heldForReconnect_.load(), rpcOnly);
    return true;
  }
  if (!startGateHold_) {
    startGateEntry_ = wfp_.State();
    startGateEntryKillSwitch_ = killSwitch_.load();
  }
  if (wfp_.State() == WfpState::Off) {
    LogInfo("tunnel: the app's connect waits for a balance read before it starts: "
            "holding the user's traffic now (armed, kill switch {}) until that start "
            "takes it over or the app gives it back",
            killSwitch_.load() ? "on" : "off");
    if (!ApplyWfpLocked(WfpState::Armed)) {
      LogError("tunnel: could not hold the waiting connect's traffic ({}); it goes "
               "the ordinary way until the start captures it, as before",
               wfp_.LastError());
      return false;
    }
  } else {
    LogInfo("tunnel: the app's connect waits for a balance read; the firewall is "
            "already {}, and stays so until that start or a refusal",
            ToString(wfp_.State()));
  }
  startGateHold_ = true;
  SetStartGateDeadline(SteadyMillis() + kStartGateHoldMillis);
  return true;
}

bool TunnelController::ReleaseStartGateHold() {
  std::scoped_lock lock(mutex_);
  ReleaseStartGateHoldLocked("the balance gate refused the connect");
  return true;
}

void TunnelController::ReleaseStartGateHoldLocked(const char* why) {
  if (!startGateHold_) return;
  startGateHold_ = false;
  SetStartGateDeadline(-1);
  // A start, or a floor held for a reconnect, owns the policy now.
  if (state_ == proto::TunnelState::Starting || proto::IsSessionLive(state_) ||
      heldForReconnect_.load())
    return;
  WfpState back = startGateEntry_;
  switch (ReleaseOfRefusedStart(startGateEntryKillSwitch_, killSwitch_.load(),
                                systemStopped_.load())) {
    case StartGateRelease::Restore:
      break;
    case StartGateRelease::Arm:
      back = WfpState::Armed;
      break;
    case StartGateRelease::Lift:
      back = WfpState::Off;
      break;
  }
  // idle, the policy before the hold was Off or Armed; never a connect's
  if (back == WfpState::Connecting || back == WfpState::Connected) back = WfpState::Armed;
  LogInfo("tunnel: {}: the hold for the waiting connect is given back; the firewall "
          "goes back to {} (it was {} before the hold, kill switch {} then, {} now)",
          why, ToString(back), ToString(startGateEntry_),
          startGateEntryKillSwitch_ ? "on" : "off", killSwitch_.load() ? "on" : "off");
  if (wfp_.State() != back) ApplyWfpLocked(back);
}

bool TunnelController::ExpireStartGateHold() {
  std::unique_lock<std::timed_mutex> lock(mutex_, std::defer_lock);
  if (!lock.try_lock_for(kStopLockBudget)) {
    LogWarn("tunnel: the waiting connect's hold ran out, but the session lock is busy; "
            "looking again later");
    return false;
  }
  if (!startGateHold_) return true;
  ReleaseStartGateHoldLocked("nothing started or refused the waiting connect in time");
  PublishStatusLocked();
  lock.unlock();
  NotifyStateChanged();
  return true;
}

// THE PERSISTENT FLOOR FOLLOWS THE LIVE POLICY (owner decision 2026-12-16,
// third round: with the kill switch on the block survives the service dying;
// WfpPolicy.h). With the switch on and a live policy in force, the floor is the
// live policy's shape (Connected with this tun's LUID, or Armed); otherwise
// there is none. Called after every transition and every switch change, so it
// is never older than one of either. A failure is logged and reported by
// WfpPolicy, and the live policy still holds for as long as this process does.
// Caller holds mutex_.
void TunnelController::SyncPersistentFloorLocked() {
  const WfpState state = wfp_.State();
  // A system stop suspends the switch (SystemStop): no floor outlives this
  // process then either.
  if (!KillSwitchInForce() || state == WfpState::Off) {
    if (wfp_.PersistentFloorInstalled()) wfp_.RemovePersistentFloor();
    return;
  }
  WfpConfig cfg = BaseWfpConfig();
  if (state == WfpState::Connected && adapter_) {
    cfg.tun_luid = adapter_->Luid().Value;
    cfg.tunnel_resolvers_v4 = appliedResolvers_;
    cfg.tunnel_ipv6 = netConfig_ != nullptr && netConfig_->AppliedIpv6();
    cfg.tunnel_resolvers_v6 = cfg.tunnel_ipv6 ? appliedResolversV6_ : std::vector<std::string>{};
  }
  wfp_.ApplyPersistentFloor(state, cfg);
}

std::filesystem::path TunnelController::KillSwitchPath() {
  return StorageRoot(/*isService=*/true) / L"kill_switch_on";
}

void TunnelController::PersistKillSwitch(bool on) {
  std::error_code ec;
  if (on) {
    std::ofstream f(KillSwitchPath(), std::ios::trunc);
    if (f) f << "1\n";
    if (!f) LogError("tunnel: could not keep the kill switch preference; a restart of "
                     "this service will not restore its floor");
  } else {
    std::filesystem::remove(KillSwitchPath(), ec);
  }
}

bool TunnelController::PersistedKillSwitch() {
  std::error_code ec;
  return std::filesystem::exists(KillSwitchPath(), ec);
}

std::filesystem::path TunnelController::SystemStopPath() {
  return StorageRoot(/*isService=*/true) / L"system_stop";
}

void TunnelController::PersistSystemStop(bool stopped) {
  std::error_code ec;
  if (stopped) {
    std::ofstream f(SystemStopPath(), std::ios::trunc);
    if (f) f << "1\n";
    if (!f) LogError("tunnel: could not keep the system stop; the service's next start arms the "
                     "kill switch's floor again if the switch is on");
  } else {
    std::filesystem::remove(SystemStopPath(), ec);
  }
}

bool TunnelController::PersistedSystemStop() {
  std::error_code ec;
  return std::filesystem::exists(SystemStopPath(), ec);
}

void TunnelController::SystemStop() {
  // Before the teardown: its landing reads the switch as suspended
  // (KillSwitchInForce), so the floor and the persistent floor lift.
  systemStopped_.store(true);
  PersistSystemStop(true);
  LogWarn("tunnel: an administrator stopped the service (the system stop, owner decision "
          "2026-12-18): the kill switch's floor is lifted, and the kill switch (kept {}) holds "
          "nothing until the user connects in the app",
          killSwitch_.load() ? "on" : "off");
  StopWith(/*disconnect=*/false);
  lastStopReason_.store(kStopReasonSystemStop);
}

void TunnelController::RestoreKillSwitchFloor() {
  std::scoped_lock lock(mutex_);
  const bool on = PersistedKillSwitch();
  killSwitch_.store(on);
  systemStopped_.store(PersistedSystemStop());
  if (on && systemStopped_.load()) {
    // An administrator stopped the service with the switch on: nothing arms
    // until the user connects (SystemStop), whatever the persistent floor's
    // provider kept.
    LogWarn("tunnel: the kill switch is on but an administrator stopped the service before "
            "this start: it holds nothing until the user connects in the app");
  }
  if (!KillSwitchInForce()) {
    // The switch was off: whatever floor a previous run left goes (the startup
    // sweep purged it already; this is the belt).
    if (WfpPolicy::CountPersistentFloor() > 0) wfp_.RemovePersistentFloor();
    return;
  }
  // The switch is on and nobody is connected: lockdown, as the persistent floor
  // held while this service was not running. The live policy arms beside it,
  // so this process's state says what the machine is, and the floor is
  // refreshed from this install's paths.
  LogWarn("tunnel: the kill switch is on (kept from the last run) and no session is "
          "connected: arming now (lockdown). Connect, or turn the kill switch off, "
          "to lift it; `urnetworkd revert` from an elevated prompt is the "
          "emergency way out.");
  if (!ApplyWfpLocked(WfpState::Armed))
    LogError("tunnel: the armed policy could not be installed at start ({}); the "
             "persistent floor, if any, is what holds",
             wfp_.LastError());
}

// How long a connection attempt may hold the DNS window open.
//
// Chosen against what a LEGITIMATE slow attempt costs on this platform, because
// a timeout under that number turns a bad-network connect into an
// unreconnectable machine — the failure this whole file exists to avoid:
//
//   * The Windows DNS client's query schedule across a server list runs to
//     roughly 12-13s before it gives up (1s, 2s, 2s, 4s, 4s).
//   * A TCP connect to a black-holed address costs ~21s (SYN + 2 retransmits at
//     the Windows default), and the SDK dials after it resolves.
//
// So ~35s is a plausible honest attempt on a hostile network, and 60s is a
// little under 2x that: long enough that the watchdog never fires on a slow
// success, short enough that a WEDGED attempt cannot hold machine-wide plaintext
// DNS open for the life of the process. It is a backstop, not the normal path —
// the ordinary close is StartLocked reaching Connected or falling back through
// StopLocked to Armed, both of which happen in seconds.
constexpr std::chrono::seconds kConnectingWindow{60};

void TunnelController::ArmConnectingWatchdogLocked() {
  // Defensive: the only caller has already cancelled, so this is a no-op. It is
  // here so that a second caller cannot leak a thread.
  CancelConnectingWatchdogLocked();
  {
    std::scoped_lock lock(watchdogMutex_);
    watchdogCancelled_ = false;
  }
  watchdog_ = StartGuardedThread("connecting-watchdog", [this] {
    {
      std::unique_lock lock(watchdogMutex_);
      if (watchdogWake_.wait_for(lock, kConnectingWindow,
                                 [this] { return watchdogCancelled_; })) {
        return;  // a transition beat us to it; nothing to do
      }
    }
    // Deliberately does NOT take mutex_: a wedged connect attempt is holding it,
    // and that is the case this exists for. Nothing below reads session state —
    // the armed policy depends on none (WfpPolicy.h, host_resolvers_v4) — and
    // WfpPolicy serialises this against the connect thread's own Apply.
    LogWarn("tunnel: a connection attempt has held the DNS window open for {}s "
            "without finishing. Narrowing the firewall back to ARMED now: the "
            "machine-wide plaintext-DNS permit closes, and an attempt that is "
            "still running will no longer be able to resolve. This is a "
            "backstop — reaching it means the attempt is wedged, not slow.",
            static_cast<long long>(kConnectingWindow.count()));
    wfp_.Apply(WfpState::Armed, BaseWfpConfig());
    // The app is told what the firewall actually holds, from the one path that
    // changes it without mutex_. Routes are untouched here, so only the policy
    // is patched.
    RepublishMachineFactsLockFree(/*routesReverted=*/false);
  });
}

void TunnelController::CancelConnectingWatchdogLocked() {
  if (!watchdog_.joinable()) return;
  {
    std::scoped_lock lock(watchdogMutex_);
    watchdogCancelled_ = true;
  }
  watchdogWake_.notify_all();
  // Safe to join under mutex_: the watchdog thread never acquires it. If it is
  // mid-Apply this waits for that Apply, which is bounded by BFE.
  watchdog_.join();
}

// See the contract in the header: the lock-free mirror is why every write to
// state_ goes through one function instead of eight assignments.
//
// THE GLOG FLUSH IS DELIBERATELY NOT HERE, and the reason is the ordering rule
// this file already lives by. StopLocked calls this with Stopping BEFORE
// RevertMachineStateLocked, and flushGlog() is a cgo call into the very runtime
// that may be the thing wedged — so putting it here would sequence a call that
// can block on the SDK ahead of the route revert, which StopBudget.h calls the
// one thing that must never be sequenced behind anything. The flush happens at
// the RPC boundary instead (ControlServer::PushState, outside mutex_) and on
// the ~1 Hz heartbeat tick, which together bound how stale the SDK's log can be
// to about a second on every path including teardown.
void TunnelController::SetStateLocked(proto::TunnelState next) {
  state_ = next;
  PublishTunnelState(proto::ToString(next));
  // ...and the OTHER lock-free reader, for the same reason: Status() serves the
  // app's connect decision without taking mutex_, so a transition that does not
  // republish is a transition the app cannot see. This is the funnel that covers
  // most of the rule in the header; the sites that change a status-visible fact
  // WITHOUT a transition publish for themselves and say so.
  //
  // It composes a status, which reads EgressMonitor under its own small lock.
  // That is bounded (a struct read behind an IP Helper refresh) and it is the
  // same work the RPC thread used to do on every get_state — unlike the glog
  // flush this function deliberately does not do, it cannot re-enter the SDK.
  PublishStatusLocked();
}

proto::TunnelStatus TunnelController::Start(const proto::StartTunnel& config) {
  std::scoped_lock lock(mutex_);
  return StartLocked(config);
}

// --- the staged bring-up stop point (--stop-after=<N>) ----------------------
//
// Called at each of the eight step boundaries. Inert — one atomic load and a
// compare — unless the flag was passed, which is what keeps every existing
// invocation byte-identical.
//
// `step >= stopAfter` rather than `step == stopAfter` ON PURPOSE. Step 1 is
// SKIPPED in rpc-only mode, so a boundary can be reached without its step having
// run; a `==` test would sail past a stop point that was never emitted and carry
// on to the next one. The comparison that cannot do that is the one that stops at
// the first boundary AT OR AFTER the requested step, which is also the reading
// that always errs towards stopping sooner.
bool TunnelController::HaltAfterStepLocked(int step, const char* reached) {
  const int stopAfter = stopAfterStep_.load();
  if (stopAfter == 0 || step < stopAfter) return false;

  // Read controller ownership and the DNS-apply result, not the step number.
  // These are not fresh OS route, resolver, adapter or filter observations.
  const bool hadAdapter = adapter_ != nullptr;
  const bool hadRoutes = netConfig_ != nullptr;
  const bool hadDns = netConfig_ != nullptr && netConfig_->DnsApplied();
  const WfpState wfpAtStop = wfp_.State();

  LogWarn("tunnel: ======== STAGED BRING-UP: STOPPING AFTER STEP {}/8 ========",
          step);
  LogWarn("tunnel: --stop-after={} was passed, so the sequence stops here. The "
          "last thing that ran was step {}/8, which left {}. {}",
          stopAfter, step, reached,
          step >= 6 ? std::string("The pump and split routing were prepared "
                                  "before these capture checkpoints.")
                      : std::format("Steps {}/8 to 8/8 did NOT run.", step + 1));
  LogWarn("tunnel: state AT THE STOP POINT: wintun adapter={}, address/mtu/"
          "routes={}, tunnel dns={}, firewall policy={}. facts=ownership "
          "os_state=unverified",
          hadAdapter ? "OWNED" : "not owned",
          hadRoutes ? "OWNED" : "not owned",
          hadDns ? "ACCEPTED" : "not accepted", ToString(wfpAtStop));
  LogWarn("tunnel: unwinding through the ORDINARY teardown — the same StopLocked "
          "a user pressing disconnect runs, with the same revert, the same "
          "resolver-cache flush, the same active-marker handling and the same "
          "kill-switch rules. There is no second teardown path here.");

  // finalDisarm=true, and it is the same argument Stop() passes. This IS a
  // deliberate stop: the operator asked for the sequence to end at this step.
  // The alternative (false, the failed-start/reconnect path) would hold the
  // firewall ARMED across a gap that has no next session coming — i.e. it would
  // leave the operator's machine blocked, with no UI to explain it, at the end
  // of a run whose entire purpose was to prove the machine comes back.
  StopLocked(/*finalDisarm=*/true);

  // Re-read controller owners, the marker and policy state after the unwind.
  // Empty owners do not verify kernel cleanup, including an abandoned worker.
  const bool routesLeft = netConfig_ != nullptr;
  const bool adapterLeft = adapter_ != nullptr;
  const bool markerLeft = PeekActiveMarker();
  const WfpState wfpAfter = wfp_.State();
  const bool clean = !routesLeft && !adapterLeft && !markerLeft &&
                     wfpAfter == WfpState::Off;
  if (clean) {
    LogWarn("tunnel: ======== STOPPED AFTER STEP {}/8. CONTROLLER OWNERS EMPTY "
            "======== routes=false dns=false adapter=false active_marker=false "
            "firewall=off facts=ownership os_state=unverified. {}",
            step,
            hadRoutes ? "Route/DNS cleanup was attempted; compare OS state "
                        "with the baseline."
                      : "No route/DNS configuration owner was present.");
  } else {
    LogError("tunnel: ======== STOPPED AFTER STEP {}/8, BUT CONTROLLER CLEANUP "
             "IS INCOMPLETE ======== routes={} adapter={} active_marker={} "
             "firewall={} facts=ownership os_state=unverified. Stop this process "
             "(the adapter and the filter policy both die with it), then run "
             "`urnetworkd revert` from an elevated prompt.",
             step, routesLeft ? "OWNED" : "not owned",
             adapterLeft ? "OWNED" : "not owned",
             markerLeft ? "STILL SET" : "clear", ToString(wfpAfter));
  }
  return true;
}

proto::TunnelStatus TunnelController::StartLocked(const proto::StartTunnel& config) {
  const uint64_t stopGeneration = stopGeneration_.load();
  // Adopt the caller's kill-switch preference BEFORE the teardown below, so a
  // reconnect keeps the policy in force across the gap rather than dropping it
  // and re-arming.
  killSwitch_.store(config.kill_switch);
  PersistKillSwitch(config.kill_switch);
  // The user connected: a system stop is over, and the kill switch applies
  // again from this start (owner decision 2026-12-18). Only the user's connect
  // starts a session after one: the app's reconnects need a held floor, which
  // no system stop leaves.
  if (systemStopped_.exchange(false)) {
    PersistSystemStop(false);
    LogInfo("tunnel: the user connected: the system stop is over, and the kill switch ({}) "
            "applies again",
            config.kill_switch ? "on" : "off");
  }
  // ONE DEVICE ACROSS CONNECT AND DISCONNECT (Common/ProvideLifecycle.h). A
  // provider-only device built for this start's identity becomes the session's
  // device at step 4/8, so it leaves its role HERE, before the teardown below
  // would retire it. A start that returns before step 4/8 takes it with it
  // closes it as that retire would have: the guard.
  HandedOffDevice handedOff = TakeProviderDeviceLocked(config);
  struct HandedOffGuard {
    TunnelController* self;
    HandedOffDevice* handedOff;
    ~HandedOffGuard() {
      if (handedOff->device || handedOff->space) self->CloseHandedOffDeviceLocked(*handedOff);
    }
  } handedOffGuard{this, &handedOff};
  // A START OVER A LIVE CAPTURED SESSION IS A RESTART THE APP BEGAN BY ITSELF
  // (owner rule, 2026-12-16: "Restarts the app starts on its own keep traffic
  // held"). The app's Connect reuses a live session; it sends start_tunnel over
  // one only to replace a session it cannot adopt (another sign-in's, a
  // version or credential mismatch). So the floor holds across the gap, kill
  // switch on or off, and still holds if this start then fails, until the next
  // start captures again or the user disconnects (TeardownPolicy.h). The same
  // for the start that reconnects a session whose floor is already held for it
  // (heldForReconnect_): read as a failed start's gap, its internal teardown
  // would lift that floor with the kill switch off and let the traffic out for
  // the whole bring-up.
  const bool restartingCapturedSession =
      (netConfig_ != nullptr &&
       (state_ == proto::TunnelState::Up || state_ == proto::TunnelState::Preparing)) ||
      heldForReconnect_.load();
  // THE BALANCE GATE'S HOLD CARRIES INTO THE START IT ADMITTED (TeardownPolicy.h,
  // owner 2026-12-18). Read as a failed start's gap, the teardown below would
  // lift it with the kill switch off a moment before this start puts
  // CONNECTING in force; handed over, it stays as it is across that moment.
  const bool startGateHeld = startGateHold_;
  startGateHandover_ = startGateHeld;
  StopLocked(/*finalDisarm=*/false, /*disconnect=*/false,
             /*selfInitiated=*/restartingCapturedSession);  // idempotent restart
  startGateHandover_ = false;
  if (startGateHeld) {
    startGateHold_ = false;
    SetStartGateDeadline(-1);
  }
  // On the watchdog's capture timing, which its sampler and evaluator read too.
  auto readiness = std::make_shared<CaptureReadiness>(deadTunnelWatchdog_.settings().capture);
  std::atomic_store(&captureReadiness_, readiness);
  if (stopGeneration_.load() != stopGeneration) readiness->Cancel();
  // A NEW ATTEMPT CLEARS THE LAST TEARDOWN'S REASON. Left set, a failsafe stop
  // would keep explaining itself over the top of the connection that replaced
  // it — the app renders "URnetwork disconnected you" beside a live tunnel.
  lastStopReason_.store(kStopReasonNone);

  // REFUSE TO START ON TOP OF A DEVICE THAT IS STILL HELD. The teardown above is
  // bounded, so it can return having LEFT the previous session's DeviceLocal
  // and wintun adapter alive on a detached thread (see TearDownSessionLocked).
  // Building a second session over that would ask wintun to create a second
  // adapter carrying the same pinned GUID while the first still holds it, with
  // two DeviceLocals and two packet pumps behind it — a worse machine state
  // than the failure that got us here, and one no revert path understands.
  //
  // THE QUESTION IS ASKED ABOUT NOW, NOT ABOUT THE PAST. This used to read
  // `if (TeardownAbandoned())` — a process-global one-way bool with no clear
  // path — and on 2026-08-11 that cost two testers their VPN: a teardown ran
  // 2013 ms against a 2000 ms budget, was abandoned by thirteen milliseconds,
  // FINISHED 392 ms later having released everything, and every Connect for the
  // rest of the process's life was refused with "its device is still held". It
  // had been free for 2.2 seconds. The gate each abandoned worker signals
  // through is retained now (StopBudget.h), so the same worker that caused the
  // refusal can withdraw it, and this is where that is re-read.
  // AND ONCE THIS PROCESS HAS DECIDED TO LEAVE, IT LEAVES. Asked before the
  // sweep and answered without it, because the sweep can legitimately say "clear"
  // during the second kSelfRestartGrace leaves on the clock for the reply to
  // reach the app: the abandoned worker finishes at, say, 300ms, a Connect
  // arrives at 500ms, and it would be allowed to build a wintun adapter, rewrite
  // this machine's routes and DNS, arm the firewall — and then be terminated at
  // 1000ms by a countdown that was armed before it started. That is recoverable
  // only by the floor, and to the user it looks like precisely the bug this whole
  // change is about: press Connect, watch it die, no reason given. A start we
  // will not live to keep is not a start.
  if (SelfRestartPending()) {
    SetStateLocked(proto::TunnelState::Error);
    error_ =
        "this service is already restarting itself — reconnecting in a few "
        "seconds";
    LogWarn("tunnel: REFUSING to start — this process has ALREADY committed to "
            "ending itself so the scm restarts it clean, and is inside the "
            "{}ms grace it leaves for that reply to reach the app. Even if the "
            "wedged teardown has finished in the meantime, a session started "
            "now would be killed mid-bring-up by a countdown it cannot see. The "
            "start after the restart is the one that works.",
            kSelfRestartGrace.count());
    return StatusLocked();
  }

  const AbandonedTeardownSweep abandoned = SweepAbandonedTeardowns();
  // SAY SO. A refusal that quietly stops happening is indistinguishable in a log
  // from a refusal that never happened, and this is the line that tells the next
  // reader the budget was too tight rather than the machine broken.
  if (abandoned.completed_late > 0)
    LogWarn("tunnel: {} previously ABANDONED sdk teardown(s) have since "
            "FINISHED and released the device, adapter and pump they were "
            "holding. The refusal they caused is withdrawn and this start "
            "proceeds normally — they overran their {}ms budget, they were not "
            "wedged.",
            abandoned.completed_late, kSdkTeardownBudget.count());
  if (abandoned.outstanding > 0) {
    SetStateLocked(proto::TunnelState::Error);
    // RECOVERY IS PERFORMED, NOT PRESCRIBED. Telling a user to run sc.exe is a
    // dead end wearing an error message's clothes. The installed service has
    // SC_ACTION_RESTART (InstallService in main.cpp), so ending this process IS
    // the fix: the adapter the worker is holding dies with it as a PnP surprise
    // removal, the SCM starts a clean one (in 5 s, longer only after other
    // recent deaths: install::kFailureActions), and the app reattaches by itself
    // (SdkHost::OnServiceDisconnected -> ScheduleServiceRetry).
    //
    // StopLocked has already requested machine cleanup before SDK teardown.
    // Process exit remains the adapter backstop; owner release is not a fresh
    // OS-state verification.
    const bool restarting = RequestSelfRestart(
        "a previous sdk teardown is still holding this session's device");
    error_ = restarting
                 ? "a previous teardown is still holding its device, so this "
                   "service is restarting itself now — reconnecting in a few "
                   "seconds"
                 : "a previous teardown is still holding its device; this "
                   "service process must be restarted before another tunnel "
                   "can start";
    LogError("tunnel: REFUSING to start — {} abandoned sdk teardown(s) have "
             "NOT finished and still hold a device, adapter and pump. A second "
             "session would ask wintun for a second adapter on the same pinned "
             "guid. {}",
             abandoned.outstanding,
             restarting
                 ? "This process is ending itself so the scm restarts it clean; "
                   "prior route/DNS cleanup=attempted os_state=unverified."
                 : "Nothing can restart this process for you here — stop it and "
                   "run it again.");
    return StatusLocked();
  }
  activeInstanceId_ = config.instance_id;
  rpcSessionId_ = config.rpc_session_id;
  // What a disconnect that keeps this session's device says the provider-only
  // device then serves (ResumeProvidingLocked).
  sessionIdentity_ = proto::StartProvider{};
  sessionIdentity_.by_jwt = config.by_jwt;
  sessionIdentity_.network_space_json = config.network_space_json;
  sessionIdentity_.instance_id = config.instance_id;
  sessionIdentity_.device_description = config.device_description;
  sessionIdentity_.device_spec = config.device_spec;
  sessionIdentity_.app_version = config.app_version;
  excludedPaths_ = config.excluded_app_paths;
  allowlist_ = config.allowlist_mode;
  // The start carries the app's current split rules: the firewall applies
  // them from this start's first policy on (BaseWfpConfig), and the pinned
  // apps are the flow-owner lookup's (step 4/8).
  pinnedApps_ = config.pinned_app_paths;
  flowOwner_.SetPinnedApps(pinnedApps_);
  {
    split::Rules rules;
    rules.include_mode = config.allowlist_mode;
    rules.app_paths = config.excluded_app_paths;
    rules.bypass_routes = config.bypass_routes;
    StoreSplitRules(rules);
  }
  SetStateLocked(proto::TunnelState::Starting);
  // The clamp wins over the request, and it is applied HERE, once, before
  // anything reads the mode. Everything downstream — the fence, the step-6
  // precondition, the reported state and mode — reads startMode_, so a clamped
  // process cannot have a Tunnel-mode session by any route.
  if (rpcOnlyClamp_.load() && config.mode != proto::StartMode::RpcOnly) {
    LogWarn("tunnel: start requested mode={} but this process is clamped to "
            "rpc-only; serving it as rpc-only. The reply reports mode=rpc_only "
            "and state=rpc_only, so the caller can see it did not get a tunnel.",
            proto::ToString(config.mode));
    startMode_ = proto::StartMode::RpcOnly;
  } else {
    startMode_ = config.mode;
  }
  const bool rpcOnly = startMode_ == proto::StartMode::RpcOnly;
  error_.clear();
  // startMode_ and error_ both moved without a state transition (SetStateLocked
  // ran above them), and mode is one of the facts the app decides on — an
  // rpc-only session is one that never has routes, in both directions. Publish.
  PublishStatusLocked();

  // === THE HOLD FROM THE CONNECT REQUEST ===================================
  //
  // THE USER'S TRAFFIC IS HELD FROM HERE ON, KILL SWITCH ON OR OFF (owner rule
  // 2026-12-16, connect/CODESTYLE.md "Connected apps hold traffic until a
  // provider is available"; this gap closed 2026-12-18, owner "fix it"). The
  // capture stage below comes after steps 1-5, and a VM measured those at
  // 0.3-0.6 s after start_tunnel: from Off, a connection the user opened in that
  // time completed in the clear. So the policy goes in first, as the first
  // thing this start does to the machine: CONNECTING, the armed floor (our
  // service, our app and its API calls, loopback, the LAN, DHCP, NDP) plus the
  // host-DNS window steps 3-5 resolve through (StartEntryPolicyFor). Port 25 is
  // held with the rest: there is no SMTP permit in the hold (owner 2026-12-18,
  // pinned by the selftest); the SMTP exemption applies once the tunnel has its
  // destination, as before. Nothing before this line touches the network, and
  // the teardown above has already settled the previous session's floor. The
  // capture stage hands over to Connected. A start that fails or is cancelled
  // before capture goes through StopLocked as FailedStart: with the kill switch
  // off the policy is lifted there, so nothing is left behind; with it on it
  // holds armed. The user's Disconnect follows the kill switch.
  //
  // === THE RETRY PATH ======================================================
  //
  // OPEN THE DNS WINDOW HERE, BEFORE ANYTHING RESOLVES. This is the single line
  // that keeps the Armed/Connecting split from silently breaking reconnection,
  // and it is at the top rather than at step 6/8 because THE RESOLUTION HAPPENS
  // AT STEPS 3-5, before step 6 exists:
  //
  //   3/8 importNetworkSpaceFromJson
  //   4/8 newDeviceLocal* — the first thing that dials the platform BY NAME
  //   5/8 setRpcServer
  //   ... the fence ...
  //   6/8 the firewall policy   <- where the policy USED to be applied
  //
  // The state on entry is whatever StopLocked just left. With the kill switch on
  // that is ARMED — StopLocked(finalDisarm=false) narrows to Armed and holds it
  // across the gap, which is the entire point of a kill switch — so every
  // attempt AFTER the first (the user pressing connect again, the app
  // re-bootstrapping on resume, any future automatic retry or backoff) would run
  // steps 3-5 under a policy with NO DNS PATH. It would fail at 3/8 or 4/8,
  // return through StopLocked to Armed, and fail identically forever: armed ->
  // cannot resolve -> cannot connect -> still armed. Widening at step 6 would be
  // too late by three steps.
  //
  // Both reasons above meet here, in one install: from Off (kill switch off, or
  // on and set by this very request) it is the hold; from Armed it is also the
  // DNS window. Gated on !rpcOnly alone, because that mode's promise is that it
  // writes nothing to this machine, and a filter is something.
  if (StartEntryPolicyFor(rpcOnly, killSwitch_.load()) == StartEntryPolicy::Connecting) {
    const WfpState entered = wfp_.State();
    if (entered == WfpState::Off)
      LogInfo("tunnel: a connection attempt is starting — holding the user's "
              "traffic from the request on (kill switch {}): CONNECTING before "
              "step 1/8, so nothing but our own service, our own app, loopback, "
              "the LAN, DHCP, NDP and the start's name resolution leaves this "
              "machine until the tunnel captures it.",
              killSwitch_.load() ? "on" : "off");
    else
      LogInfo("tunnel: a connection attempt is starting while the firewall is {} — "
              "widening to CONNECTING before step 3/8 so our own name resolution "
              "has a path. Steps 3-5 resolve the platform host; step 6/8 is far too "
              "late to open it.",
              ToString(entered));
    if (!ApplyWfpLocked(WfpState::Connecting)) {
      // Not fatal on its own, as the capture stage's own install is not with
      // the kill switch off: failing the start here would turn a firewall
      // hiccup into a machine that cannot connect. From Armed the attempt may
      // still resolve from the DNS Client cache; from Off nothing is held until
      // the capture stage tries again. It is loud because the likely next
      // symptom is a start that dies at 3/8 or 4/8 for no visible reason, or
      // traffic in the clear until capture.
      LogError("tunnel: could not put CONNECTING in force at the start ({}). {}",
               wfp_.LastError(),
               entered == WfpState::Off
                   ? "Nothing holds the user's traffic until the capture stage "
                     "installs the policy."
                   : "The armed policy has no DNS path, so this attempt can only "
                     "resolve from the OS cache and will probably fail at step "
                     "3/8 or 4/8.");
    }
  }

  // Named so a failure says which step threw. Nothing here has run before, so
  // "it stopped after step 3" is the whole diagnosis on the first real start.
  const char* step = "init";
  const int64_t startedAtMillis = NowMillis();
  LogInfo("tunnel: starting mode={} (rpc={} device=\"{}\" spec=\"{}\" app={} "
          "jwt={}B split={} paths={})",
          proto::ToString(startMode_), config.rpc_listen_hostport,
          config.device_description, config.device_spec, config.app_version,
          config.by_jwt.size(), config.allowlist_mode ? "allowlist" : "denylist",
          config.excluded_app_paths.size());
  if (rpcOnly) {
    // Loud, and at the top, because every line after this one has to be read in
    // this light: no adapter is created, no address, no route and no DNS entry
    // is written, and the sequence RETURNS after step 5. Nothing below can
    // reach step 6.
    LogWarn("tunnel: RPC-ONLY MODE — no wintun adapter, and the machine's "
            "ROUTES AND DNS WILL NOT BE TOUCHED. Steps 1, 6, 7 and 8 are "
            "skipped; the session ends at the rpc listener (step 5) and reports "
            "state 'rpc_only', never 'up'. No traffic is carried.");
  }

  try {
    // --- 1/8 wintun adapter (installs the driver on first use; needs SYSTEM) ---
    // Created FIRST, before any SDK object: the adapter is what the egress
    // binding below has to exclude, and it carries no address or route yet so
    // it cannot attract traffic while we set the rest up.
    step = "1/8 wintun";
    if (rpcOnly) {
      // Step 1 is the ONLY one of steps 1-5 that needs elevation, and the only
      // thing steps 2-5 want from it is the LUID step 2 excludes — which a zero
      // LUID expresses exactly (see EgressMonitor's ctor). Skipping it is what
      // lets this mode run unelevated.
      LogInfo("tunnel: [1/8] SKIPPED (rpc-only): no wintun adapter is created, "
              "so this mode needs no elevation");
      // The stop point is checked in BOTH branches, not once after the if/else,
      // because what step 1 left behind is the whole content of the message and
      // it differs completely between them.
      if (HaltAfterStepLocked(
              1, "NOTHING — step 1 was skipped in rpc-only mode, so no wintun "
                 "adapter was created. If you wanted the adapter, drop "
                 "--rpc-only and run elevated"))
        return StatusLocked();
    } else {
      const std::filesystem::path dll = ExeDir() / L"wintun.dll";
      LogInfo("tunnel: [1/8] loading wintun from {}", dll.string());
      // The Windows error code goes into the message the user sees: it is
      // what tells a missing DLL, a non-elevated process and a blocked driver
      // apart (WintunError.h).
      DWORD wintunError = 0;
      wintun_ = Wintun::Load(dll, &wintunError);
      if (!wintun_)
        throw std::runtime_error(wintun_error::LoadFailure(wintunError));
      adapter_ = WintunAdapter::Create(*wintun_, ids::kTunAdapterName,
                                       ids::kTunAdapterGuid, kRingCapacity,
                                       &wintunError);
      if (!adapter_)
        throw std::runtime_error(wintun_error::AdapterFailure(wintunError));
      NET_IFINDEX tunIndex = 0;
      NET_LUID tunLuid = adapter_->Luid();
      ::ConvertInterfaceLuidToIndex(&tunLuid, &tunIndex);
      // Log the GUID and alias wintun ACTUALLY assigned, not the ones we asked
      // for. WintunCreateAdapter treats the GUID as a request, and those two
      // values are exactly what the startup orphan sweep matches on — if a
      // sweep ever fails to find a stranded adapter, this line is the answer.
      GUID assignedGuid{};
      const std::string requestedGuid = GuidText(ids::kTunAdapterGuid);
      std::string guidText = "?";
      if (::ConvertInterfaceLuidToGuid(&tunLuid, &assignedGuid) == NO_ERROR)
        guidText = GuidText(assignedGuid);
      LogInfo("tunnel: [1/8] adapter up: luid {:#x}, guid {} ({}), interface {}",
              tunLuid.Value, guidText,
              guidText == requestedGuid ? "as requested"
                                        : "NOT the requested " + requestedGuid,
              NetworkConfig::DescribeInterface(tunIndex));
      // GATE B's stop point: the adapter exists and carries nothing. This is the
      // one boundary --rpc-only structurally cannot reach.
      if (HaltAfterStepLocked(
              1, "a wintun adapter with NO address, NO route and NO dns server "
                 "— an interface exists on this machine, and nothing is routed "
                 "to it"))
        return StatusLocked();
    }

    // --- 2/8 R1: bind the SDK's egress to the physical interface. ---
    // Ordering is the whole mechanism, and it is load-bearing twice over:
    //   * BEFORE any SDK object exists, so no socket is ever created unbound
    //     (an unbound socket keeps whatever route it resolved and will follow
    //     the tun once step 6 installs the routes);
    //   * BEFORE step 6 installs those routes, so DiscoverEgress still sees a
    //     clean table and picks the physical default route.
    // Do not move this below the NetworkSpace/DeviceLocal construction.
    step = "2/8 egress (R1)";
    // No adapter in rpc-only mode, so there is no tun to exclude: a zero LUID
    // says so literally, and DiscoverEgress's `luid == tunLuid` test then
    // matches nothing. Nothing is faked.
    const NET_LUID egressExcludeLuid = adapter_ ? adapter_->Luid() : NET_LUID{};
    LogInfo("tunnel: [2/8] binding sdk egress to the physical interface ({})",
            rpcOnly ? "rpc-only: no tun to exclude, so this is a preference, "
                      "not R1 protection"
                    : "R1");
    egress_ = std::make_unique<EgressMonitor>(egressExcludeLuid);
    // Set before Start(), which refreshes synchronously. The handler takes only
    // splitMutex_ — see the note on it in the header; it must not take mutex_,
    // which this thread is holding right now and StopLocked holds while waiting
    // for the monitor's callbacks to drain.
    egress_->SetOnChange([this](EgressInterfaces e) { OnEgressChanged(e); });
    // THE SECOND CALLBACK, AND THE ONE THAT COVERS THE OWNER'S CASE. SetOnChange
    // above fires when the binding moves, which a cable coming out does not do
    // (the index is deliberately retained) — so it cannot be the hook that tells
    // the SDK the network moved. This one fires whenever an observation moves
    // the network the SDK's sockets ride, the cable out included
    // (EgressChangeFilter), and never for churn that moves nothing: each one
    // kicks every transport in this process.
    //
    // It must do almost nothing: it runs on a system worker thread that
    // EgressMonitor::Stop() waits for, so it records the event and returns. The
    // SDK calls happen on the watchdog's own thread, coalesced.
    egress_->SetOnNetworkEvent(CaptureNetworkEventHandler(readiness,
        [this](const auto& session, int64_t eventMillis) {
          return deadTunnelWatchdog_.NoteNetworkEvent(session, eventMillis);
        }));
    egress_->SetOnNetworkQualityEvent(
        [this] { deadTunnelWatchdog_.NoteNetworkQualityEvent(); });
    // Whether there is any network at all, from Start()'s reading on: the
    // watchdog's sdk thread tells the device, which hides the slow internet
    // notice while there is none and lets the app retry a failed connect when
    // it comes back. Recorded only, as the two above.
    egress_->SetOnNetworkAvailable(
        [this](bool available) { deadTunnelWatchdog_.NoteNetworkAvailable(available); });
    // This device's own addresses, which the network's routes leave out. The
    // tunnel's device only; an rpc-only one owns no tun.
    if (!rpcOnly) egress_->SetOnObserved([this, tun = egressExcludeLuid] { ReadLocalPath(tun); });
    egress_->Start();  // logs the chosen interface; keeps it current on change
    // The binding Status() reports, from the monitor that owns it (see
    // liveEgressIndex4_). Start() has reported it already when there is one;
    // this also clears whatever an earlier session left when there is not.
    {
      const EgressInterfaces bound = egress_->Current();
      liveEgressIndex4_.store(static_cast<int64_t>(bound.index4));
      liveEgressIndex6_.store(static_cast<int64_t>(bound.index6));
    }
    if (egress_->Current().index4 == 0) {
      // Not fatal — there may genuinely be no network yet, and the monitor will
      // bind as soon as one appears — but it is the R1 hazard, so it is loud.
      // With no tun there is no loop to fall into, so it is only a note.
      if (rpcOnly) {
        LogWarn("tunnel: [2/8] no physical ipv4 egress interface (rpc-only: no "
                "tun exists, so there is nothing to loop into)");
      } else {
        LogError("tunnel: [2/8] no physical ipv4 egress interface; R1 protection "
                 "is NOT in force yet");
      }
    }
    // GATE C's stop point: the egress binding is decided and logged, and no
    // route has been written, so `Get-NetTCPConnection -OwningProcess <pid>` can
    // be read against a still-clean route table.
    if (HaltAfterStepLocked(
            2, "the sdk's egress bound to the physical nic — a setting inside "
               "this process only; no interface, route or dns entry on this "
               "machine was changed by it"))
      return StatusLocked();

    // --- 3/8 NetworkSpace (own storage; import the app's space json) ---
    step = "3/8 network space";
    // The network country the app read, in force before the space and its
    // device exist, so their first extender dials already have it.
    SetNetworkCountry(config.network_country_code, config.network_country_source);
    if (handedOff.space) {
      // The provider-only device's space: the same json, imported by the same
      // rules (the identity matched), and the one its device runs in.
      LogInfo("tunnel: [3/8] keeping the provider-only device's network space");
      networkSpace_ = std::move(handedOff.space);
      handedOff.space.reset();
    } else {
      LogInfo("tunnel: [3/8] opening the network space in {}",
              SdkStorageDir(true).string());
      networkSpace_ = ImportNetworkSpaceLocked(config.network_space_json);
    }
    if (HaltAfterStepLocked(
            3, "an open network space under the service's own storage root — "
               "files, and nothing else"))
      return StatusLocked();

    // --- 4/8 DeviceLocal (stable provider identity via persisted key material) ---
    step = "4/8 device";
    if (handedOff.device) {
      // The provider-only device, by pointer (its address never moves). Every
      // one of its sockets was bound to the physical interface from the first
      // (StartProviderEgressLocked) and the binding is in force now (step 2/8),
      // so none of them follows step 6/8's routes into the tun. Its hotspot
      // proxy comes with it: StartProvider started one as it made the device,
      // and a device a disconnect kept runs the one its session started.
      device_ = std::move(handedOff.device);
      handedOff.device.reset();
      LogInfo("tunnel: [4/8] the provider-only device becomes this session's device "
              "client_id={} (its transports, peers and contracts carry over; nothing "
              "was rebuilt)",
              device_->getClientId());
    } else {
      // The same construction the provider-only device uses (NewDeviceLocked):
      // one copy of the identity rules for both.
      device_ = std::make_unique<urnet::DeviceLocal>(NewDeviceLocked(
          *networkSpace_, config.by_jwt, config.device_description, config.device_spec,
          config.app_version, config.instance_id, "tunnel: [4/8]"));
      LogInfo("tunnel: [4/8] device client_id={}", device_->getClientId());
      // The device's hotspot proxy (sdk hotspot_proxy.go, Settings > Hotspot
      // proxy), which lives as long as the device. Started before the rpc
      // listener (step 5/8), so a choice the app's DeviceRemote queued finds it
      // at the first sync. Nothing listens until the owner turns it on; then it
      // binds only the address of this computer's mobile hotspot or shared
      // connection, admits only that subnet, asks every request for its
      // credentials, and dials only through the tunnel.
      device_->startHotspotProxy();
    }

    // Per-flow app attribution — "which program owns this connection" — fed to
    // the SDK's FlowOwnerLookup seam. THE FIRST CALLER OF setFlowOwnerLookup IN
    // THIS REPO: the seam has existed with a nil default (no attribution, one
    // branch cost on the SDK's egress path) since the smart-routing design.
    //
    // Installed HERE, right after DeviceLocal exists and BEFORE anything past
    // this point can carry a packet — steps 5-8 still have to run (the rpc
    // listener, the firewall widen, network settings, the pump) before this
    // session is up. The lambda below is the ONLY thing that touches
    // flowOwner_ from the SDK's side. It runs on the packet path through a
    // C -> Go -> C callback chain, once per new flow: it answers from the
    // newest table read when that read has the flow, and otherwise waits for
    // a read that starts after the flow's first packet, at most
    // FlowOwner::kMaxWait, so that the answer connect keeps for the flow's
    // life is right (FlowOwner.h).
    //
    // flowOwner_ is a TunnelController member that OUTLIVES this session
    // (like wfp_); Start() is idempotent, so a reconnect re-installs the
    // lookup on the new DeviceLocal without spinning up a second worker.
    //
    // ONLY WHILE AN APP IS PINNED, and it answers only for a pinned app (the
    // seam's contract; FlowOwner.h). Installed on every session before, it
    // made every flow it could attribute an app pin. A pin set later installs
    // it then (SetSplitTunnel).
    flowOwnerInstalled_ = false;
    SyncFlowOwnerLookupLocked();

    if (HaltAfterStepLocked(
            4, "a live DeviceLocal and its persisted identity — sockets to the "
               "platform, over the PHYSICAL nic; still no interface, route or "
               "dns entry of ours on this machine"))
      return StatusLocked();

    // --- 5/8 mTLS RPC listener the app's DeviceRemote dials ---
    step = "5/8 rpc";
    LogInfo("tunnel: [5/8] starting the device rpc listener on {}",
            config.rpc_listen_hostport);
    device_->setRpcServer(config.rpc_server_pem, config.rpc_client_cert_pem,
                          config.rpc_listen_hostport);
    rpcHostPort_ = config.rpc_listen_hostport;
    // The endpoint the app's DeviceRemote dials, and steps 6-8 can take seconds
    // — long enough for a get_state to be served in between. Publish it now
    // rather than at the next transition.
    PublishStatusLocked();

    // --- the window trace (URNETWORK_SDK_TRACE; off unless set) --------------
    //
    // Started HERE, at the end of step 5, and deliberately BEFORE the fence:
    //
    //   * the device exists, so there is something to sample;
    //   * it is before step 6, so the trace covers the whole destructive half as
    //     well as the session, and the first window's formation — which is the
    //     thing being measured — happens after the app connects, i.e. long after
    //     this point;
    //   * it is reached in rpc-only mode too. That is on purpose: window
    //     formation needs no tun, no routes and no elevation, so the trace can
    //     be exercised unelevated with `--rpc-only` before it is trusted in an
    //     elevated run.
    //
    // Read from the environment per session rather than cached, so a service
    // left running can be re-traced by restarting the session.
    if (const WindowTraceConfig traceCfg = WindowTraceFromEnvironment();
        !traceCfg.error.empty()) {
      // Not fatal. A malformed diagnostic flag must not stop a tunnel, and it
      // must not silently become an enabled one either — so it is off, and it
      // says so at WARN where the operator who typed it will see it.
      LogWarn("tunnel: [5/8] {} The window trace is OFF for this session.",
              traceCfg.error);
    } else if (traceCfg.enabled) {
      trace_.Start(&*device_, traceCfg);
    }

    // The step-5 stop point sits BEFORE the fence, so that when --stop-after=5
    // and --rpc-only are both given the one that does LESS wins. Both end the
    // sequence at the same step; only this one also gives the rpc listener and
    // the DeviceLocal back. "Stops things earlier, never widens them" decides
    // the tie, and the rpc-only clamp is untouched either way — it is still in
    // force for every subsequent start, and the fence below is still the thing
    // that stops a clamped session reaching step 6.
    if (HaltAfterStepLocked(
            5, "the mTLS rpc listener the app dials — a loopback socket in this "
               "process; the machine's routes and dns are still exactly as they "
               "were"))
      return StatusLocked();

    if (readiness->Cancelled()) {
      StopLocked(/*finalDisarm=*/true);
      return StatusLocked();
    }

    // === THE FENCE ==========================================================
    // Everything above this line is inert with respect to the machine's
    // network. Step 6, below, is the first call that rewrites routes and DNS.
    //
    // In rpc-only mode the sequence ends HERE, by returning out of the
    // function — not by skipping a block, not by a conditional wrapped around
    // the destructive steps, and not by a flag consulted further down. There is
    // no control path from this point to step 6 in this mode.
    if (rpcOnly) {
      SetStateLocked(proto::TunnelState::RpcOnly);
      upSinceMillis_ = NowMillis();
      PublishStatusLocked();  // the uptime clock, set after the transition
      // The device hears about network changes the way a tunnel session's does:
      // from the watchdog's sampler, the one thread that tells it. Without one
      // the monitor's events found no listener and an rpc-only device was never
      // told, so it re-dialled a switch only on its transports' timeouts. The
      // failsafe has nothing to judge here — it judges only a tunnel that is up —
      // so it gets no handler, and with no capture to wait for there is no
      // readiness callback either.
      deadTunnelWatchdog_.Start(&*device_, nullptr, {}, readiness);
      EgressInterfaces bound = egress_->Current();
      LogInfo("tunnel: RPC-ONLY UP in {}ms (rpc={} egress_v4_ifindex={}). Steps "
              "6/8 (routes+dns), 7/8 (split tunnel) and 8/8 (packet pump) were "
              "NOT run: no route, no dns entry and no address were written, and "
              "no active marker was set. The machine's network is untouched and "
              "no traffic is carried.",
              upSinceMillis_ - startedAtMillis, rpcHostPort_, bound.index4);
      return StatusLocked();
    }

    // === CAPTURE AT CONNECT (owner rule, 2026-12-16) =======================
    //
    // connect/CODESTYLE.md "Connected apps hold traffic until a provider is
    // available": the pump, split routing, firewall, routes and DNS go in NOW,
    // before any provider is proven, kill switch on or off, so nothing the user
    // sends takes the ordinary route while the connect is in flight. This
    // overrides the deferred capture of 2026-09-21 (3ba89691), which returned
    // Preparing with no routes and let this machine's traffic leave in the clear
    // until a provider was proven.
    //
    // The app selects a destination only once this reply reaches it, so the
    // pump holds every captured packet until the device has one
    // (DestinationGate). Preparing now means captured and waiting for the first
    // proven provider; that proof moves the report to Up (ActivateCapture) and
    // changes nothing on the machine. A capture that fails is a failed start:
    // the catch below runs StopLocked(finalDisarm=false), and the kill switch
    // decides the gap. A Stop that cancelled it is the user's: finalDisarm=true,
    // as the Stop waiting for this lock will run anyway. The failure is named by
    // its stage, never by the exception's text: the stages call the sdk, whose
    // messages can carry endpoints or identifiers, and the catch below copies
    // what it gets into error_ and the log.
    CaptureResult captured = CaptureResult::Cancelled;
    try {
      captured = BringUpTunnelLocked(*readiness, step, restartingCapturedSession);
    } catch (const std::exception&) {
      throw std::runtime_error(std::string("tunnel capture failed at ") + step);
    }
    switch (captured) {
      case CaptureResult::Halted:
        return StatusLocked();  // a debug stop point already unwound the session
      case CaptureResult::Cancelled:
        StopLocked(/*finalDisarm=*/true);
        return StatusLocked();
      case CaptureResult::Active:
        break;
    }
    // Captured again: a floor held for this reconnect has done its job.
    SetHeldForReconnect(false);
    SetStateLocked(proto::TunnelState::Preparing);
    WatchForCaptureLocked();
    LogInfo("tunnel: stage=bootstrap outcome=rpc-ready capture=active proof=pending "
            "routes=true dns={} firewall={} kill_switch={} elapsed_ms={}",
            netConfig_ != nullptr && netConfig_->DnsApplied(), ToString(wfp_.State()),
            killSwitch_.load(), NowMillis() - startedAtMillis);
  } catch (const std::exception& e) {
    error_ = e.what();
    SetStateLocked(proto::TunnelState::Error);
    LogError("tunnel: start FAILED at step {} (mode={}): {}", step,
             proto::ToString(startMode_), error_);
    // finalDisarm=false: a failed start is not a user disconnect. With the kill
    // switch on, the policy stays Armed so a start that died halfway does not
    // hand the machine back to the clear. A failed RESTART over a live captured
    // session holds the floor with the switch off too: the app began it, and
    // the user is still connected (TeardownPolicy.h).
    StopLocked(/*finalDisarm=*/false, /*disconnect=*/false,
               /*selfInitiated=*/restartingCapturedSession);
    SetStateLocked(proto::TunnelState::Error);  // StopLocked resets to Stopped
  }

  return StatusLocked();
}

// The capture transaction, run by StartLocked at Connect with no provider
// proven (ApplyCapture, CaptureReadiness.h). Caller holds mutex_; all SDK
// preparation precedes machine-wide changes.
CaptureResult TunnelController::BringUpTunnelLocked(CaptureReadiness& readiness,
                                                    const char*& step,
                                                    bool holdFloorOnRollback) {
  if (startMode_ != proto::StartMode::Tunnel || !adapter_ || !device_)
    throw std::runtime_error("capture requires a prepared tunnel session");

  TunnelNetworkSettings settings;
  return ApplyCapture(
      readiness,
      [&](CaptureStage stage) {
        switch (stage) {
          case CaptureStage::Prepare: {
            step = "adapter settings";
            // Complete SDK calls before installing any machine-wide policy.
            settings.local_address_v4 = device_->tunnelLocalAddress();
            if (settings.local_address_v4.empty())
              settings.local_address_v4 = "169.254.2.1";
            settings.prefix_v4 = 24;
            settings.mtu = kTunnelMtu;
            if (auto dns = device_->tunnelDnsAddressesIpv4(); dns && !dns->empty())
              settings.dns_servers_v4 = *dns;
            else
              settings.dns_servers_v4 = {urnet::getDefaultTunnelDnsAddressIpv4()};
            settings.local_address_v6 = device_->tunnelLocalAddressIpv6();
            if (settings.HasIpv6()) {
              const int64_t prefix = urnet::getTunnelLocalPrefixLengthIpv6();
              settings.prefix_v6 =
                  (0 < prefix && prefix <= 128) ? static_cast<uint8_t>(prefix) : 64;
              if (auto dns = device_->tunnelDnsAddressesIpv6(); dns && !dns->empty())
                settings.dns_servers_v6 = *dns;
              else
                settings.dns_servers_v6 = {urnet::getDefaultTunnelDnsAddressIpv6()};
            }
            StartNetworkRoutesLocked(settings);
            step = "packet pump and split tunnel";
            // Use the latest app rules, and prepare both directions before
            // capture routes exist. The pump starts with its destination gate
            // closed: it holds what the routes bring it until the app's
            // destination reaches the device. The load's answer is per-app
            // split tunneling's availability, in every status from the next
            // publish on (Common/AppSplit.h): a driver Windows refuses fails
            // open here, as it must, and the app is told instead of drawing
            // rules that nothing applies.
            appSplit_.store(splitTunnel_.Open());
            PushExcludedToDriver(excludedPaths_, allowlist_);
            if (!pump_) {
              pump_ = std::make_unique<PacketPump>(*adapter_, *device_);
              if (!pump_->Start())
                throw std::runtime_error("packet pump failed to start");
            }
            LogInfo("tunnel: stage=packet-pump outcome=ready capture=false");
            return true;
          }
          case CaptureStage::Firewall: {
            step = "capture firewall";
            // Read actual defaults, not the monitor's retained binding: a lost
            // uplink keeps its old binding deliberately to prevent routing loops.
            const auto egress = NetworkConfig::DiscoverEgress(adapter_->Luid());
            if (egress.index4 == 0 && egress.index6 == 0)
              throw std::runtime_error("no physical default route");
            if (!ApplyWfpLocked(WfpState::Connecting)) {
              if (killSwitch_.load())
                throw std::runtime_error("kill switch policy unavailable");
              LogWarn("tunnel: stage=capture-firewall outcome=unavailable "
                      "kill_switch=false");
            }
            return true;
          }
          case CaptureStage::Network: {
            step = "capture routes and DNS";
            netConfig_ = std::make_unique<NetworkConfig>(adapter_->Luid());
            SetActiveMarker(true);
            if (!netConfig_->Apply(settings))
              throw std::runtime_error("network configuration failed");
            InstallNetworkRoutesLocked();
            appliedResolvers_ = settings.dns_servers_v4;
            tunAddressV4_ = settings.local_address_v4;
            appliedResolversV6_ = netConfig_->AppliedIpv6()
                                      ? settings.dns_servers_v6
                                      : std::vector<std::string>{};
            PublishStatusLocked();
            if (!netConfig_->DnsApplied())
              throw std::runtime_error("tunnel DNS configuration failed");
            return true;
          }
          case CaptureStage::Connected: {
            step = "connected firewall";
            if (wfp_.State() != WfpState::Off &&
                !ApplyWfpLocked(WfpState::Connected))
              throw std::runtime_error("connected policy unavailable");
            NetworkConfig::FlushResolverCache();
            // The historical debug labels are retained. Preparation always
            // precedes capture; no debug mode may install routes into a stopped pump.
            if (HaltAfterStepLocked(6, "capture routes and DNS applied at connect, "
                                      "with the pump already ready") ||
                HaltAfterStepLocked(7, "capture with current split-tunnel rules") ||
                HaltAfterStepLocked(8, "the complete proven tunnel"))
              return false;
            return true;
          }
        }
        return false;
      },
      [&] {
        // Idempotent even if a debug stop already unwound the session. Every
        // rollback is followed by StopLocked (a failed start, a cancellation or
        // a debug stop), so it gives the machine back as that teardown would:
        // a failed start's gap is the kill switch's, but a restart's floor
        // holds (TeardownPolicy.h). Lifted here, the StopLocked after it would
        // find nothing in force and nothing captured to hold.
        RevertMachineStateLocked(/*finalDisarm=*/false, netConfig_ != nullptr,
                                 /*selfInitiated=*/holdFloorOnRollback);
        LogInfo("tunnel: stage=capture outcome=rolled-back cleanup=attempted "
                "routes=false dns=false facts=ownership os_state=unverified "
                "firewall={}", ToString(wfp_.State()));
      });
}

// The captured session's watch while it waits for its first proven provider:
// the pump's counters, so the verdict judges it as it judges an Up session (a
// hold and a reconnect for no exit or nothing coming back, a teardown for a
// wedged sdk), and the proof callback that reports it Up.
void TunnelController::WatchForCaptureLocked() {
  const auto readiness = std::atomic_load(&captureReadiness_);
  deadTunnelWatchdog_.Start(&*device_, pump_ ? pump_->Counters() : nullptr,
      [this](DeadTunnelReason reason) { FailsafeStop(reason); }, readiness,
      [this, readiness](CaptureTicket ticket) { ActivateCapture(readiness, ticket); });
}

void TunnelController::CancelCapture() {
  if (const auto readiness = std::atomic_load(&captureReadiness_)) readiness->Cancel();
}

void TunnelController::ActivateCapture(std::shared_ptr<CaptureReadiness> readiness,
                                       CaptureTicket ticket) {
  // Stop publishes cancellation before waiting for this mutex. Short timed
  // acquisitions let a terminal callback waiting behind another control request
  // leave inside the watchdog's join budget, without ever joining itself.
  std::unique_lock<std::timed_mutex> lock(mutex_, std::defer_lock);
  while (!readiness->Cancelled()) {
    if (lock.try_lock_for(std::chrono::milliseconds(10))) break;
  }
  if (!lock.owns_lock() || readiness->Cancelled() ||
      readiness != std::atomic_load(&captureReadiness_) ||
      state_ != proto::TunnelState::Preparing || !pump_ || netConfig_ == nullptr) return;
  // The capture went in at Connect (StartLocked). The first proven provider
  // only moves the report from Preparing to Up, so the app's Connected means a
  // provider was proven, and changes nothing on this machine.
  try {
    if (!readiness->Commit(ticket)) {
      LogInfo("tunnel: stage=provider-proof outcome=superseded capture=active");
      WatchForCaptureLocked();
    } else {
      upSinceMillis_ = NowMillis();
      SetStateLocked(proto::TunnelState::Up);
      LogInfo("tunnel: stage=provider-proof generation={} outcome=proven state=up "
              "routes=true dns={} firewall={}", ticket.generation, netConfig_->DnsApplied(),
              ToString(wfp_.State()));
      deadTunnelWatchdog_.Start(&*device_, pump_->Counters(),
          [this](DeadTunnelReason reason) { FailsafeStop(reason); }, readiness);
    }
  } catch (const std::exception&) {
    // The stage identifies the failure without copying SDK messages containing
    // network endpoints, credentials, or device identifiers into diagnostics.
    // The watch could not be restarted, and a captured session nothing watches
    // is torn down. The service began that by itself with the user connected,
    // so the floor holds, kill switch on or off (owner rule, 2026-12-16;
    // TeardownPolicy.h), until the user connects again or disconnects.
    error_ = "tunnel activation failed at the watchdog";
    LogError("tunnel: stage=provider-proof outcome=failed component=watchdog");
    StopLocked(/*finalDisarm=*/false, /*disconnect=*/false, /*selfInitiated=*/true);
    SetStateLocked(proto::TunnelState::Error);
  }
  lock.unlock();
  NotifyStateChanged();
}

void TunnelController::Stop() { StopWith(/*disconnect=*/false); }

void TunnelController::Disconnect() { StopWith(/*disconnect=*/true); }

void TunnelController::Hold() { StopWith(/*disconnect=*/false, /*selfInitiated=*/true); }

void TunnelController::StopWith(bool disconnect, bool selfInitiated) {
  stopGeneration_.fetch_add(1);
  CancelCapture();
  // Whoever called the public Stop() is a person or their agent: the app's
  // Disconnect, the SCM, the console handler, Logout. None of them is the
  // failsafe, which has its own entry point — so the app can tell "you turned
  // it off" from "it turned itself off", which is the only framing that makes
  // an automatic teardown acceptable rather than alarming. Hold() is the app's
  // own teardown while the user is connected: a restart, not the user.
  lastStopReason_.store(selfInitiated ? kStopReasonRestart : kStopReasonUser);
  // TIMED, not blocking. The class's own connecting-watchdog note (see the
  // header) already establishes that a connect attempt wedged inside the SDK
  // holds mutex_ for as long as the process lives. Stop() used to take that lock
  // unconditionally, which meant the one operation the operator cannot be denied
  // — turning the VPN off — was gated behind the one hang the design already
  // admits it cannot prevent. It would not have logged, and it would not have
  // reverted a single route.
  std::unique_lock<std::timed_mutex> lock(mutex_, std::defer_lock);
  if (lock.try_lock_for(kStopLockBudget)) {
    // The user's stop lifts the policy; the app's own (Hold) keeps the floor
    // for its reconnect, kill switch on or off (TeardownPolicy.h).
    StopLocked(/*finalDisarm=*/!selfInitiated, disconnect, selfInitiated);
    return;
  }

  LogError("tunnel: could not take the session lock within {}ms — another "
           "operation (almost certainly a connect attempt) is wedged inside the "
           "sdk and is never going to give it back. Reverting this machine's "
           "ROUTES WITHOUT THE LOCK and abandoning the orderly teardown: the "
           "operator asked for the tunnel off, and a stop that waits forever for "
           "a lock is a machine with no network and no explanation.",
           kStopLockBudget.count());
  // CrashRevert is the right tool and the ONLY one available here. It takes no
  // lock of this class, allocates nothing, and issues route ioctls only — see
  // NetworkConfig.h for why it deliberately skips the DNS clear (an RPC to
  // dnscache that can block, which is exactly what must not happen on a path
  // taken because something else already blocked).
  //
  // What is NOT done here, and why it is still safe: the tun's DNS settings are
  // left in place. They die with the process — wintun never calls
  // SwDeviceSetLifetime, so process exit is a PnP surprise removal that takes
  // the adapter and every route pointed at it — and NoteTeardownAbandoned()
  // below makes that process exit happen by TerminateProcess rather than by
  // hoping.
  NetworkConfig::CrashRevert();
  SetActiveMarker(false);
  if (selfInitiated) {
    HoldFloorOnEscape("hold");
  } else {
    DropFirewallOnEscape("stop");
  }
  // Route cleanup was requested, but no Stopped transition is
  // coming — mutex_ is wedged, so nothing will publish a composed status ever
  // again on this process. Patch what actually changed, or every later
  // get_state reports a machine that is still captured.
  RepublishMachineFactsLockFree(/*routesReverted=*/true);
  // THE EXIT LATCH ONLY, and deliberately not a start refusal. Nothing was
  // handed to a worker here — the session objects are still owned by this
  // controller, behind a mutex_ that a wedged operation is holding. A later
  // start can only run if that lock came back, i.e. if the wedge is over, and
  // its first act is StopLocked, which tears the session down through the
  // bounded path and registers a real device-holding gate if THAT is abandoned.
  // What survives from here is only "this process may no longer unwind", which
  // is true and permanent because a thread is still somewhere inside the SDK.
  NoteTeardownAbandoned();
}

// The lock-free floor for a teardown the service or app began by itself (the
// failsafe's escape, Hold()'s): the routes are reverted by the caller, and the
// policy narrows to Armed rather than lifting, kill switch on or off, so the
// user's traffic stays blocked until the session reconnects (owner rule,
// 2026-12-16; TeardownPolicy.h). Armed is rebuilt from BaseWfpConfig alone, as
// the connecting watchdog rebuilds it, so it reads no session state, and
// WfpPolicy serialises it against a wedged connect's own Apply. If even this
// cannot be installed (an unelevated console) the machine fails open, and the
// published wfp_state says so.
void TunnelController::HoldFloorOnEscape(const char* who) {
  LogWarn("tunnel: [{}] holding the floor WITHOUT THE LOCK: the policy narrows to "
          "ARMED, kill switch on or off, so this machine's traffic stays blocked "
          "until the session reconnects or the user disconnects. "
          "route_cleanup=requested os_state=unverified.",
          who);
  if (wfp_.Apply(WfpState::Armed, BaseWfpConfig())) SetHeldForReconnect(true);
}

// The lock-free half of "give this machine back", shared by Stop()'s timeout
// path for the user's own stop.
//
// CrashRevert deliberately has no WFP path (NetworkConfig.h) — it issues route
// ioctls only, because it is also the console handler's floor and must not call
// anything that can block. But the routes are only half the block: with the
// policy still Connected, every non-tun path stays blocked and the machine has
// no internet even though nothing is routed to the tun any more. Waiting for
// process death to drop the filters is good enough for a crash and NOT good
// enough for an operation whose entire purpose is to give the internet back.
//
// Legal from here, and already proven in this file: WfpPolicy is internally
// synchronised precisely so an off-thread caller can narrow while a connect is
// wedged, which is exactly what the connecting watchdog does.
//
// Gated on the kill switch, and that gate is the whole product decision. With
// it ON the user asked to stay blocked when the tunnel is not up, and a
// timeout is not permission to change that answer for them.
void TunnelController::DropFirewallOnEscape(const char* who) {
  // The user stopped the session: nothing is held for a reconnect.
  SetHeldForReconnect(false);
  if (KillSwitchInForce()) {
    LogWarn("tunnel: [{}] the KILL SWITCH IS ON, so the firewall policy is "
            "deliberately LEFT IN FORCE on this lock-free path: this machine "
            "stays blocked, which is what the setting promises (lockdown), and "
            "the persistent floor keeps it so if this process dies. Turn the "
            "kill switch off, or connect, to lift it.",
            who);
    return;
  }
  // With the switch off nothing of ours may outlive this process either.
  if (wfp_.PersistentFloorInstalled()) wfp_.RemovePersistentFloor();
  if (wfp_.State() == WfpState::Off) return;
  LogWarn("tunnel: [{}] dropping the leak-prevention firewall WITHOUT THE LOCK. "
          "route_cleanup=requested os_state=unverified. With the kill switch "
          "off, firewall removal is the documented fail-open action; this does "
          "not verify physical-network connectivity.",
          who);
  wfp_.Revert();
}

// --- the dead-tunnel failsafe ----------------------------------------------
//
// See the contract in the header. This runs on TunnelWatchdog's evaluator
// thread, which has already logged WHY; what is added here is what is being
// done about it and what the machine is left in.
void TunnelController::FailsafeStop(DeadTunnelReason reason) {
  // ONLY A VERDICT WHOSE ACTION IS A TEARDOWN (owner rule, 2026-12-16). The
  // evaluator holds and reconnects for NoExit and NoInbound and never calls
  // here for them; this guard keeps a future caller from turning a connected
  // session off for carrying nothing, which would send its traffic to the
  // ordinary route (kill switch off) or block it (on) while the user is still
  // connected. The capture stays.
  if (DeadTunnelActionFor(reason) != DeadTunnelAction::Stop) {
    LogError("tunnel: refusing a failsafe teardown for {}: a connected session "
             "holds its traffic until a provider answers or the user "
             "disconnects; the capture stays",
             StopReasonOf(reason));
    return;
  }
  stopGeneration_.fetch_add(1);
  CancelCapture();
  // Recorded BEFORE the teardown, so every status pushed during it — including
  // the Stopping transition — already carries the reason. An app that learns
  // "stopped" first and "why" second renders the alarming half alone.
  lastStopReason_.store(StopReasonOf(reason));

  std::unique_lock<std::timed_mutex> lock(mutex_, std::defer_lock);
  if (lock.try_lock_for(kStopLockBudget)) {
    // Request machine cleanup before bounded SDK teardown through the same
    // ordinary path. Its ownership flags do not independently verify OS state.
    // A teardown the service began by itself while the user is connected: the
    // floor holds, kill switch on or off (owner rule, 2026-12-16;
    // TeardownPolicy.h), and the app reconnects (held_for_reconnect).
    StopLocked(/*finalDisarm=*/false, /*disconnect=*/false, /*selfInitiated=*/true);
    lock.unlock();
    LogWarn("tunnel: the failsafe teardown cleanup=attempted facts=ownership "
            "os_state=unverified. The floor was requested (Armed), kill switch on "
            "or off, so this machine's traffic stays blocked until the app "
            "reconnects the session or the user disconnects. This service does "
            "not restart the session itself.");
    NotifyStateChanged();
    return;
  }

  // THE LOCK-FREE ESCAPE. A connect attempt wedged inside the SDK holds mutex_
  // for the life of the process, and "this tunnel is blocking the machine" is
  // the one verdict that cannot be made conditional on acquiring it.
  LogError("tunnel: the failsafe could not take the session lock within {}ms — "
           "something (almost certainly a connect attempt) is wedged inside the "
           "sdk and will never give it back. Reverting this machine's ROUTES "
           "WITHOUT THE LOCK and abandoning the orderly teardown.",
           kStopLockBudget.count());
  deadTunnelWatchdog_.Cancel();  // non-blocking: there is no teardown to hang this off
  NetworkConfig::CrashRevert();
  SetActiveMarker(false);
  HoldFloorOnEscape("failsafe");
  // Same reason as Stop()'s escape: no composed status will ever be published
  // again on this process, and the app decides whether to offer a disconnect
  // from routes_installed and wfp_state. The push below would otherwise carry
  // stale ownership flags after this function's best-effort cleanup requests.
  RepublishMachineFactsLockFree(/*routesReverted=*/true);
  // Exit latch only, for the reason spelled out on the identical call in Stop():
  // no worker was ever handed this session, so there is no device for a later
  // start to collide with that StopLocked will not deal with itself.
  NoteTeardownAbandoned();
  NotifyStateChanged();
}

void TunnelController::SetOnStateChanged(std::function<void()> handler) {
  std::scoped_lock lock(stateChangedMutex_);
  onStateChanged_ = std::move(handler);
}

void TunnelController::NotifyStateChanged() {
  std::function<void()> handler;
  {
    std::scoped_lock lock(stateChangedMutex_);
    handler = onStateChanged_;
  }
  // Outside both locks by construction: the handler writes to the control pipe,
  // which can block on a client that is not reading. (Status() itself no longer
  // takes mutex_ — it serves the snapshot published at the last write — so this
  // is now about the pipe alone, which is reason enough.)
  if (handler) handler();
}

void TunnelController::StopLocked(bool finalDisarm, bool disconnect, bool selfInitiated) {
  CancelCapture();
  const proto::TunnelState priorState = state_;
  const bool wasRunning = priorState != proto::TunnelState::Stopped;
  // A configuration owner can hold partial Apply state. Its presence requests
  // cleanup; it does not prove which OS changes succeeded.
  const bool hadRoutes = netConfig_ != nullptr;
  if (proto::IsSessionLive(state_) || state_ == proto::TunnelState::Starting)
    SetStateLocked(proto::TunnelState::Stopping);
  if (wasRunning) LogInfo("tunnel: stopping (was {})", proto::ToString(priorState));

  // BEFORE EITHER PHASE, AND BEFORE ANYTHING TOUCHES device_. The trace thread
  // holds a raw DeviceLocal* and calls into it every tick; phase 2 closes and
  // destroys that object. Stop() joins, so on the far side of this line no other
  // thread is inside the SDK on our behalf. It is a no-op when nothing was
  // started, which is the normal case.
  trace_.Stop();
  // Same contract, same reason, and BOUNDED — unlike the trace, the watchdog is
  // always on, so it may not become a new way for a stop to hang. Its Stop()
  // gives the SDK sampler its join budget (TunnelWatchdogSettings::
  // joinBudgetMillis) and abandons it after that (TunnelWatchdog.h spells out
  // why abandoning is safe). It also recognises
  // being called from its own evaluator thread — which it always is when the
  // failsafe is what got us here — and detaches instead of joining itself.
  deadTunnelWatchdog_.Stop();
  // Nothing the ending session's device still says about its routes is applied;
  // the last list stays held (TunnelNetworkRoutes.cpp).
  networkRoutesFeed_->End();

  // --- THE ORDER OF THE UNWIND, WHICH IS THE FIX ----------------------------
  //
  // Phase 1 requests route, DNS, resolver-cache, marker and firewall cleanup
  // before touching the SDK. Per-operation failures are logged; this path does
  // not re-read kernel state to certify that every request succeeded.
  //
  // PHASE 2 tears down the SDK and the native plumbing. Any of it can block
  // indefinitely — DeviceLocal::close() unwinding wedged transports is the
  // documented suspect, and a pump send stuck in the SDK is the proven one.
  //
  // These used to run in the opposite order, and that is precisely how a
  // machine ends up with thirty-one capture routes pointed at a dead tunnel for
  // eighty seconds while its owner presses Ctrl+C sixteen times. The old code
  // even carried a comment saying the routes were "the thing to give back
  // soonest" — and then sequenced them behind the packet pump, which is the
  // component most likely to be stuck when the tunnel is broken.
  //
  // Reverting first costs nothing in correctness. For the short window before
  // phase 2 finishes, the pump may still move a packet across a tun that no
  // route points at: the host stack has nothing to send it and drops what
  // arrives. The exposure is identical to the moment after Revert() in the old
  // order — it is simply reached sooner, which is the entire point.
  RevertMachineStateLocked(finalDisarm, hadRoutes, selfInitiated);

  // The provider-only device, in every teardown, and so at the head of every
  // bring-up: StartLocked opens with StopLocked, so a Connect retires the
  // provider before the new session's DeviceLocal — the same persisted
  // identity — the adapter or a single route exists, and the two devices never
  // run together. (A Connect that keeps it took it out of its slot first:
  // TakeProviderDeviceLocked.) It is phase 2 work (closing a device can block
  // on the SDK), so it comes after the machine is given back, and it is a no-op
  // whenever a tunnel session was running, because the two never coexist.
  RetireProviderDeviceLocked();
  // The standalone device a log upload ran on, for the same reason. Its upload
  // goes on: the POST runs on the network space's API, not on the device.
  RetireLogUploadDeviceLocked();

  // ONE DEVICE ACROSS CONNECT AND DISCONNECT. The user's disconnect keeps the
  // session's device providing, as the provider-only device, when one could
  // start in its place now (provide::KeepsSessionDevice: the same rule
  // StartProvider applies). Asked after the machine is given back, so the
  // firewall fact is the one a provider-only start would read.
  bool keepDevice = false;
  if (disconnect && device_) {
    provide::SessionStopFacts facts;
    facts.sessionDevice = true;
    facts.disconnect = true;
    try {
      facts.mode = provide::ControlModeFrom(device_->getProvideControlMode());
    } catch (const std::exception&) {
      facts.mode = provide::ControlMode::Unknown;
    }
    facts.firewallInForce = wfp_.State() != WfpState::Off;
    facts.deviceStillHeld = SweepAbandonedTeardowns().outstanding > 0;
    facts.restartPending = SelfRestartPending();
    keepDevice = provide::KeepsSessionDevice(facts);
    LogInfo("provide: the disconnect {} the session's device (mode={} firewall_in_force={} "
            "device_still_held={} restart_pending={})",
            keepDevice ? "keeps" : "closes", provide::ToString(facts.mode),
            facts.firewallInForce, facts.deviceStillHeld, facts.restartPending);
  }

  KeptSessionDevice kept;
  const bool tornDown = TearDownSessionLocked(keepDevice, &kept);

  rpcHostPort_.clear();
  activeInstanceId_.clear();
  rpcSessionId_.clear();
  upSinceMillis_ = 0;
  SetStateLocked(proto::TunnelState::Stopped);
  if (kept.device) ResumeProvidingLocked(std::move(kept));
  sessionIdentity_ = proto::StartProvider{};
  // Distinguish attempted cleanup from the absence of a configuration owner.
  // Neither result is an independent check of the machine's network state.
  if (wasRunning)
    LogInfo("tunnel: stopped, route_dns_cleanup={} routes=false dns=false "
            "facts=ownership os_state=unverified{}",
            hadRoutes ? "attempted" : "not-owned",
            tornDown ? "" : " (SDK TEARDOWN ABANDONED — see above)");
}

void TunnelController::RevertMachineStateLocked(bool finalDisarm, bool hadRoutes,
                                                bool selfInitiated) {
  if (netConfig_) { netConfig_->Revert(); netConfig_.reset(); }
  appliedResolvers_.clear();
  tunAddressV4_.clear();
  appliedResolversV6_.clear();
  // Publish released ownership before bounded SDK teardown, which may be
  // abandoned. These flags do not certify route/DNS removal from the OS.
  PublishStatusLocked();
  // --- THE OTHER EDGE: Connected -> Armed/Off --------------------------------
  //
  // The mirror of the flush at the Connected edge, and it is not symmetry for
  // its own sake. Every answer in the machine-wide cache right now was resolved
  // THROUGH THE TUNNEL, by the exit's resolvers. Left there, those answers are
  // served to every process on this box after the tunnel is gone: a
  // geo-steered or split-horizon record now points the user's traffic somewhere
  // it was only ever meant to go from the exit, and an address that is only
  // reachable through the tunnel simply fails in a way that looks like a
  // network fault.
  //
  // Gate on configuration ownership, including partial Apply. An rpc-only
  // session has no configuration owner and must not flush the machine's cache.
  if (hadRoutes) NetworkConfig::FlushResolverCache();
  // Route cleanup was requested; clear the marker before the remaining unwind.
  SetActiveMarker(false);

  // --- the firewall policy, and what the kill switch actually decides -------
  //
  // Route cleanup was requested. Choose the intended post-cleanup policy;
  // the request does not prove either route removal or packet enforcement.
  //
  //   * finalDisarm (user disconnect, quit, service shutdown): LOCKDOWN with the
  //     kill switch on — the policy holds Armed until the user connects or
  //     turns the switch off, and the persistent floor keeps it across the
  //     service stopping; Off with it off. The app says why ("Blocked — kill
  //     switch on") and offers both ways out.
  //   * otherwise (reconnect, failed start): with the kill switch ON the policy
  //     narrows from Connected back to Armed and STAYS THERE across the gap —
  //     or, if there was no policy in force to narrow, is INSTALLED as Armed
  //     here for the first time (see that branch; it is why "kill switch on,
  //     policy off" stopped being an unprotected drop nothing ever retried).
  //     That gap — routes gone, next session not yet up — is the case a kill
  //     switch exists for, and it is the case setRouteLocal structurally cannot
  //     cover because there is no tun for it to drop packets from.
  //
  // LOCKDOWN IS IMPLEMENTED NOW (owner decision 2026-12-16, third round: "Disconnect
  // or quit with the kill switch ON blocks traffic until the user connects again
  // or turns the switch off", matching connect/CODESTYLE.md, Android and Apple).
  // This replaces the decision recorded here before, that a DELIBERATE
  // disconnect lifts the policy whatever the switch says because "a kill switch
  // (block on an unexpected drop) and lockdown (block whenever not connected)"
  // are different products.
  //
  // AND WHO ENDED IT (owner rule, 2026-12-16; TeardownPolicy.h): a teardown
  // the service or app began by itself while the user was connected keeps the
  // floor, kill switch on or off, until the session reconnects. The table is
  // FloorAfterTeardown; each branch below is one of its answers.
  const TeardownKind kind = finalDisarm     ? TeardownKind::Disconnect
                            : selfInitiated ? TeardownKind::SelfInitiated
                                            : TeardownKind::FailedStart;
  const bool policyInForce = wfp_.State() != WfpState::Off;
  const TeardownFloor floor =
      FloorAfterTeardown(kind, KillSwitchInForce(), policyInForce, hadRoutes);
  SetHeldForReconnect(HeldForReconnect(kind, floor));
  // The balance gate's hold: the start that opens with this teardown takes it
  // over as it is (StartLocked); every other teardown ends it, and its own rule
  // below decides (the user's Disconnect follows the kill switch).
  const bool startGateHandover = startGateHandover_ && kind == TeardownKind::FailedStart &&
                                 !hadRoutes && startGateHold_;
  if (!startGateHandover && startGateHold_ && !startGateHandover_) {
    startGateHold_ = false;
    SetStartGateDeadline(-1);
  }
  if (startGateHandover) {
    LogInfo("tunnel: the start the balance gate admitted takes over its hold: the "
            "firewall stays {} into the start",
            ToString(wfp_.State()));
  } else if (floor == TeardownFloor::Lift && kind == TeardownKind::Disconnect) {
    if (policyInForce)
      LogInfo("tunnel: lifting the leak-prevention firewall (session ended, kill "
              "switch off)");
    ApplyWfpLocked(WfpState::Off);
  } else if (floor == TeardownFloor::Arm && kind == TeardownKind::Disconnect) {
    // LOCKDOWN: the user's own stop with the kill switch on.
    LogWarn("tunnel: the session ended with the KILL SWITCH ON — lockdown: the "
            "firewall holds ARMED, so nothing leaves this machine except our own "
            "service, our own app, loopback, the LAN, DHCP and NDP until the user "
            "connects or turns the kill switch off. The persistent floor keeps "
            "it so if urnetworkd stops.");
    ApplyWfpLocked(WfpState::Armed);
  } else if (floor == TeardownFloor::Arm && kind == TeardownKind::SelfInitiated) {
    // THE HOLD. The service or app began this teardown by itself while the
    // user was connected: a wedged sdk, a restart over a live session, the
    // app's own teardown for a new credential or a refused control link. The
    // user's traffic stays blocked until the session reconnects or the user
    // disconnects, kill switch on or off.
    LogWarn("tunnel: a teardown this service or the app began by itself while the "
            "user is connected: HOLDING the floor (armed), kill switch {} — "
            "nothing leaves this machine except our own service, our own app, "
            "loopback, the LAN, DHCP and NDP until the session reconnects or the "
            "user disconnects.",
            KillSwitchInForce() ? "on" : "off");
    ApplyWfpLocked(WfpState::Armed);
  } else if (floor == TeardownFloor::Arm && policyInForce) {
    // ALSO THE CLOSE OF THE CONNECTING WINDOW. This runs on the failed-start and
    // reconnect paths, so it is where an attempt that opened the machine-wide
    // DNS permit gives it back. Narrowing Connecting -> Armed only ever removes
    // the bootstrap host-DNS permit; everything shared by both policies,
    // the service's and the app's own permits included, remains.
    LogWarn("tunnel: the tunnel is down and the KILL SWITCH IS ON — holding the "
            "firewall in the armed state, so nothing leaves this machine except "
            "our own service, our own app (URnetwork.exe, its own API calls), "
            "loopback, the LAN, DHCP and NDP until the tunnel is back. NAME "
            "RESOLUTION IS PART OF 'nothing': armed carries no shared DNS "
            "permit, so no other process on this machine resolves until a "
            "connection attempt reopens the window. Turning the kill switch off "
            "lifts it; the persistent floor keeps it if urnetworkd stops.");
    ApplyWfpLocked(WfpState::Armed);
  } else if (floor == TeardownFloor::Arm) {
    // THE SECOND WAY INTO ARMED, and the one that was missing.
    //
    // The branch above requires a policy to ALREADY be installed, so "kill
    // switch on, policy off, tunnel dropping" fell through and the drop went
    // unprotected — with nothing that would ever retry, because the next start
    // would find the policy off too.
    //
    // That state is reachable and not exotic. Step 6/8's install is deliberately
    // NON-FATAL when the switch is off (a firewall hiccup should not mean no VPN
    // at all), so a session can be up and carrying traffic with the policy off;
    // the user then turns the kill switch on mid-session. SetKillSwitch retries
    // the install immediately for exactly that case, but the retry can fail too
    // — unelevated, it always does — and this is the backstop for when it did.
    //
    // STILL SOFT. hadRoutes is what keeps it soft: it arms only when THIS
    // teardown is giving a real tunnel's routes back, i.e. only on a drop,
    // failed start or reconnect of a session that was actually carrying the
    // machine's traffic. A deliberate Stop takes the Disconnect branch above
    // and lifts everything; a machine that has never connected installs nothing;
    // an rpc-only session has no routes and so arms nothing. This is not
    // lockdown, and it must not become it.
    LogWarn("tunnel: the tunnel is down, the KILL SWITCH IS ON, and no firewall "
            "policy was in force to narrow — the install failed earlier this "
            "session, or the switch was turned on after it did. Installing the "
            "ARMED policy now rather than handing the machine to the clear: this "
            "drop is the exact case the switch exists for. If this cannot be "
            "installed either (it needs LocalSystem or elevation) the machine "
            "fails OPEN and the app is told wfp_state=off.");
    ApplyWfpLocked(WfpState::Armed);
  } else if (floor == TeardownFloor::Lift) {
    LogInfo("tunnel: the tunnel is down and the kill switch is off — lifting "
            "the firewall; traffic falls back to the physical adapter in the "
            "clear, which is the documented fail-open default for a start that "
            "failed");
    ApplyWfpLocked(WfpState::Off);
  }
  if (hadRoutes)
    LogInfo("tunnel: machine cleanup requested routes=false dns=false "
            "facts=ownership os_state=unverified resolver_cache_flush=attempted "
            "firewall={}; continuing with bounded session teardown",
            ToString(wfp_.State()));
}

// --- phase 2: our own objects, on a budget ---------------------------------
//
// Phase 1 has requested machine cleanup. This phase transfers the remaining
// session owners to a bounded worker; empty controller owners do not prove the
// worker finished or the adapter disappeared from the OS.
bool TunnelController::TearDownSessionLocked(bool keepDevice, KeptSessionDevice* kept) {
  // Nothing to do — and, importantly, no thread to spawn — for the common case
  // of a Stop with no session (idempotent restart, a second Stop, ~TunnelController
  // after a clean stop).
  if (!pump_ && !egress_ && !device_ && !adapter_ && !wintun_ && !networkSpace_ &&
      !splitTunnel_.IsAvailable())
    return true;

  // Drop the egress change handler FIRST and on THIS thread. It is a lambda that
  // captures `this`; the monitor is about to be owned by a worker that may
  // outlive the call, and a change notification firing into a destroyed
  // controller is a use-after-free in a LocalSystem service. Clearing it here
  // means the monitor a worker inherits can only ever unregister itself.
  if (egress_) {
    egress_->SetOnChange(nullptr);
    egress_->SetOnNetworkEvent(nullptr);
    egress_->SetOnNetworkQualityEvent(nullptr);
    egress_->SetOnNetworkAvailable(nullptr);
    egress_->SetOnObserved(nullptr);
  }

  // Take splitMutex_ only to MOVE the client out, never across the close. The
  // existing hazard note still applies — the egress callback wants this lock and
  // egress_->Stop() waits for that callback — and moving rather than closing
  // under the lock makes it structurally impossible to get wrong: after this
  // scope the member is empty, so a late callback finds an unavailable driver
  // and no-ops.
  SplitTunnelClient split;
  {
    std::scoped_lock lock(splitMutex_);
    split = std::move(splitTunnel_);
  }

  // Hand EVERY per-session object to the worker by move. This is the ownership
  // contract from StopBudget.h, and it is the reason abandoning the worker is
  // safe rather than a crash waiting to happen: after these moves this object
  // holds no pointer to anything the worker touches, and the worker holds no
  // pointer to anything this object owns. Nothing to race, nothing to free
  // twice, nothing to free too early.
  //
  // Moved into locals and then RESET, rather than moved straight into the
  // capture list, because two of these are std::optional. Moving an engaged
  // optional leaves the SOURCE ENGAGED holding a moved-from value — so
  // `device_` would still test true afterwards, and StartLocked's `device_ =
  // ...` and every `if (device_)` in this file would be reasoning about a
  // handle that is really 0. The unique_ptrs null themselves; the resets are
  // written for all of them so the rule is uniform and nobody has to remember
  // which is which.
  auto pump = std::move(pump_);
  pump_.reset();
  auto egress = std::move(egress_);
  egress_.reset();
  // Its handlers are cleared above, so nothing writes these again for this
  // session; the next session's monitor sets them when it starts.
  liveEgressIndex4_.store(0);
  liveEgressIndex6_.store(0);

  // Clear the flow-owner lookup BEFORE the move below, for the same reason
  // egress_'s handlers are cleared above: the lambda StartLocked installed on
  // device_ at step 4/8 (FlowOwner.h) captures `this`, and the worker device
  // is about to be handed to may be ABANDONED rather than joined if
  // device->close() overruns kSdkTeardownBudget (StopBudget.h) — a real path,
  // not a hypothetical one, and exactly what the teardown-latch work exists
  // for. An abandoned worker's thread can outlive this TunnelController, and
  // a live DeviceLocal still holding a callback into a controller that may be
  // gone is a use-after-free waiting for the SDK to call it.
  //
  // setFlowOwnerLookup(nullptr) round-trips through an empty std::function,
  // which the generated wrapper turns into a null C callback + null user_data
  // (urnetwork_sdk.hpp: DeviceLocal::setFlowOwnerLookup) rather than a call
  // into a lambda pointing at us — the same nullptr-safe shape every other
  // optional SDK callback in this codebase relies on. So the device the
  // worker inherits, whether or not it is ever joined, can only ever answer
  // "no lookup installed"; it can never call back into this object again.
  if (device_) device_->setFlowOwnerLookup(nullptr);
  flowOwner_.Stop();
  if (flowOwnerInstalled_) LogFlowOwnerStats(flowOwner_.GetStats());
  flowOwnerInstalled_ = false;

  // By pointer: the object stays where the pump's reference to it points until
  // the worker has stopped the pump.
  auto device = std::move(device_);
  device_.reset();
  // Closed with the device, on the worker, as any call into the sdk; it reaches
  // only the feed, which has ended.
  auto networkRoutes = std::move(networkRoutesSub_);
  auto adapter = std::move(adapter_);
  adapter_.reset();
  auto wintun = std::move(wintun_);
  wintun_.reset();
  auto space = std::move(networkSpace_);  // spaceManager_ persists across sessions
  networkSpace_.reset();

  // ONE DEVICE ACROSS CONNECT AND DISCONNECT. A disconnect that keeps the
  // device still hands it to the worker, because taking the session off it
  // calls into the SDK and is bounded like any of it. The worker hands it back
  // through this slot when it is done; if this thread has walked away by then
  // (`abandoned`), the worker closes it instead, exactly as it would have, and
  // the device is held exactly as a closing one is until then.
  struct Handback {
    std::mutex mutex;
    bool abandoned = false;
    KeptSessionDevice kept;
  };
  const auto handback =
      keepDevice && device && kept != nullptr ? std::make_shared<Handback>() : nullptr;

  // The order INSIDE the lambda is the old reverse-dependency order, unchanged,
  // because the dependencies are unchanged:
  //   pump before adapter/device  — the outbound thread holds references to both
  //   split before egress         — a late change callback must not find a
  //                                 closed driver handle
  //   device before adapter       — the receive path can still target the ring
  //                                 (a kept device stays: once the pump has
  //                                 stopped, its receive gate is closed and a
  //                                 late callback finds no adapter)
  //   adapter before wintun       — ~WintunAdapter calls back into the loaded DLL
  const auto started = std::chrono::steady_clock::now();
  const bool finished = RunBounded(
      kSdkTeardownBudget,
      [pump = std::move(pump), split = std::move(split),
       egress = std::move(egress), networkRoutes = std::move(networkRoutes),
       device = std::move(device),
       adapter = std::move(adapter), wintun = std::move(wintun),
       space = std::move(space), flight = logUploadFlight_, handback]() mutable {
        if (pump) pump->Stop();
        pump.reset();
        split.Close();
        // After this returns no further change callbacks can run.
        if (egress) egress->Stop();
        egress.reset();
        networkRoutes = urnet::Sub{};
        if (handback) {
          // The device stays: take off it only what the session put on it. The
          // destination first, so the window it carried ends with the session
          // (an auto device leaves the public tier with it), then the rpc
          // listener, so nothing reaches the device until the next session's.
          // Its sockets stay bound: the binding stays in force until the
          // provider egress monitor takes it over (ResumeProvidingLocked).
          bool cleared = true;
          try {
            device->removeDestination();
            device->closeRpcServer();
          } catch (const std::exception&) {
            cleared = false;
            LogWarn("provide: the session could not be taken off the device; it is "
                    "closed instead");
          }
          std::unique_lock<std::mutex> lock(handback->mutex);
          if (cleared && !handback->abandoned) {
            handback->kept.device = std::move(device);
            handback->kept.space = std::move(space);
            lock.unlock();
            adapter.reset();
            wintun.reset();
            LogInfo("tunnel: sdk teardown complete (the device was kept)");
            return;
          }
        }
        // Reset the egress binding so a later non-tunnel run isn't pinned to a
        // stale nic.
        urnet::setEgressInterfaceIndex(0, 0);
        if (device) {
          LogInfo("tunnel: closing the device (this is the call that can block "
                  "on wedged transports)");
          device->close();
          // A log upload's call may still be on it: the flight then keeps it
          // until the call returns, and releases it.
          const uint64_t deviceHandle = device->handle();
          flight->KeepUntilReturned(deviceHandle,
                                    std::shared_ptr<urnet::DeviceLocal>(std::move(device)));
        }
        device.reset();
        adapter.reset();
        wintun.reset();
        space.reset();
        LogInfo("tunnel: sdk teardown complete");
      },
      // THE ONE ABANDONMENT IN THIS PROCESS THAT MAY REFUSE A LATER START. Every
      // per-session object was moved into the lambda above, so if this worker is
      // abandoned it — and only it — is what "the device is still held" means.
      // The gate RunBounded retains for it is what lets StartLocked ask again
      // later and get a different answer once it finishes.
      AbandonHazard::HoldsSessionDevice);

  // The kept device comes back when the worker is done with it. Until then it
  // is the worker's, and marking the handback abandoned makes it the worker's
  // to close, as if it had never been kept.
  if (handback) {
    std::scoped_lock lock(handback->mutex);
    if (handback->kept.device) {
      *kept = std::move(handback->kept);
    } else {
      handback->abandoned = true;
    }
  }

  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now() - started)
                      .count();
  if (finished) {
    if (ms > 500)
      LogWarn("tunnel: the sdk teardown took {}ms (budget {}ms)", ms,
              kSdkTeardownBudget.count());
    return true;
  }

  LogError(
      "tunnel: ======== SDK TEARDOWN ABANDONED after {}ms ======== it did not "
      "finish inside its {}ms budget, so it has been LEFT RUNNING on its own "
      "thread rather than waited on. This is the wedge case: a packet send or "
      "DeviceLocal::close() that the sdk will not complete because every "
      "transport is down. THIS MACHINE'S NETWORK IS ALREADY BACK — routes, dns "
      "and the firewall policy were reverted before this phase started, and "
      "nothing left running here can undo that. What is still held is ours "
      "alone: the device, the wintun adapter and the packet pump, on a thread "
      "that owns them outright. This process will now exit by TerminateProcess "
      "instead of unwinding, which takes the adapter with it (a pnp surprise "
      "removal) and the filter policy with the dynamic session. NOT NECESSARILY "
      "FATAL TO CONNECT: this worker is watched, not written off — if it "
      "finishes later, the next start re-reads its gate, says so, and proceeds. "
      "Only a start attempted while it is STILL running is refused.",
      ms, kSdkTeardownBudget.count());
  return false;
}

// --- crash/orderly-exit bookkeeping ---------------------------------------
//
// This marker does NOT restore anything. The restore path is the wintun adapter
// dying with the process (see NetworkConfig.h). The marker exists so the next
// start can SAY that the last one ended badly, instead of the owner having to
// infer it — and so the startup sweep has a reason to shout.

std::filesystem::path TunnelController::ActiveMarkerPath() {
  return StorageRoot(/*isService=*/true) / L"tunnel_active";
}

void TunnelController::SetActiveMarker(bool active) {
  std::error_code ec;
  if (active) {
    std::ofstream f(ActiveMarkerPath(), std::ios::trunc);
    if (f) f << ::GetCurrentProcessId() << "\n";
  } else {
    std::filesystem::remove(ActiveMarkerPath(), ec);
  }
}

bool TunnelController::TakeActiveMarker() {
  std::error_code ec;
  if (!std::filesystem::exists(ActiveMarkerPath(), ec)) return false;
  std::filesystem::remove(ActiveMarkerPath(), ec);
  return true;
}

bool TunnelController::PeekActiveMarker() {
  std::error_code ec;
  return std::filesystem::exists(ActiveMarkerPath(), ec);
}

void TunnelController::PushPhysicalAddressesLocked(const EgressInterfaces& egress) {
  uint8_t addr4[4] = {0};
  uint8_t addr6[16] = {0};
  bool has4 = egress.index4 != 0 &&
              NetworkConfig::InterfaceSourceAddress(egress.index4, AF_INET, addr4);
  bool has6 = egress.index6 != 0 &&
              NetworkConfig::InterfaceSourceAddress(egress.index6, AF_INET6, addr6);
  splitTunnel_.SetPhysicalAddresses(has4 ? egress.index4 : 0, has4 ? addr4 : nullptr,
                                    has6 ? egress.index6 : 0, has6 ? addr6 : nullptr);
}

// The egress interface moved (Wi-Fi -> ethernet, DHCP renew, resume). The SDK
// followed it in EgressMonitor::Refresh; the driver has to follow it here, or
// every excluded app keeps being rebound to the source address of the adapter
// we just left — which stops working the moment that address is reclaimed.
void TunnelController::OnEgressChanged(EgressInterfaces egress) {
  // The binding Status() serves, live: the mirror holds the one composed at the
  // last publish, and nothing publishes when the egress moves (this thread may
  // not take mutex_), so get_state went on handing the app the interface it had
  // already left. The app pins its own sdk to what it is told
  // (SdkHost::ApplySdkEgressBind), so it stayed pinned to that interface.
  const int64_t index4 = static_cast<int64_t>(egress.index4);
  const int64_t index6 = static_cast<int64_t>(egress.index6);
  const int64_t before4 = liveEgressIndex4_.exchange(index4);
  const int64_t before6 = liveEgressIndex6_.exchange(index6);
  const bool moved = before4 != index4 || before6 != index6;
  // And told, when the interface moved while the app is following a binding at
  // all (Status() reports one only while routes are installed). Pushed from a
  // worker: this is a system thread EgressMonitor::Stop() waits for, and a push
  // writes to the control pipe, which blocks while the app is not reading.
  bool reported = false;
  {
    std::scoped_lock lock(statusMirrorMutex_);
    reported = statusMirror_.routes_installed;
  }
  if (moved && reported) egressPush_.Request();

  std::scoped_lock lock(splitMutex_);
  if (!splitTunnel_.IsAvailable()) return;
  LogInfo("split-tunnel: following the egress change, re-binding excluded apps "
          "to v4={} src={} v6={}",
          egress.index4, NetworkConfig::DescribeInterface(egress.index4),
          egress.index6);
  PushPhysicalAddressesLocked(egress);
}

void TunnelController::PushExcludedToDriver(const std::vector<std::string>& paths, bool allowlist) {
  std::scoped_lock lock(splitMutex_);
  if (!splitTunnel_.IsAvailable()) return;
  // The driver rebinds excluded sockets to the physical interface's source
  // address, so resolve the current physical interface + its preferred source.
  // Take it from the monitor rather than rediscovering: the monitor holds the
  // last known good interface across a momentary loss of the default route, and
  // the driver and the sdk must agree on which nic is "physical".
  // A zero LUID when there is no adapter — the rpc-only case, where there is no
  // tun to exclude. Unreachable today (the driver is only ever open in tunnel
  // mode, and IsAvailable() above returns first), but the deref was latent.
  const NET_LUID excludeLuid = adapter_ ? adapter_->Luid() : NET_LUID{};
  EgressInterfaces egress =
      egress_ ? egress_->Current() : NetworkConfig::DiscoverEgress(excludeLuid);
  PushPhysicalAddressesLocked(egress);
  splitTunnel_.SetMode(allowlist);
  splitTunnel_.SetExcludedPaths(paths);
  // Enable whenever there is a rule set. In allowlist mode an empty keep-set would
  // route nothing through the tunnel, so the service only sends allowlist mode with
  // a non-empty set (see SdkHost); either way !empty is the right enable signal.
  splitTunnel_.SetEnabled(!paths.empty());
}

bool TunnelController::SetKillSwitch(bool on) {
  std::scoped_lock lock(mutex_);
  if (killSwitch_.load() == on) return true;
  killSwitch_.store(on);
  // Kept across this process (PersistKillSwitch): the service starting again
  // reconciles the persistent floor by it (RestoreKillSwitchFloor).
  PersistKillSwitch(on);
  LogInfo("tunnel: kill switch {} (firewall policy currently {})",
          on ? "ON" : "off", ToString(wfp_.State()));
  if (systemStopped_.load()) {
    // An administrator stopped the service: the switch keeps its new value
    // and holds nothing until the user connects (SystemStop).
    LogInfo("tunnel: the kill switch is kept and applies from the user's next connect "
            "(an administrator stopped the service)");
    SyncPersistentFloorLocked();
    return true;
  }
  // LOCKDOWN (owner decision 2026-12-16, third round): the kill switch on means
  // blocked whenever the user is not connected, so this takes effect NOW, both
  // ways. Turning it OFF while armed-and-disconnected lifts the block at once;
  // turning it ON while disconnected arms at once; turning it ON over a live
  // tunnel with NO policy installed retries the install. Either way the
  // persistent floor follows the switch at the end (SyncPersistentFloorLocked):
  // on keeps the block across the service dying, off removes it. This replaces
  // the soft kill switch, under which turning it on while disconnected did not
  // arm ("the line between a kill switch and lockdown").
  //
  // Connecting counts as armed here. It is only reachable from this function on
  // a path that left the window open without a session (an rpc-only fence return
  // with a policy already installed), and in that case the user turning the
  // switch off must get the whole policy lifted, not a narrowing to Armed that
  // leaves them blocked after asking not to be.
  // A captured session is Up or Preparing (capture at Connect, owner rule
  // 2026-12-16): Preparing holds the machine's traffic in the tunnel as Up does.
  const bool captured =
      state_ == proto::TunnelState::Up || state_ == proto::TunnelState::Preparing;
  bool ok = true;
  if (!on && !captured && startGateHold_) {
    // The app's connect is waiting on its balance: Connect has been pressed,
    // so the hold stays, kill switch on or off. A refusal then gives back what
    // the switch now says (ReleaseOfRefusedStart): lifted.
    LogInfo("tunnel: kill switch turned off while a connect waits for its balance "
            "— the hold stays until that start or its refusal");
  } else if (!on && !captured && heldForReconnect_.load()) {
    // A floor a self-initiated teardown holds for the session's reconnect is
    // not the kill switch's to lift (owner rule, 2026-12-16): the user is still
    // connected, and their Disconnect lifts it. Only the persistent floor goes:
    // with the switch off, a dying service follows it to the ordinary route.
    LogInfo("tunnel: kill switch turned off while the floor is held for a reconnect "
            "— it stays: the user is connected until they disconnect");
  } else if (!on && !captured &&
             (wfp_.State() == WfpState::Armed ||
              wfp_.State() == WfpState::Connecting)) {
    LogInfo("tunnel: kill switch turned off while armed — lifting the firewall "
            "immediately rather than at the next transition");
    ApplyWfpLocked(WfpState::Off);
  } else if (on && !captured && !rpcOnlyClamp_.load() &&
             state_ != proto::TunnelState::RpcOnly && wfp_.State() == WfpState::Off) {
    // LOCKDOWN NOW: the user is disconnected and asked for nothing to leave
    // without the tunnel. Our own service and app (P20), loopback, the LAN,
    // DHCP and NDP stay open, so Connect and turning the switch off both work.
    // An rpc-only process installs nothing: its promise is to write nothing.
    LogWarn("tunnel: kill switch turned ON while disconnected — arming now (lockdown): "
            "nothing but our own service, our own app, loopback, the LAN, DHCP and "
            "NDP leaves this machine until the user connects or turns the switch off");
    ok = ApplyWfpLocked(WfpState::Armed);
    if (!ok)
      LogError("tunnel: the armed policy could not be installed ({}); the machine "
               "is NOT blocked, and the app is told wfp_state=off",
               wfp_.LastError());
  } else if (on && captured && wfp_.State() == WfpState::Off) {
    // Turning it ON over a LIVE tunnel that has NO policy installed. Step 6/8's
    // install is non-fatal when the switch is off, so a tunnel can be up and
    // carrying traffic with wfp_state=off. Retry the install NOW: Connected,
    // the policy that matches the machine. A failure does not tear the tunnel
    // down — the user asked for protection, not for a disconnection — but it
    // is reported: this returns false and the status carries wfp_state=off.
    LogWarn("tunnel: kill switch turned ON over a live tunnel with NO firewall "
            "policy installed (the step 6/8 install failed earlier this session, "
            "which is non-fatal while the switch is off). Retrying the install "
            "NOW: without it nothing is armed, and the next drop would fall "
            "straight to the clear with no branch able to arm it.");
    if (!ApplyWfpLocked(WfpState::Connected)) {
      LogError("tunnel: the leak-prevention firewall STILL could not be "
               "installed ({}). The tunnel is left up — the user asked for "
               "protection, not for a disconnect — but it is NOT protected: "
               "off-tunnel IPv6 and other adapters' resolvers are open, and "
               "reported to the app as wfp_state=off. It is retried at the next "
               "drop.",
               wfp_.LastError());
      ok = false;
    }
  }
  // The persistent floor follows the switch, whatever branch ran.
  SyncPersistentFloorLocked();
  return ok;
}

bool TunnelController::SetSplitTunnel(const proto::SetSplitTunnel& rules) {
  std::scoped_lock lock(mutex_);
  excludedPaths_ = rules.excluded_app_paths;
  allowlist_ = rules.allowlist_mode;
  // The pinned apps: the lookup answers for these only, and is installed only
  // while there is one (FlowOwner.h).
  pinnedApps_ = rules.pinned_app_paths;
  flowOwner_.SetPinnedApps(pinnedApps_);
  SyncFlowOwnerLookupLocked();
  // Only a real tunnel has a split-tunnel driver open; in every other state,
  // including rpc_only, the driver's set is applied on the next Start.
  if (state_ == proto::TunnelState::Up) PushExcludedToDriver(excludedPaths_, allowlist_);
  // The firewall's rules reach it in whatever state it holds, the kill
  // switch's Armed included, and the open connections they move are reset.
  const split::Rules before = FirewallSplitRules();
  split::Rules next;
  next.include_mode = rules.allowlist_mode;
  next.app_paths = rules.excluded_app_paths;
  next.bypass_routes = rules.bypass_routes;
  if (StoreSplitRules(next)) ApplySplitRulesLocked(before);
  return true;
}

split::Rules TunnelController::FirewallSplitRules() const {
  std::scoped_lock lock(splitRulesMutex_);
  return split::WithDescendants(splitRules_, splitDescendants_);
}

bool TunnelController::StoreSplitRules(const split::Rules& rules) {
  // The named apps' running children, read before the lock: the policy the
  // change applies lets them out (or holds them) with their parent at once,
  // not at the watch's next look.
  const std::vector<std::string> descendants =
      split::DescendantImages(rules, split::ReadProcessTree(rules), split::SystemRoot());
  {
    std::scoped_lock lock(splitRulesMutex_);
    if (splitRules_ == rules && splitDescendants_ == descendants) return false;
    const bool rulesChanged = !(splitRules_ == rules);
    splitRules_ = rules;
    splitDescendants_ = descendants;
    if (!rulesChanged) return true;
    if (!rules.app_paths.empty() && !splitWatchStop_ && !splitWatchThread_.joinable())
      splitWatchThread_ = StartGuardedThread("split-watch", [this] { RunSplitWatch(); });
  }
  // Kept across this process: the kill switch arms at service start with them
  // (LoadSplitRules), before the app has sent anything. Removed when empty, so
  // a machine with no rules keeps no file.
  const std::filesystem::path path = storageDir_ / L"split_rules.json";
  std::error_code ec;
  if (rules.app_paths.empty() && rules.bypass_routes.empty()) {
    std::filesystem::remove(path, ec);
  } else {
    const std::string text = split::RulesToJson(rules);
    WriteFileBytes(path, std::vector<uint8_t>(text.begin(), text.end()));
  }
  LogInfo("split: rules now {} app(s) in {} mode, {} host route(s), {} child image(s)",
          rules.app_paths.size(), rules.include_mode ? "include" : "exclude",
          rules.bypass_routes.size(), descendants.size());
  return true;
}

void TunnelController::LoadSplitRules() {
  const std::vector<uint8_t> bytes = ReadFileBytes(storageDir_ / L"split_rules.json");
  if (bytes.empty()) return;
  const std::optional<split::Rules> rules =
      split::RulesFromJson(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
  if (!rules) {
    LogWarn("split: split_rules.json could not be read; no split rules until the app sends them");
    return;
  }
  StoreSplitRules(*rules);
}

void TunnelController::ApplySplitRulesLocked(const split::Rules& before) {
  const split::Rules after = FirewallSplitRules();
  if (after == before) return;
  const WfpState state = wfp_.State();
  // Connecting is left to the attempt's next transition, which reads the new
  // rules: applying it again here would restart the attempt's DNS window.
  if ((state == WfpState::Armed || state == WfpState::Connected) && !ApplyWfpLocked(state)) {
    LogError("split: the {} policy could not be applied with the new rules ({}); the "
             "previous one stays in force",
             ToString(state), wfp_.LastError());
  }
  // The connections the change moves, reset so they reconnect on the new path
  // (SplitRules.h ConnectionsToReset): only where a path changed, a policy or
  // a tunnel being in force.
  if (state == WfpState::Off && state_ != proto::TunnelState::Up) return;
  bool driverRedirects = false;
  if (state_ == proto::TunnelState::Up) {
    std::scoped_lock driverLock(splitMutex_);
    driverRedirects = splitTunnel_.IsAvailable();
  }
  const std::vector<split::Connection> connections = split::ReadTcpConnectionsV4(tunAddressV4_);
  const std::vector<size_t> moved = split::ConnectionsToReset(
      before, after, connections, driverRedirects,
      {Narrow(ServiceImagePath()), Narrow(AppImagePath())});
  if (moved.empty()) return;
  const int reset = split::ResetConnections(connections, moved);
  LogInfo("split: reset {} of {} open connection(s) the new rules move, so they reconnect "
          "on their new path",
          reset, moved.size());
}

void TunnelController::SyncFlowOwnerLookupLocked() {
  const bool want = device_ != nullptr && flowOwner_.HasPinnedApps();
  if (want == flowOwnerInstalled_) return;
  if (want) {
    flowOwner_.Start();
    device_->setFlowOwnerLookup(
        [this](int64_t version, int64_t protocol, std::string sourceIp,
               int64_t sourcePort, std::string destIp, int64_t destPort) {
          return flowOwner_.Lookup(version, protocol, sourceIp, sourcePort,
                                   destIp, destPort);
        });
  } else {
    if (device_) device_->setFlowOwnerLookup(nullptr);
    flowOwner_.Stop();
    LogFlowOwnerStats(flowOwner_.GetStats());
  }
  flowOwnerInstalled_ = want;
  LogInfo("split: flow-owner lookup {} ({} pinned app(s))", want ? "installed" : "removed",
          pinnedApps_.size());
}

void TunnelController::RunSplitWatch() {
  std::unique_lock lock(splitRulesMutex_);
  while (!splitWatchStop_) {
    if (splitWatchWake_.wait_for(lock, split::kSplitWatchInterval,
                                 [this] { return splitWatchStop_; }))
      return;
    const split::Rules rules = splitRules_;
    const std::vector<std::string> known = splitDescendants_;
    lock.unlock();
    // Only while a policy can hold a path: with none, a child goes out as any
    // program does.
    std::vector<std::string> descendants;
    if (wfp_.State() != WfpState::Off)
      descendants = split::DescendantImages(rules, split::ReadProcessTree(rules), split::SystemRoot());
    if (descendants == known) {
      lock.lock();
      continue;
    }
    // Applied under the session lock, timed: a connect attempt holds it for as
    // long as it runs, and the next look tries again.
    std::unique_lock<std::timed_mutex> session(mutex_, std::defer_lock);
    if (!session.try_lock_for(std::chrono::milliseconds(500))) {
      lock.lock();
      continue;
    }
    split::Rules before;
    bool current = false;
    {
      std::scoped_lock rulesLock(splitRulesMutex_);
      current = splitRules_ == rules && splitDescendants_ == known && !splitWatchStop_;
      if (current) {
        before = split::WithDescendants(splitRules_, splitDescendants_);
        splitDescendants_ = descendants;
      }
    }
    if (current) {
      LogInfo("split: the named apps' children now run {} image(s) of their own", descendants.size());
      ApplySplitRulesLocked(before);
    }
    session.unlock();
    lock.lock();
  }
}

bool TunnelController::Logout(const std::string& networkSpaceJson) {
  stopGeneration_.fetch_add(1);
  CancelCapture();
  // Timed, as Stop() takes it: a connect attempt wedged inside the sdk holds
  // mutex_ for as long as the process lives, and a logout that waited behind it
  // held the control pipe with it, so every later request queued behind a lock
  // that never came back. The app sends stop_tunnel first, whose own escape
  // gives the machine back, and keeps this logout owed until it succeeds.
  std::unique_lock<std::timed_mutex> lock(mutex_, std::defer_lock);
  if (!lock.try_lock_for(kStopLockBudget)) {
    LogWarn("tunnel: logout could not take the session lock within {}ms; the device "
            "identity and the account's sdk state were not cleared",
            kStopLockBudget.count());
    return false;
  }
  // As deliberate as a disconnect, so it is reported as one. See Stop().
  lastStopReason_.store(kStopReasonUser);
  // The account's kill switch leaves with the account. With the switch on a
  // stop is lockdown now (TeardownPolicy.h), and a signed-out machine has no
  // Connect and no switch to turn off: blocked there, the user would be stuck
  // offline with no way back. So it is turned off first, kept off, and the
  // stop lifts the policy and the persistent floor.
  killSwitch_.store(false);
  PersistKillSwitch(false);
  // A system stop is the signed-out account's too: the next account starts
  // with none (owner decision 2026-12-18).
  systemStopped_.store(false);
  PersistSystemStop(false);
  // finalDisarm: signing out is as deliberate as disconnecting, and there is no
  // session left to protect. It retires the provider-only device too: a
  // signed-out machine provides nothing.
  StopLocked(/*finalDisarm=*/true);
  // Clear persisted device identity so the next login starts clean (mirrors the
  // macOS logout provider message clearing LocalState).
  std::error_code ec;
  std::filesystem::remove(storageDir_ / L"client_key_seed.bin", ec);
  std::filesystem::remove(storageDir_ / L"provide_cert.pem", ec);
  std::filesystem::remove(storageDir_ / L"provide_key.pem", ec);
  // The split rules are this device's and leave with the account, as the
  // app's own copy does (logout wipes settings): the next account starts with
  // none, and nothing it did not choose goes around its tunnel.
  pinnedApps_.clear();
  flowOwner_.SetPinnedApps({});
  excludedPaths_.clear();
  allowlist_ = false;
  StoreSplitRules(split::Rules{});
  // The network's own routes are the account's too: a kill switch that stays on
  // no longer holds them off the LAN.
  ApplyNetworkRoutesLocked({});
  // ...and what the sdk stored in the account's space: a DeviceLocal persists
  // its client credential and instance there when it starts, with its peer pins
  // and transport policy. Imported here rather than looked up, because a
  // service restarted since the account's last device has imported no space.
  bool cleared = true;
  if (!networkSpaceJson.empty()) {
    try {
      const urnet::NetworkSpace space = ImportNetworkSpaceLocked(networkSpaceJson);
      const urnet::AsyncLocalState asyncLocalState = space.getAsyncLocalState();
      const urnet::LocalState localState =
          asyncLocalState ? asyncLocalState.getLocalState() : urnet::LocalState{};
      if (!localState) throw std::runtime_error("the network space has no local state");
      localState.logout();
    } catch (const std::exception& e) {
      LogError("tunnel: logout could not clear the account's sdk state: {}", e.what());
      cleared = false;
    }
  }
  LogInfo("tunnel: logged out (cleared device identity{})",
          networkSpaceJson.empty() ? "; no network space named, so no sdk state"
                                   : (cleared ? " and the account's sdk state" : ""));
  return cleared;
}

// --- the provider-only device (start_provider) ------------------------------
//
// See the contract in the header and Common/ProvideLifecycle.h. This is steps 3
// and 4 of a bring-up and nothing after them: no wintun adapter (step 1), no
// egress binding (step 2 — with no tun there is nothing to loop into, so the
// device's sockets follow the route table like any other process's), no rpc
// listener (step 5), no firewall policy, no route, no DNS entry, no active
// marker, no packet pump, no split tunnel and no flow-owner lookup.

bool TunnelController::StartProvider(const proto::StartProvider& request,
                                     std::string& error) {
  // Timed, like Stop(): a connect attempt wedged inside the SDK holds mutex_ for
  // as long as the process lives, and a start_provider that waited behind it
  // would hold the control pipe with it. There is nothing to provide beside a
  // bring-up in any case — its own device will.
  std::unique_lock<std::timed_mutex> lock(mutex_, std::defer_lock);
  if (!lock.try_lock_for(kStopLockBudget)) {
    error = "a tunnel operation is in progress";
    LogWarn("provide: start_provider refused: the session lock was not free "
            "within {}ms",
            kStopLockBudget.count());
    return false;
  }
  const provide::ControlMode mode = provide::ControlModeFrom(request.provide_mode);
  provide::ServiceProviderState state;
  // Any trace of a tunnel session counts, not only the reported state: a
  // session's DeviceLocal runs under the same identity.
  state.tunnelSession = state_ == proto::TunnelState::Starting ||
                        proto::IsSessionLive(state_) ||
                        state_ == proto::TunnelState::Stopping || device_ != nullptr ||
                        adapter_ != nullptr || netConfig_ != nullptr || pump_ != nullptr ||
                        egress_ != nullptr;
  state.firewallInForce = wfp_.State() != WfpState::Off;
  const AbandonedTeardownSweep abandoned = SweepAbandonedTeardowns();
  if (abandoned.completed_late > 0)
    LogWarn("provide: {} previously ABANDONED sdk teardown(s) have since FINISHED "
            "and released the device they were holding",
            abandoned.completed_late);
  state.deviceStillHeld = abandoned.outstanding > 0;
  state.restartPending = SelfRestartPending();
  if (const provide::ProviderRefusal refusal = provide::ProviderStartRefusal(mode, state);
      refusal != provide::ProviderRefusal::None) {
    error = provide::RefusalReason(refusal);
    LogInfo("provide: start_provider refused (mode={}): {}", provide::ToString(mode),
            error);
    return false;
  }

  // The network country the app read: in place for a device that keeps running,
  // and in force before a new one is built.
  SetNetworkCountry(request.network_country_code, request.network_country_source);

  // The same device again — a relaunched app adopting the provider an earlier
  // run left, the reconcile after a disconnect that kept the session's device,
  // or a reconcile after a mode or policy change: keep the device and apply the
  // mode and the provider transport policy in place, as the build applies them.
  if (providerDevice_ && proto::SameProviderDevice(providerRequest_, request)) {
    const char* applying = "provider transport policy";
    try {
      if (!request.provider_transport_settings_json.empty() &&
          request.provider_transport_settings_json !=
              providerRequest_.provider_transport_settings_json) {
        providerDevice_->setProviderTransportSettings(
            nlohmann::json::parse(request.provider_transport_settings_json)
                .get<urnet::TransportSettings>());
      }
      applying = "provide mode";
      providerDevice_->setProvideControlMode(request.provide_mode);
    } catch (const std::exception&) {
      error = std::string("the ") + applying + " could not be applied";
      LogError("provide: applying the {} (mode {}) to the running provider-only device failed",
               applying, provide::ToString(mode));
      return false;
    }
    providerRequest_ = request;
    ReadProviderFactsLocked();
    PublishStatusLocked();
    LogInfo("provide: the provider-only device keeps running (mode={} tier={})",
            provide::ToString(mode), providerTier_);
    return true;
  }

  // Which fields made this another device, by name: rebuilding the running one
  // closes every transport, peer and contract it holds.
  if (providerDevice_)
    LogInfo("provide: start_provider is for another device ({} differ); the running "
            "provider-only device is replaced",
            provide::DifferingIdentityFields(proto::IdentityOf(providerRequest_),
                                             proto::IdentityOf(request)));
  RetireProviderDeviceLocked();
  // A standalone log upload device runs under the same identity; its upload
  // goes on without it (StopLocked says why).
  RetireLogUploadDeviceLocked();
  const char* step = "egress";
  try {
    // R1 FROM THE FIRST SOCKET, as a session's step 2/8: this device becomes the
    // next session's (StartLocked), and a socket made unbound now would follow
    // that session's routes into the tun.
    StartProviderEgressLocked();
    step = "network space";
    providerSpace_ = ImportNetworkSpaceLocked(request.network_space_json);
    step = "device";
    providerDevice_ = std::make_unique<urnet::DeviceLocal>(
        NewDeviceLocked(*providerSpace_, request.by_jwt, request.device_description,
                        request.device_spec, request.app_version, request.instance_id,
                        "provide:"));
    // Its hotspot proxy, started where the device is made, as a session's is
    // (StartLocked step 4/8): a device has one for its life, and this one
    // becomes the next session's, whose rpc listener is how the app reaches
    // the proxy. While the device only provides it has no tunnel, so the proxy
    // refuses every request; it listens only once the owner turned it on.
    providerDevice_->startHotspotProxy();
    step = "provider transport policy";
    if (!request.provider_transport_settings_json.empty()) {
      providerDevice_->setProviderTransportSettings(
          nlohmann::json::parse(request.provider_transport_settings_json)
              .get<urnet::TransportSettings>());
    }
    step = "provide mode";
    providerDevice_->setProvideControlMode(request.provide_mode);
    providerRequest_ = request;
    ReadProviderFactsLocked();
    // What the app shows for it while disconnected, and the network changes it
    // is told about: both best effort, neither a reason to stop providing.
    OpenProviderStatsLocked();
    WatchProviderNetworkLocked();
    PublishStatusLocked();
    LogInfo("provide: PROVIDING WITHOUT A TUNNEL (mode={} tier={} network_key={} "
            "client_id={}). No wintun adapter, route, dns entry, firewall policy or "
            "device rpc listener exists for it: this machine's own traffic is routed "
            "exactly as it would be without URnetwork. Its own sockets are bound to "
            "the physical interface.",
            provide::ToString(mode), providerTier_, providerNetworkKey_,
            providerDevice_->getClientId());
    return true;
  } catch (const std::exception&) {
    // The stage names the failure, as ActivateCapture's does, without copying an
    // SDK message that can carry endpoints or identifiers into the reply.
    error = std::string("the provider could not be started at the ") + step + " step";
    LogError("provide: stage=provider-only outcome=failed component={}", step);
    RetireProviderDeviceLocked();
    return false;
  }
}

bool TunnelController::StopProvider() {
  // A wedged lock means a bring-up is holding it, and every bring-up opens by
  // retiring the provider-only device itself.
  std::unique_lock<std::timed_mutex> lock(mutex_, std::defer_lock);
  if (!lock.try_lock_for(kStopLockBudget)) {
    LogWarn("provide: stop_provider could not take the session lock within {}ms",
            kStopLockBudget.count());
    return false;
  }
  RetireProviderDeviceLocked();
  return true;
}

bool TunnelController::CheckClock() {
  std::unique_lock<std::timed_mutex> lock(mutex_, std::try_to_lock);
  if (!lock.owns_lock()) return false;
  for (const auto* slot : {&device_, &providerDevice_}) {
    if (!*slot) continue;
    try {
      (*slot)->checkClock();
    } catch (const std::exception&) {
      LogWarn("service: a device did not check its clock");
    }
  }
  return true;
}

bool TunnelController::SetProvideExtender(bool on, std::string& error) {
  // Timed, for StartProvider's reason: a wedged bring-up must not hold the
  // control pipe. The app then shows the setting as it stands.
  std::unique_lock<std::timed_mutex> lock(mutex_, std::defer_lock);
  if (!lock.try_lock_for(kStopLockBudget)) {
    error = "a tunnel operation is in progress";
    LogWarn("provide: set_provide_extender refused: the session lock was not free "
            "within {}ms",
            kStopLockBudget.count());
    return false;
  }
  const provide::ExtenderSettingTarget target = provide::ExtenderSettingTargetFor(
      providerDevice_ != nullptr, device_ != nullptr, spaceManager_ && lastSpaceKey_);
  try {
    switch (target) {
      case provide::ExtenderSettingTarget::ProviderDevice:
        // Persisted in its space and applied at once: the role starts or stops.
        providerDevice_->setProvideExtender(on);
        RefreshProviderExtenderLocked();
        break;
      case provide::ExtenderSettingTarget::SessionDevice:
        // The session's DeviceRemote hears it through its status listener.
        device_->setProvideExtender(on);
        break;
      case provide::ExtenderSettingTarget::NetworkSpace: {
        // The space spaceManager_ keeps for the last device's key: the next
        // import of that key reuses it, or replaces it with one that reads the
        // file this writes.
        urnet::NetworkSpace space = spaceManager_->getNetworkSpace(lastSpaceKey_);
        if (!space) {
          error = "the last device's network space is gone";
          LogWarn("provide: set_provide_extender refused: {}", error);
          return false;
        }
        space.getAsyncLocalState().getLocalState().setProvideExtender(on);
        break;
      }
      case provide::ExtenderSettingTarget::None:
        error = "no device has run in this service yet, so there is no network space to keep the "
                "setting in";
        LogWarn("provide: set_provide_extender refused: {}", error);
        return false;
    }
  } catch (const std::exception&) {
    // Named by its target, as StartProvider names its step, without copying an
    // SDK message into the reply.
    error = std::string("the provide extender setting could not be written to ") +
            provide::ToString(target);
    LogError("provide: stage=set-provide-extender outcome=failed target={}",
             provide::ToString(target));
    return false;
  }
  LogInfo("provide: provide extender {} ({})", on ? "on" : "off", provide::ToString(target));
  return true;
}

bool TunnelController::SetMeasurementsEnabled(bool on, std::string& error) {
  // Timed, as SetProvideExtender's: a wedged bring-up must not hold the control
  // pipe. The app then shows the setting as it stands.
  std::unique_lock<std::timed_mutex> lock(mutex_, std::defer_lock);
  if (!lock.try_lock_for(kStopLockBudget)) {
    error = "a tunnel operation is in progress";
    LogWarn("provide: set_measurements_enabled refused: the session lock was not free "
            "within {}ms",
            kStopLockBudget.count());
    return false;
  }
  // the provide extender setting's rule (Common/ProvideLifecycle.h): the same
  // space holds both, and the same devices read them
  const provide::ExtenderSettingTarget target = provide::ExtenderSettingTargetFor(
      providerDevice_ != nullptr, device_ != nullptr, spaceManager_ && lastSpaceKey_);
  try {
    switch (target) {
      case provide::ExtenderSettingTarget::ProviderDevice:
        // persisted in its space and applied at once: the measurement API starts
        // or stops, and the operator withdraws or restores the name
        providerDevice_->setMeasurementsEnabled(on);
        RefreshProviderMeasurementsLocked();
        break;
      case provide::ExtenderSettingTarget::SessionDevice:
        device_->setMeasurementsEnabled(on);
        break;
      case provide::ExtenderSettingTarget::NetworkSpace: {
        urnet::NetworkSpace space = spaceManager_->getNetworkSpace(lastSpaceKey_);
        if (!space) {
          error = "the last device's network space is gone";
          LogWarn("provide: set_measurements_enabled refused: {}", error);
          return false;
        }
        space.getAsyncLocalState().getLocalState().setMeasurementsEnabled(on);
        break;
      }
      case provide::ExtenderSettingTarget::None:
        error = "no device has run in this service yet, so there is no network space to keep the "
                "setting in";
        LogWarn("provide: set_measurements_enabled refused: {}", error);
        return false;
    }
  } catch (const std::exception&) {
    error = std::string("the measurements setting could not be written to ") +
            provide::ToString(target);
    LogError("provide: stage=set-measurements-enabled outcome=failed target={}",
             provide::ToString(target));
    return false;
  }
  LogInfo("provide: lag.dev measurements {} ({})", on ? "on" : "off", provide::ToString(target));
  return true;
}

bool TunnelController::SetProvideExtenderPortMapping(bool on, std::string& error) {
  // Timed, as SetProvideExtender's: a wedged bring-up must not hold the control
  // pipe. The app then shows the setting as it stands.
  std::unique_lock<std::timed_mutex> lock(mutex_, std::defer_lock);
  if (!lock.try_lock_for(kStopLockBudget)) {
    error = "a tunnel operation is in progress";
    LogWarn("provide: set_provide_extender_port_mapping refused: the session lock was not free "
            "within {}ms",
            kStopLockBudget.count());
    return false;
  }
  // the provide extender setting's rule (Common/ProvideLifecycle.h), as the
  // measurements setting's: the same space holds it, and the same devices read
  // it
  const provide::ExtenderSettingTarget target = provide::ExtenderSettingTargetFor(
      providerDevice_ != nullptr, device_ != nullptr, spaceManager_ && lastSpaceKey_);
  try {
    switch (target) {
      case provide::ExtenderSettingTarget::ProviderDevice:
        // persisted in its space and applied at once: a running role is
        // replaced by one that asks the router to forward its ports, or that
        // removes what the router forwards to this device
        providerDevice_->setProvideExtenderPortMapping(on);
        RefreshProviderPortMappingLocked();
        break;
      case provide::ExtenderSettingTarget::SessionDevice:
        device_->setProvideExtenderPortMapping(on);
        break;
      case provide::ExtenderSettingTarget::NetworkSpace: {
        // Between two devices: the space the last device ran in keeps it
        // (the sdk's LocalState), and the next device of either kind reads it
        // from there as its role starts, so the toggle is not dropped. Nothing
        // asks the router meanwhile.
        urnet::NetworkSpace space = spaceManager_->getNetworkSpace(lastSpaceKey_);
        if (!space) {
          error = "the last device's network space is gone";
          LogWarn("provide: set_provide_extender_port_mapping refused: {}", error);
          return false;
        }
        space.getAsyncLocalState().getLocalState().setProvideExtenderPortMapping(on);
        break;
      }
      case provide::ExtenderSettingTarget::None:
        error = "no device has run in this service yet, so there is no network space to keep the "
                "setting in";
        LogWarn("provide: set_provide_extender_port_mapping refused: {}", error);
        return false;
    }
  } catch (const std::exception&) {
    error = std::string("the router port mapping setting could not be written to ") +
            provide::ToString(target);
    LogError("provide: stage=set-provide-extender-port-mapping outcome=failed target={}",
             provide::ToString(target));
    return false;
  }
  LogInfo("provide: router port mapping {} ({})", on ? "on" : "off", provide::ToString(target));
  return true;
}

TunnelController::ExtenderResetResult TunnelController::ResetExtenders(
    const proto::ResetExtenders& request) {
  ExtenderResetResult result;
  const auto key = proto::SpaceKeyOf<urnet::NetworkSpaceKey>(request);
  urnet::NetworkSpace space;
  {
    // Timed, for StartProvider's reason: a wedged bring-up must not hold the
    // control pipe. Busy, so the app sends the reset again once the operation
    // holding the lock ends; the next import of the space carries it anyway.
    std::unique_lock<std::timed_mutex> lock(mutex_, std::defer_lock);
    if (!lock.try_lock_for(kStopLockBudget)) {
      result.busy = true;
      result.error = "a tunnel operation is in progress";
      LogWarn("tunnel: reset_extenders refused: the session lock was not free within {}ms",
              kStopLockBudget.count());
      return result;
    }
    // A handle of 0 is the sdk's nil: the manager holds no space under the key.
    try {
      if (spaceManager_) space = spaceManager_->getNetworkSpace(key);
    } catch (const std::exception&) {
      result.error = "the network space could not be read";
      LogError("tunnel: stage=reset-extenders outcome=failed step=lookup");
      return result;
    }
  }
  if (space) {
    // With the session lock released: the reset stops and joins the space's
    // extender network client and node before it starts their replacements.
    try {
      result.reset = space.applyExtenderReset(request.extender_reset_id);
    } catch (const std::exception&) {
      result.error = "the extender reset could not be applied";
      LogError("tunnel: stage=reset-extenders outcome=failed step=apply");
      return result;
    }
  }
  LogInfo("tunnel: extenders reset space={}/{} outcome={}", request.host_name,
          request.env_name,
          !space ? "not-held" : (result.reset ? "reset" : "already-applied"));
  result.ok = true;
  return result;
}

TunnelController::IngressDnsResult TunnelController::SetIngressDns(
    const proto::SetIngressDns& request) {
  IngressDnsResult result;
  const auto key = proto::SpaceKeyOf<urnet::NetworkSpaceKey>(request);
  urnet::NetworkSpace space;
  {
    // Timed, for StartProvider's reason: a wedged bring-up must not hold the
    // control pipe. Busy, so the app sends the values again once the operation
    // holding the lock ends; the next import of the space carries them anyway.
    std::unique_lock<std::timed_mutex> lock(mutex_, std::defer_lock);
    if (!lock.try_lock_for(kStopLockBudget)) {
      result.busy = true;
      result.error = "a tunnel operation is in progress";
      LogWarn("tunnel: set_ingress_dns refused: the session lock was not free within {}ms",
              kStopLockBudget.count());
      return result;
    }
    // A handle of 0 is the sdk's nil: the manager holds no space under the key.
    try {
      if (spaceManager_) space = spaceManager_->getNetworkSpace(key);
    } catch (const std::exception&) {
      result.error = "the network space could not be read";
      LogError("tunnel: stage=ingress-dns outcome=failed step=lookup");
      return result;
    }
  }
  if (space) {
    // With the session lock released: each setter swaps the space's DoH cache
    // in place, which joins the lookups in flight on the one it replaces. The
    // setters are the app's own (SdkHost::SetIngressCountryCode,
    // SetControlDohUrls), so the space normalizes and validates as it did
    // there, and a value it already holds changes nothing.
    try {
      (void)space.setIngressCountryCode(request.ingress_country_code);
      const std::string errorId =
          space.setControlDohUrls(urnet::StringList(request.control_doh_urls));
      if (!errorId.empty()) {
        result.error = "the bootstrap DNS-over-HTTPS servers were refused: " + errorId;
        LogError("tunnel: stage=ingress-dns outcome=failed step=doh-servers error_id={}",
                 errorId);
        return result;
      }
    } catch (const std::exception&) {
      result.error = "the ingress dns could not be applied";
      LogError("tunnel: stage=ingress-dns outcome=failed step=apply");
      return result;
    }
    result.held = true;
  }
  LogInfo("tunnel: ingress dns space={}/{} outcome={}", request.host_name, request.env_name,
          space ? "applied" : "not-held");
  result.ok = true;
  return result;
}

void TunnelController::RetireProviderDeviceLocked() {
  if (!providerDevice_ && !providerSpace_) return;
  // The statistics first, under their own lock, so a get_provider_stats served
  // from here on says that nothing runs.
  std::optional<urnet::ContractViewController> statsVc;
  urnet::Sub peersSub;
  urnet::Sub extenderSub;
  {
    std::scoped_lock lock(providerStatsMutex_);
    statsVc = std::move(providerStatsVc_);
    providerStatsVc_.reset();
    peersSub = std::move(providerPeersSub_);
    extenderSub = std::move(providerExtenderSub_);
    providerPeers_.reset();
    providerClientId_.clear();
    providerExtender_.reset();
    providerExtenderSetting_ = false;
    providerMeasurementsSetting_ = true;
    providerPortMappingSetting_ = false;
  }
  // The network watch's handlers are dropped on this thread, as
  // TearDownSessionLocked drops the session monitor's, so the monitor the
  // worker inherits can only unregister itself.
  if (providerEgress_) {
    providerEgress_->SetOnNetworkEvent(nullptr);
    providerEgress_->SetOnNetworkQualityEvent(nullptr);
  }
  // Moved into locals and then reset, for the reason TearDownSessionLocked
  // spells out: a moved-from engaged optional still tests true.
  auto egress = std::move(providerEgress_);
  providerEgress_.reset();
  auto network = std::move(providerNetwork_);
  providerNetwork_.reset();
  auto device = std::move(providerDevice_);
  providerDevice_.reset();
  auto space = std::move(providerSpace_);
  providerSpace_.reset();
  const provide::ControlMode mode = provide::ControlModeFrom(providerRequest_.provide_mode);
  providerRequest_ = proto::StartProvider{};
  providerTier_ = 0;
  providerNetworkKey_ = false;
  // Published before the bounded close, as RevertMachineStateLocked publishes
  // released ownership: the app must not keep showing a provider that is going.
  PublishStatusLocked();
  LogInfo("provide: retiring the provider-only device (mode={})", provide::ToString(mode));
  const auto started = std::chrono::steady_clock::now();
  const bool finished = RunBounded(
      kSdkTeardownBudget,
      [egress = std::move(egress), network = std::move(network), peersSub = std::move(peersSub),
       extenderSub = std::move(extenderSub), statsVc = std::move(statsVc),
       device = std::move(device), space = std::move(space), flight = logUploadFlight_]() mutable {
        // After this returns no further OS observation reaches the notifier.
        if (egress) egress->Stop();
        egress.reset();
        // Ends the notifier's thread, waiting out a call into the device that is
        // already running: the device has to outlive it, so it goes first.
        network.reset();
        // Assigned, never reset(): Sub::reset() releases the handle without
        // unsubscribing (PacketPump.cpp).
        peersSub = urnet::Sub{};
        extenderSub = urnet::Sub{};
        // The typed close, which releases the controller from the device.
        if (device && statsVc) device->closeContractViewController(*statsVc);
        statsVc.reset();
        if (device) device->close();
        // A log upload's call may still be on it: the flight then keeps it
        // until the call returns, and releases it.
        if (device) {
          const uint64_t deviceHandle = device->handle();
          flight->KeepUntilReturned(deviceHandle,
                                    std::shared_ptr<urnet::DeviceLocal>(std::move(device)));
        }
        device.reset();
        space.reset();
        // Its monitor bound the sdk's egress (StartProviderEgressLocked): reset
        // it, as the session teardown does, so a later run without a device is
        // not pinned to a stale nic.
        urnet::setEgressInterfaceIndex(0, 0);
      },
      // The worker owns a DeviceLocal under this device's identity. While it is
      // outstanding a second device — a Connect's — would run beside it, so its
      // abandonment refuses a start exactly as the session teardown's does, and
      // the next start restarts the service clean instead.
      AbandonHazard::HoldsSessionDevice);
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now() - started)
                      .count();
  if (!finished) {
    LogError("provide: the provider-only device did not close inside its {}ms "
             "budget and is LEFT closing on its own thread; a start is refused "
             "until it finishes",
             kSdkTeardownBudget.count());
  } else if (ms > 500) {
    LogWarn("provide: closing the provider-only device took {}ms", ms);
  }
}

void TunnelController::ReadProviderFactsLocked() {
  providerTier_ = 0;
  providerNetworkKey_ = false;
  if (!providerDevice_) return;
  try {
    providerTier_ = providerDevice_->getProvideMode();
    if (auto keys = providerDevice_->getProvideSecretKeys()) {
      for (const auto& key : *keys) {
        if (key.provide_mode == urnet::ProvideModeNetwork) {
          providerNetworkKey_ = true;
          break;
        }
      }
    }
  } catch (const std::exception&) {
    // A status must still be publishable; it then claims less (tier 0).
    LogWarn("provide: reading the provider-only device's tier failed");
  }
}

namespace {
// The DeviceRemote path's peers (SdkHost::ReadStats counts them): the connected
// network peers, none when the device reports no peers at all. Each keeps only
// what the app's peer rows show and connect with (App/PeerLocation.h): the
// control pipe is open to every signed-in user of this machine, unlike a
// session's mTLS device rpc, and a peer's principal and roles are not for them.
urnet::NetworkPeerList ConnectedPeers(std::optional<urnet::NetworkPeers> peers) {
  urnet::NetworkPeerList rows;
  if (!peers || !peers->Connected) return rows;
  rows.reserve(peers->Connected->size());
  for (auto& peer : *peers->Connected) {
    urnet::NetworkPeer row;
    row.ClientId = std::move(peer.ClientId);
    row.ProvideEnabled = peer.ProvideEnabled;
    row.DeviceName = std::move(peer.DeviceName);
    row.DeviceSpec = std::move(peer.DeviceSpec);
    rows.push_back(std::move(row));
  }
  return rows;
}

enum class PeersReading { Opened, Changed };

// Keeps the provider-only device's reading, and logs its count when the
// statistics open and whenever it moves. The device has no DeviceRemote, so
// nothing else records what the platform delivered to it; a session's device
// shows the same through its rpc pushes. Counts only, never names.
template <class Peers>
void KeepProviderPeers(Peers& peers, std::optional<urnet::NetworkPeers> networkPeers,
                       PeersReading reading) {
  urnet::NetworkPeerList connected = ConnectedPeers(std::move(networkPeers));
  const size_t count = connected.size();
  size_t providing = 0;
  for (const auto& peer : connected) {
    if (peer.ProvideEnabled) ++providing;
  }
  const size_t previous = peers.Store(std::move(connected));
  if (reading == PeersReading::Opened || previous != count) {
    LogInfo("provide: the provider-only device holds {} connected network peer(s), {} "
            "providing ({})",
            count, providing,
            reading == PeersReading::Opened ? "statistics opened" : "a peers change");
  }
}
}  // namespace

void TunnelController::OpenProviderStatsLocked() {
  if (!providerDevice_) return;
  std::string clientId;
  std::optional<urnet::ContractViewController> vc;
  urnet::Sub peersSub;
  auto peers = std::make_shared<LatestNetworkPeers>();
  try {
    clientId = providerDevice_->getClientId();
    vc.emplace(providerDevice_->openContractViewController());
    // Subscribed before the first read, so a change in between is either in
    // that read or delivered after it. The listener holds a share of the
    // peers, never this object: a callback already running when the retire
    // unsubscribes still finds it.
    peersSub = providerDevice_->addNetworkPeersChangeListener(
        [peers](std::optional<urnet::NetworkPeers> networkPeers) {
          KeepProviderPeers(*peers, std::move(networkPeers), PeersReading::Changed);
        });
    KeepProviderPeers(*peers, providerDevice_->getNetworkPeers(), PeersReading::Opened);
  } catch (const std::exception&) {
    LogWarn("provide: the provider-only device's statistics could not be opened; the "
            "app shows no client count or provider plots while disconnected");
    peersSub = urnet::Sub{};
    try {
      if (vc) providerDevice_->closeContractViewController(*vc);
    } catch (const std::exception&) {
    }
    return;
  }
  // The provider extender role (EXTENDER.md N2, N7), as a session's
  // DeviceRemote reports it: a status listener, subscribed before the first
  // read for the peers listener's reason and holding a share of the reading,
  // never this object, and the setting read beside it. The setting is read
  // here and again after set_provide_extender writes it through this device
  // (RefreshProviderExtenderLocked); a session's device, the only other
  // writer, never runs beside this one. Its own best effort: a failure costs
  // the extender row, plot and switch, which then read as the role
  // unsupported, and nothing else.
  auto extender = std::make_shared<LatestExtenderProvideStatus>();
  urnet::Sub extenderSub;
  bool extenderSetting = false;
  // the lag.dev measurements setting rides on the role (lag.dev/PLAN.md C4):
  // read with it, and reported only beside it
  bool measurementsSetting = true;
  // and so does the router port mapping setting (connect EXTENDER.md S8), off
  // until a reading says otherwise
  bool portMappingSetting = false;
  try {
    extenderSub = providerDevice_->addExtenderProvideStatusChangeListener(
        [extender](std::optional<urnet::ExtenderProvideStatus> status) {
          extender->Store(std::move(status));
        });
    extender->Store(providerDevice_->getExtenderProvideStatus());
    extenderSetting = providerDevice_->getProvideExtender();
    measurementsSetting = providerDevice_->getMeasurementsEnabled();
    portMappingSetting = providerDevice_->getProvideExtenderPortMapping();
  } catch (const std::exception&) {
    LogWarn("provide: the provider-only device's extender status could not be read; the "
            "app shows no extender row or plot while disconnected");
    extenderSub = urnet::Sub{};
    extender.reset();
  }
  std::scoped_lock lock(providerStatsMutex_);
  providerStatsVc_ = std::move(vc);
  providerPeersSub_ = std::move(peersSub);
  providerPeers_ = std::move(peers);
  providerClientId_ = std::move(clientId);
  providerExtenderSub_ = std::move(extenderSub);
  providerExtender_ = std::move(extender);
  providerExtenderSetting_ = extenderSetting;
  providerMeasurementsSetting_ = measurementsSetting;
  providerPortMappingSetting_ = portMappingSetting;
}

void TunnelController::RefreshProviderExtenderLocked() {
  // The device derives the status from the setting it now holds (off, or
  // setting up while it provides), so this reading already shows the write; a
  // listener push that was in flight is replaced by the next one within its
  // epoch.
  std::optional<urnet::ExtenderProvideStatus> status;
  bool setting = false;
  try {
    status = providerDevice_->getExtenderProvideStatus();
    setting = providerDevice_->getProvideExtender();
  } catch (const std::exception&) {
    LogWarn("provide: re-reading the provider-only device's extender role failed; its next "
            "status push reports it");
    return;
  }
  std::scoped_lock lock(providerStatsMutex_);
  // a role whose reading never opened is not reported, and stays so
  if (!providerExtender_) return;
  providerExtender_->Store(std::move(status));
  providerExtenderSetting_ = setting;
}

void TunnelController::RefreshProviderMeasurementsLocked() {
  bool setting = true;
  try {
    setting = providerDevice_->getMeasurementsEnabled();
  } catch (const std::exception&) {
    LogWarn("provide: re-reading the provider-only device's measurements setting failed; "
            "its next statistics open reports it");
    return;
  }
  std::scoped_lock lock(providerStatsMutex_);
  // reported only beside the role, as the extender setting is
  if (!providerExtender_) return;
  providerMeasurementsSetting_ = setting;
}

void TunnelController::RefreshProviderPortMappingLocked() {
  bool setting = false;
  try {
    setting = providerDevice_->getProvideExtenderPortMapping();
  } catch (const std::exception&) {
    LogWarn("provide: re-reading the provider-only device's router port mapping setting "
            "failed; its next statistics open reports it");
    return;
  }
  std::scoped_lock lock(providerStatsMutex_);
  // reported only beside the role, as the extender setting is
  if (!providerExtender_) return;
  providerPortMappingSetting_ = setting;
}

void TunnelController::WatchProviderNetworkLocked() {
  if (!providerDevice_) return;
  // Stable for the device's whole life (see providerDevice_), and the notifier
  // ends before the device is closed (RetireProviderDeviceLocked).
  urnet::DeviceLocal* device = providerDevice_.get();
  try {
    // networkChanged() alone: notifyNetworkChange() is the same seam in this
    // sdk (reliability_controls.go), and a device with no multi client — no
    // tunnel — gets the process-wide transport kick and the DoH recovery from
    // it, which is what a provider-only device needs.
    providerNetwork_ = std::make_unique<NetworkChangeNotifier>(
        [device] {
          LogInfo("provide: the os reported an ip/route change — telling the "
                  "provider-only device the network moved, so its transports re-dial "
                  "now instead of timing out against the old path");
          try {
            device->networkChanged();
          } catch (const std::exception& e) {
            LogWarn("provide: the sdk network-change notification failed: {}", e.what());
          }
        },
        [device] {
          try {
            device->networkQualityChanged();
          } catch (const std::exception& e) {
            LogWarn("provide: the sdk network-quality notification failed: {}", e.what());
          }
        });
    // The provider egress monitor, already binding (StartProviderEgressLocked):
    // its events are the ones it reports while it keeps the binding current.
    if (providerEgress_) {
      providerEgress_->SetOnNetworkEvent(providerNetwork_->NetworkEventSink());
      providerEgress_->SetOnNetworkQualityEvent(providerNetwork_->NetworkQualitySink());
    }
  } catch (const std::exception&) {
    // What did start is retired with the device.
    LogWarn("provide: network changes will not reach the provider-only device; it "
            "recovers through its transports' timeouts");
  }
}

void TunnelController::StartProviderEgressLocked() {
  // A zero LUID: no tun exists to exclude, as in rpc-only mode. None may, while
  // this monitor runs: a Connect stops it before its adapter is created
  // (TakeProviderDeviceLocked, or the retire), and a disconnect starts it only
  // after the routes are given back.
  providerEgress_ = std::make_unique<EgressMonitor>(NET_LUID{});
  if (!providerEgress_->Start()) {
    // As at a session's step 2/8: the initial binding is applied, it just will
    // not follow a later network change.
    LogWarn("provide: the egress monitor could not register for network changes; the "
            "provider-only device stays bound to the interface it started on");
  }
  if (providerEgress_->Current().index4 == 0) {
    LogWarn("provide: no physical ipv4 egress interface yet; the monitor binds one as "
            "soon as it appears");
  }
}

TunnelController::HandedOffDevice TunnelController::TakeProviderDeviceLocked(
    const proto::StartTunnel& config) {
  HandedOffDevice handedOff;
  if (!provide::PromotesProviderDevice(providerDevice_ != nullptr,
                                       proto::IdentityOf(providerRequest_),
                                       proto::IdentityOf(config)))
    return handedOff;
  // The statistics first, under their own lock, as the retire releases them:
  // from here on get_provider_stats says that nothing runs in this role.
  std::optional<urnet::ContractViewController> statsVc;
  urnet::Sub peersSub;
  urnet::Sub extenderSub;
  {
    std::scoped_lock lock(providerStatsMutex_);
    statsVc = std::move(providerStatsVc_);
    providerStatsVc_.reset();
    peersSub = std::move(providerPeersSub_);
    extenderSub = std::move(providerExtenderSub_);
    providerPeers_.reset();
    providerClientId_.clear();
    providerExtender_.reset();
    providerExtenderSetting_ = false;
    providerMeasurementsSetting_ = true;
    providerPortMappingSetting_ = false;
  }
  if (providerEgress_) {
    providerEgress_->SetOnNetworkEvent(nullptr);
    providerEgress_->SetOnNetworkQualityEvent(nullptr);
  }
  // The notifier calls into the device on a thread of its own, through a raw
  // pointer: it ends (a join, waiting out a networkChanged() already running)
  // before the device changes hands.
  providerNetwork_.reset();
  // STOPPED, NOT UNBOUND. The binding it kept is process-wide and stays in
  // force, so no socket of this device is unbound at any point, until the
  // session's own monitor takes it over at step 2/8 — the one that excludes
  // the session's tun, which this monitor could not.
  if (providerEgress_) providerEgress_->Stop();
  providerEgress_.reset();
  // Assigned, never reset(): Sub::reset() releases the handle without
  // unsubscribing (PacketPump.cpp).
  peersSub = urnet::Sub{};
  extenderSub = urnet::Sub{};
  if (statsVc) {
    try {
      providerDevice_->closeContractViewController(*statsVc);
    } catch (const std::exception&) {
      LogWarn("provide: closing the provider-only device's statistics failed");
    }
  }
  statsVc.reset();
  handedOff.device = std::move(providerDevice_);
  providerDevice_.reset();
  handedOff.space = std::move(providerSpace_);
  providerSpace_.reset();
  const provide::ControlMode mode = provide::ControlModeFrom(providerRequest_.provide_mode);
  providerRequest_ = proto::StartProvider{};
  providerTier_ = 0;
  providerNetworkKey_ = false;
  PublishStatusLocked();
  LogInfo("provide: the provider-only device (mode={}) becomes the tunnel session's "
          "device: nothing is closed or rebuilt",
          provide::ToString(mode));
  return handedOff;
}

void TunnelController::CloseHandedOffDeviceLocked(HandedOffDevice& handedOff) {
  auto device = std::move(handedOff.device);
  handedOff.device.reset();
  auto space = std::move(handedOff.space);
  handedOff.space.reset();
  if (!device && !space) return;
  LogInfo("provide: the start did not reach its device step; closing the provider-only "
          "device it took, as the retire would have");
  const bool finished = RunBounded(
      kSdkTeardownBudget,
      [device = std::move(device), space = std::move(space),
       flight = logUploadFlight_]() mutable {
        if (device) {
          device->close();
          const uint64_t deviceHandle = device->handle();
          flight->KeepUntilReturned(deviceHandle,
                                    std::shared_ptr<urnet::DeviceLocal>(std::move(device)));
        }
        device.reset();
        space.reset();
        // No device of this identity is left to bind for; a session that starts
        // binds again at step 2/8.
        urnet::setEgressInterfaceIndex(0, 0);
      },
      // A DeviceLocal under this identity, as the retire's worker holds one.
      AbandonHazard::HoldsSessionDevice);
  if (!finished) {
    LogError("provide: the provider-only device a start took did not close inside its "
             "{}ms budget and is LEFT closing on its own thread; a start is refused "
             "until it finishes",
             kSdkTeardownBudget.count());
  }
}

void TunnelController::ResumeProvidingLocked(KeptSessionDevice kept) {
  // The binding the session's monitor kept stays in force until this one takes
  // it over; the routes are given back, so with no tun to exclude it binds the
  // physical interface again.
  try {
    StartProviderEgressLocked();
  } catch (const std::exception&) {
    // Without a monitor the binding would go stale on the next network move:
    // close the device as a disconnect used to.
    LogError("provide: the provider egress monitor could not be started; the kept "
             "device is closed instead");
    providerSpace_ = std::move(kept.space);
    providerDevice_ = std::move(kept.device);
    RetireProviderDeviceLocked();
    return;
  }
  providerSpace_ = std::move(kept.space);
  providerDevice_ = std::move(kept.device);
  // What this device now serves, in start_provider's shape: the session's
  // identity and the device's own mode. The provider transport policy is the
  // one the device runs; the app's next start_provider for this identity keeps
  // the device and applies its own in place (SameProviderDevice).
  // The token the session started with: the app's next start_provider carries
  // one it refreshed since, for the same client, and the identity counts the
  // client (proto::JwtSubject).
  providerRequest_ = sessionIdentity_;
  try {
    providerRequest_.provide_mode = providerDevice_->getProvideControlMode();
  } catch (const std::exception&) {
    providerRequest_.provide_mode.clear();
  }
  ReadProviderFactsLocked();
  OpenProviderStatsLocked();
  WatchProviderNetworkLocked();
  PublishStatusLocked();
  LogInfo("provide: the session's device keeps PROVIDING WITHOUT A TUNNEL (mode={} tier={} "
          "network_key={} client_id={}): its transports, peers and contracts carry over. "
          "The adapter, routes, dns, firewall policy, destination and rpc listener went "
          "with the session.",
          provide::ToString(provide::ControlModeFrom(providerRequest_.provide_mode)),
          providerTier_, providerNetworkKey_, providerDevice_->getClientId());
}

// See the contract in the header. No session lock and no device call: the copy
// the build and the listeners left, and the controller's sampled state.
proto::ProviderStats TunnelController::ProviderStats() {
  proto::ProviderStats stats;
  std::scoped_lock lock(providerStatsMutex_);
  if (!providerStatsVc_) return stats;
  stats.available = true;
  stats.client_id = providerClientId_;
  // the count and the peers it counts, from one reading
  if (providerPeers_) {
    const urnet::NetworkPeerList connected = providerPeers_->Load();
    stats.client_count = static_cast<int64_t>(connected.size());
    stats.network_peers = connected;
  }
  // Each read on its own, as SdkHost's ReadSdkList reads them: a document one
  // getter cannot decode costs that field, never the reply. Logged once.
  static std::atomic<bool> logged{false};
  const auto read = [&](const char* what, const auto& get) {
    try {
      get();
    } catch (const std::exception& e) {
      if (!logged.exchange(true))
        LogWarn("provide: reading the provider-only device's {} failed: {}", what, e.what());
    }
  };
  read("window", [&] {
    if (const int64_t window = providerStatsVc_->getWindowDurationSeconds(); window > 0)
      stats.window_seconds = window;
  });
  read("throughput", [&] {
    if (auto points = providerStatsVc_->getProviderThroughputPoints())
      stats.provider_points = *points;
  });
  read("transport distribution", [&] {
    if (auto distribution = providerStatsVc_->getProviderTransportDistribution())
      stats.provider_distribution = *distribution;
  });
  read("packet stats", [&] {
    stats.has_provider_stats = providerStatsVc_->getProviderPacketStats().has_value();
  });
  read("extender throughput", [&] {
    if (auto points = providerStatsVc_->getExtenderThroughputPoints())
      stats.extender_points = *points;
  });
  // The extender role, as its listener last said: none when its reading could
  // not be opened, which the app reads as the role unsupported. Beside it, that
  // this service takes the switch's write (SetProvideExtender).
  if (providerExtender_) {
    if (auto status = providerExtender_->Load()) stats.extender_provide_status = *status;
    stats.provide_extender = providerExtenderSetting_;
    stats.provide_extender_writable = true;
    // and the lag.dev measurements setting, which this service writes too
    // (SetMeasurementsEnabled)
    stats.measurements_enabled = providerMeasurementsSetting_;
    stats.measurements_enabled_writable = true;
    // and the router port mapping setting, which this service writes the same
    // way (SetProvideExtenderPortMapping)
    stats.provide_extender_port_mapping = providerPortMappingSetting_;
    stats.provide_extender_port_mapping_writable = true;
  }
  return stats;
}

// See the contract in the header. No session lock: the country is a fact about
// the network, not about a session, and its one sdk call is a store.
void TunnelController::SetNetworkCountry(const std::string& code, const std::string& source) {
  const netcountry::Reading reading = netcountry::Normalized(code, source);
  std::scoped_lock lock(networkCountryMutex_);
  if (networkCountry_ && *networkCountry_ == reading) return;
  networkCountry_ = reading;
  urnet::setNetworkCountryCode(reading.code);
  if (reading.code.empty()) {
    LogInfo("tunnel: no network country ({}): extender dials take the extender "
            "hint's country, or the global spoof list",
            reading.source);
  } else {
    LogInfo("tunnel: network country \"{}\" ({}): while the extender hint cannot be "
            "fetched, extender dials front with that country's spoof list",
            reading.code, reading.source);
  }
}

std::optional<netcountry::Reading> TunnelController::NetworkCountry() {
  std::scoped_lock lock(networkCountryMutex_);
  return networkCountry_;
}

// ---- the log upload (upload_logs) -------------------------------------------
//
// "Send feedback with logs" uploads this service's glog files, which is where
// everything support reads about the tunnel, the provider and the network is.
// It used to reach them only through the app's DeviceRemote, i.e. only while a
// session ran. Now the app asks here, connected or not.

TunnelController::LogUploadResult TunnelController::UploadLogs(
    const proto::UploadLogs& request, const std::function<void(std::string_view)>& noteCarrier,
    AppLogHandles appLogFiles) {
  LogUploadResult result;
  // Timed, like StartProvider: a connect attempt wedged inside the SDK holds
  // mutex_, and an upload that waited behind it would hold the control pipe.
  std::unique_lock<std::timed_mutex> lock(mutex_, std::defer_lock);
  if (!lock.try_lock_for(kStopLockBudget)) {
    result.error = "a tunnel operation is in progress";
    LogWarn("logs: upload_logs refused: the session lock was not free within {}ms",
            kStopLockBudget.count());
    return result;
  }
  const logupload::Carrier which =
      logupload::CarrierFor(device_ != nullptr, providerDevice_ != nullptr);
  const char* carrierName = logupload::ToString(which);
  // Admitted before anything is built: one upload at a time.
  const int64_t uploadId = logUploadFlight_->Begin(which, SteadyMillis());
  if (uploadId == 0) {
    result.busy = true;
    result.error = "a log upload is in flight already";
    LogInfo("logs: upload_logs refused: a log upload is in flight already");
    return result;
  }
  std::shared_ptr<LogUploadDevice> slot;
  uint64_t deviceHandle = 0;
  const char* step = "upload";
  try {
    if (which == logupload::Carrier::Tunnel) {
      deviceHandle = device_->handle();
    } else if (which == logupload::Carrier::Provider) {
      deviceHandle = providerDevice_->handle();
    } else {
      const AbandonedTeardownSweep abandoned = SweepAbandonedTeardowns();
      const logupload::StandaloneRefusal refusal =
          logupload::StandaloneRefusalFor(abandoned.outstanding > 0, SelfRestartPending());
      if (refusal != logupload::StandaloneRefusal::None) {
        logUploadFlight_->Finish(uploadId, logupload::FlightState::Failed);
        result.error = logupload::RefusalReason(refusal);
        LogInfo("logs: upload_logs refused: {}", result.error);
        return result;
      }
      // Neither runs: a device for the upload alone, built as StartProvider
      // builds the provider-only device (the persisted identity, the request's
      // credentials and network space) and nothing after that: no adapter,
      // route, DNS entry, firewall policy, marker or rpc listener. It provides
      // to nobody. One at a time, under the one identity.
      RetireLogUploadDeviceLocked();
      slot = std::make_shared<LogUploadDevice>();
      slot->flight = logUploadFlight_;
      step = "network space";
      slot->space = ImportNetworkSpaceLocked(request.network_space_json);
      step = "device";
      slot->device = std::make_unique<urnet::DeviceLocal>(
          NewDeviceLocked(*slot->space, request.by_jwt, request.device_description,
                          request.device_spec, request.app_version, request.instance_id,
                          "logs:"));
      step = "provide mode";
      slot->device->setProvideControlMode("never");
      logUpload_ = slot;
      deviceHandle = slot->device->handle();
      step = "upload";
    }
  } catch (const std::exception&) {
    // The stage names the failure, as StartProvider's does, without copying an
    // SDK message that can carry endpoints or identifiers into the reply.
    result.error = std::string("the logs could not be uploaded at the ") + step + " step";
    LogError("logs: stage=upload outcome=failed component={}", step);
    logUploadFlight_->Finish(uploadId, logupload::FlightState::Failed);
    // a standalone device built before the failure is closed, not just released
    if (slot) {
      CloseLogUploadDevice(slot);
      logUpload_.reset();
    }
    return result;
  }
  // Into the files being uploaded, before the upload's thread zips them: which
  // device carried the upload tells support whether a tunnel was up when it
  // was sent.
  if (noteCarrier) noteCarrier(carrierName);
  // The standalone device's waiter learns that the upload reported from the
  // upload's callback, and retires the device then.
  std::function<void()> reported;
  if (slot) {
    reported = [slot] {
      {
        std::scoped_lock slotLock(slot->mutex);
        slot->uploadReported = true;
      }
      slot->reported.notify_all();
    };
  }
  // The zip and the post, on the upload's own thread. It holds the flight, the
  // device's handle, the waiter's signal and the app's log files, and nothing
  // else of this object; the flight keeps the device alive until the call
  // returns (each teardown hands it over), and the call's callback ends the
  // upload in it, whose finish hook pushes the status.
  const size_t appLogFileCount = appLogFiles.Size();
  logUploadFlight_->Run(uploadId, deviceHandle,
                        [flight = logUploadFlight_, uploadId, deviceHandle,
                         feedbackId = request.feedback_id, carrierName, reported,
                         appLogFiles = std::make_shared<AppLogHandles>(std::move(appLogFiles))] {
                          UploadLogsOnDevice(flight, uploadId, deviceHandle, feedbackId,
                                             carrierName, reported, *appLogFiles);
                        });
  if (slot) {
    // The waiter retires the standalone device once its upload reports, or at
    // the bound if it never does. It owns a share of the slot and nothing else,
    // so it may outlive this controller; whoever takes the device first closes
    // it (CloseLogUploadDevice).
    std::thread([slot] {
      RunGuarded("log-upload-retire", [&] {
        {
          std::unique_lock<std::mutex> slotLock(slot->mutex);
          slot->reported.wait_for(slotLock, logupload::kStandaloneDeviceMaxLifetime,
                                  [&] { return slot->uploadReported || !slot->device; });
        }
        CloseLogUploadDevice(slot);
      });
    }).detach();
  }
  result.ok = true;
  result.carrier = carrierName;
  result.uploadId = uploadId;
  LogInfo("logs: uploading this service's logs for a feedback ({} device), with {} of the "
          "app's log files",
          carrierName, appLogFileCount);
  return result;
}

void TunnelController::CloseLogUploadDevice(const std::shared_ptr<LogUploadDevice>& slot) {
  std::unique_ptr<urnet::DeviceLocal> device;
  std::optional<urnet::NetworkSpace> space;
  {
    std::scoped_lock slotLock(slot->mutex);
    device = std::move(slot->device);
    slot->device.reset();
    space = std::move(slot->space);
    slot->space.reset();
  }
  // a waiter still waiting finds the slot empty and leaves
  slot->reported.notify_all();
  if (!device) return;
  LogInfo("logs: retiring the device that carried a log upload");
  const bool finished = RunBounded(
      kSdkTeardownBudget,
      [device = std::move(device), space = std::move(space), flight = slot->flight]() mutable {
        device->close();
        // The upload's call may still be on it: the flight then keeps it until
        // the call returns, and releases it.
        if (flight) {
          const uint64_t deviceHandle = device->handle();
          flight->KeepUntilReturned(deviceHandle,
                                    std::shared_ptr<urnet::DeviceLocal>(std::move(device)));
        }
        device.reset();
        space.reset();
      },
      // A DeviceLocal under this device's identity, like the provider-only
      // device's retire: abandoned, it refuses a start until it finishes.
      AbandonHazard::HoldsSessionDevice);
  if (!finished) {
    LogError("logs: the log upload device did not close inside its {}ms budget and is "
             "left closing on its own thread; a start is refused until it finishes",
             kSdkTeardownBudget.count());
  }
}

void TunnelController::RetireLogUploadDeviceLocked() {
  if (!logUpload_) return;
  CloseLogUploadDevice(logUpload_);
  logUpload_.reset();
}

// See the contract in the header. NO SESSION LOCK: a copy of the snapshot that
// was published at the last write, plus the two publishers that are lock-free by
// design and are therefore read live. The app's whole connect/disconnect
// decision now rides on this call, so it has to be answerable while a connect is
// wedged holding mutex_ — the same reason Stop() is bounded rather than
// blocking.
proto::TunnelStatus TunnelController::Status() {
  proto::TunnelStatus s;
  {
    std::scoped_lock lock(statusMirrorMutex_);
    s = statusMirror_;
  }
  // Invariants, filled here rather than trusted to the mirror so that a status
  // served before the first publish still identifies this service. From the
  // cached copy: urnet::version() is a cgo call, and this function's contract
  // is that it answers while the SDK is wedged. (It is also EMPTY in this SDK
  // build, which is why nothing may use it to decide anything — see
  // ServiceClient::GetState.)
  s.service_version = sdkVersion_;
  s.protocol_version = proto::kProtocolVersion;
  // Live, from the lock-free publishers: still correct for a status served
  // WHILE a failsafe teardown is in flight, which is the case they exist for.
  s.stop_reason = lastStopReason_.load();
  s.failsafe_armed = deadTunnelWatchdog_.FailsafeArmed();
  // The binding as the monitor holds it now, under the gate ComposeStatusLocked
  // reports one by: the mirror's copy is the one bound at the last publish, and
  // the egress moving publishes nothing (OnEgressChanged).
  if (s.routes_installed) {
    s.egress_index4 = liveEgressIndex4_.load();
    s.egress_index6 = liveEgressIndex6_.load();
  }
  const int64_t upSince = upSinceMirror_.load();
  s.tunnel_local_up_millis = upSince ? (NowMillis() - upSince) : 0;
  // The log upload in flight, off the flight's own lock (never the session's).
  const logupload::Flight::Reading upload = logUploadFlight_->Read(SteadyMillis());
  s.log_upload_id = upload.id;
  s.log_upload_state = logupload::ToString(upload.state);
  s.log_upload_carrier = upload.id == 0 ? "" : logupload::ToString(upload.carrier);
  // Per-app split tunneling's availability, live: the mirror holds none before
  // the first publish, and a connect wedged holding mutex_ publishes nothing.
  appsplit::ReportInto(s, appSplit_.load());
  return s;
}

proto::TunnelStatus TunnelController::StatusLocked() {
  proto::TunnelStatus s = ComposeStatusLocked();
  upSinceMirror_.store(upSinceMillis_);
  {
    std::scoped_lock lock(statusMirrorMutex_);
    statusMirror_ = s;
  }
  return s;
}

void TunnelController::PublishStatusLocked() { (void)StatusLocked(); }

void TunnelController::RepublishMachineFactsLockFree(bool routesReverted) {
  // Read the firewall FIRST: WfpPolicy has its own lock and an Apply can hold
  // it across a BFE call, and statusMirrorMutex_'s whole guarantee is that it is
  // never held across anything that can block.
  const std::string wfp = ToString(wfp_.State());
  std::scoped_lock lock(statusMirrorMutex_);
  statusMirror_.wfp_state = wfp;
  statusMirror_.held_for_reconnect = heldForReconnect_.load() && wfp != "off";
  if (routesReverted) {
    statusMirror_.routes_installed = false;
    statusMirror_.dns_applied = false;
    // Relinquish capture ownership after the best-effort route-only escape.
    // The app must unbind; neither these flags nor the index reset verify DNS
    // removal, which that escape deliberately leaves to adapter teardown.
    statusMirror_.egress_index4 = 0;
    statusMirror_.egress_index6 = 0;
  }
}

proto::TunnelStatus TunnelController::ComposeStatusLocked() {
  proto::TunnelStatus s;
  s.state = state_;
  s.mode = startMode_;
  // Report configuration ownership, including a partial Apply, not a fresh OS
  // route-table query. Releasing the owner does not certify kernel cleanup.
  s.routes_installed = netConfig_ != nullptr;
  // Report that owner's DNS-apply result, not a resolver readback. False after
  // cleanup means the flag was cleared, not that removal was independently read.
  s.dns_applied = netConfig_ != nullptr && netConfig_->DnsApplied();
  // "Is leak prevention actually running." Off while the tunnel is up is a
  // materially different state from a protected one — it is what an unelevated
  // or failed install looks like — so the app gets to see it rather than infer
  // protection from `state == up`.
  s.wfp_state = ToString(wfp_.State());
  // The floor a self-initiated teardown holds for the session's reconnect
  // (TeardownPolicy.h), so the app says it is reconnecting, not that the kill
  // switch blocked the machine, offers Disconnect, and reconnects.
  s.held_for_reconnect = heldForReconnect_.load() && wfp_.State() != WfpState::Off;
  // An administrator's stop the user has not connected after (SystemStop).
  s.system_stopped = systemStopped_.load();
  s.rpc_listen_hostport = rpcHostPort_;
  s.instance_id = activeInstanceId_;
  s.rpc_session_id = rpcSessionId_;
  s.error = error_;
  // The CACHED version, not a fresh urnet::version(). This composition now runs
  // inside SetStateLocked, which is on the teardown path AHEAD of the route
  // revert and may not block; a cgo call into a Go runtime that a wedged
  // connect is sitting on is exactly the thing that can.
  s.service_version = sdkVersion_;
  s.protocol_version = proto::kProtocolVersion;
  s.tunnel_local_up_millis = upSinceMillis_ ? (NowMillis() - upSinceMillis_) : 0;
  // Read from the object that OWNS the binding, like routes_installed and
  // dns_applied above, and only while there IS a tunnel. In rpc-only mode the
  // monitor exists and has an index, but nothing has been routed, so the app has
  // no tun to escape and must not pin itself to anything: reporting 0 there is
  // the honest answer, not a missing one.
  if (egress_ && netConfig_ != nullptr) {
    const EgressInterfaces bound = egress_->Current();
    s.egress_index4 = static_cast<int64_t>(bound.index4);
    s.egress_index6 = static_cast<int64_t>(bound.index6);
  }
  // The provider-only device, from the members that own it: the request it was
  // built from and the tier and key ReadProviderFactsLocked read off it. No SDK
  // call here, for the reason service_version above is the cached copy.
  s.provider_running = providerDevice_ != nullptr;
  if (providerDevice_) {
    s.provider_control_mode = providerRequest_.provide_mode;
    s.provider_mode = providerTier_;
    s.provider_network_key = providerNetworkKey_;
  }
  // Composed as well as overlaid: start_tunnel's reply is this status, not
  // Status()'s, and the app adopts it.
  appsplit::ReportInto(s, appSplit_.load());
  // stop_reason and failsafe_armed are deliberately NOT composed here: Status()
  // overlays them from their own lock-free publishers, so a status served
  // between a failsafe teardown starting and its publish still carries the
  // reason. Same for tunnel_local_up_millis, which is aged against a live clock.
  return s;
}

}  // namespace urnw
