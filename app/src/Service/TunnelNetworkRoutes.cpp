// TunnelController's part for the network's own routes (NetworkRoutes.h): the list from the sdk to the tun's routes
// and the firewall, and this device's own addresses to the sdk.
//
// THE LIST OUTLIVES THE SESSION, as the split rules do. With the tunnel gone and a policy still in force (the kill
// switch, a restart's gap, a service that starts again), the last list is what is held off the LAN; the policy going
// takes the filters with it, and the routes go with the tun. The next tunnel's device says what the list is then, and
// signing out forgets it.
//
// SPDX-License-Identifier: MPL-2.0
#include "TunnelController.h"

#include <chrono>
#include <fstream>
#include <map>

#include "Log.h"
#include "NetworkRoutes.h"
#include "ThreadGuard.h"

namespace urnw {
namespace {

// How long a new device that names no routes is given to read its own state, while the last list stays held. The sdk
// opens a network whose folder another device still has a moment later, and tells its routes then.
constexpr std::chrono::milliseconds kNetworkRoutesSettle{10'000};
// A route or a policy Windows refused is tried again after this.
constexpr std::chrono::milliseconds kNetworkRoutesRetry{30'000};
// The session's lock is held for as long as a connect runs, so the worker waits in steps.
constexpr std::chrono::milliseconds kSessionLockWait{500};

std::vector<std::string> PrefixesOf(const std::optional<urnet::BridgeRouteList>& routes) {
  std::vector<std::string> out;
  if (!routes) return out;
  out.reserve(routes->size());
  for (const urnet::BridgeRoute& route : *routes) out.push_back(route.prefix);
  return out;
}

}  // namespace

net::NetworkRouteSet TunnelController::HeldNetworkRoutes() const {
  std::scoped_lock lock(networkRoutesMutex_);
  return networkRoutes_;
}

bool TunnelController::HoldNetworkRoutes(const std::vector<std::string>& prefixes) {
  const net::NetworkRoutePlan plan = net::PlanNetworkRoutes(prefixes, tunnelAddresses_);
  bool listChanged = false;
  bool routesChanged = false;
  {
    std::scoped_lock lock(networkRoutesMutex_);
    listChanged = networkRoutePrefixes_ != prefixes;
    routesChanged = !(networkRoutes_ == plan.routes);
    networkRoutePrefixes_ = prefixes;
    networkRoutes_ = plan.routes;
  }
  if (!listChanged && !routesChanged) return false;
  // Counts and reasons only: the addresses are the network's.
  std::map<std::string, int> refused;
  for (const net::RefusedRoute& r : plan.refused) ++refused[net::ToString(r.why)];
  for (const auto& [why, count] : refused)
    LogError("routes: refused {} of the network's own routes: {}", count, why);
  LogInfo("routes: the network's own routes are now {} prefix(es)", plan.routes.size());
  if (listChanged) {
    // Kept across this process: the kill switch arms at service start with them
    // (LoadNetworkRoutes). A network without any keeps no file.
    const std::filesystem::path path = storageDir_ / L"network_routes";
    std::error_code ec;
    if (prefixes.empty()) {
      std::filesystem::remove(path, ec);
    } else {
      std::ofstream file(path, std::ios::trunc);
      for (const auto& prefix : prefixes) file << prefix << "\n";
      if (!file)
        LogWarn("routes: the list could not be kept; a restart of this service holds none of it "
                "until the next connect");
    }
  }
  return routesChanged;
}

void TunnelController::LoadNetworkRoutes() {
  std::ifstream file(storageDir_ / L"network_routes");
  std::vector<std::string> prefixes;
  for (std::string line; std::getline(file, line);) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (!line.empty()) prefixes.push_back(line);
  }
  if (!prefixes.empty()) HoldNetworkRoutes(prefixes);
}

std::optional<std::vector<std::string>> TunnelController::ReadLocalPath(NET_LUID tun) {
  // Read and noted under one lock, so the last one noted is the last one read.
  std::scoped_lock lock(localPathMutex_);
  std::optional<std::vector<std::string>> addresses = NetworkConfig::LocalPathAddresses(tun);
  deadTunnelWatchdog_.NoteLocalAddresses(addresses);
  return addresses;
}

void TunnelController::StartNetworkRoutesLocked(const TunnelNetworkSettings& settings) {
  tunnelAddresses_ = {settings.local_address_v4, settings.local_address_v6};
  for (const auto* servers : {&settings.dns_servers_v4, &settings.dns_servers_v6})
    tunnelAddresses_.insert(tunnelAddresses_.end(), servers->begin(), servers->end());
  networkRoutesPending_ = false;

  // First, so the routes asked for below already leave them out. Never called
  // without them: the sdk reads an empty list as "none", not as "not known".
  if (const auto addresses = ReadLocalPath(adapter_->Luid())) {
    device_->setBridgeLocalAddresses(*addresses);
  } else {
    LogInfo("routes: Windows doesn't name this device's addresses, gateway and resolvers, so the "
            "network's routes stay one address a device");
  }

  networkRoutesSession_ = networkRoutesFeed_->Begin();
  if (!networkRoutesThread_.joinable())
    networkRoutesThread_ = StartGuardedThread("network-routes", [this] { RunNetworkRoutesWatch(); });
  // The listener holds the feed and never this object: a call of it can outlive
  // both the session and a teardown that was given up on.
  networkRoutesSub_ = device_->addBridgeRoutesChangeListener(
      [feed = networkRoutesFeed_, session = networkRoutesSession_](
          std::optional<urnet::BridgeRouteList> routes) { feed->Tell(session, PrefixesOf(routes)); });

  std::vector<std::string> prefixes = PrefixesOf(device_->getBridgeRoutes());
  if (prefixes.empty()) {
    // The last list stays held while the device may still be reading its state;
    // the listener's first word or the second look replaces it.
    {
      std::scoped_lock lock(networkRoutesMutex_);
      prefixes = networkRoutePrefixes_;
    }
    if (!prefixes.empty()) networkRoutesFeed_->AskAgainAfter(networkRoutesSession_, kNetworkRoutesSettle);
  }
  HoldNetworkRoutes(prefixes);
}

void TunnelController::InstallNetworkRoutesLocked() {
  if (netConfig_->SetNetworkRoutes(HeldNetworkRoutes())) return;
  // Not fatal: the firewall holds the prefix, so nothing for it leaves; its
  // devices are out of reach until the route takes.
  networkRoutesPending_ = true;
  networkRoutesFeed_->AskAgainAfter(networkRoutesSession_, kNetworkRoutesSettle);
}

bool TunnelController::ApplyNetworkRoutesLocked(const std::vector<std::string>& prefixes) {
  if (!HoldNetworkRoutes(prefixes) && !networkRoutesPending_) return true;
  // The filters first: a new prefix is held off the LAN before its route is
  // there, and nothing leaves in between. Connecting is left to the attempt's
  // next transition, as the split rules leave it.
  bool ok = true;
  const WfpState state = wfp_.State();
  if (state == WfpState::Armed || state == WfpState::Connected) {
    ok = ApplyWfpLocked(state);
    if (!ok)
      LogError("routes: the {} policy could not be applied with the network's new routes ({}); the "
               "previous one stays in force",
               ToString(state), wfp_.LastError());
  } else if (state == WfpState::Off && netConfig_) {
    LogError("routes: no firewall policy is in force, so only the routing table keeps the network's "
             "own routes in the tunnel");
  }
  if (netConfig_) ok = netConfig_->SetNetworkRoutes(HeldNetworkRoutes()) && ok;
  networkRoutesPending_ = !ok;
  return ok;
}

void TunnelController::RunNetworkRoutesWatch() {
  while (std::optional<net::NetworkRoutesFeed::Work> work = networkRoutesFeed_->Wait()) {
    // Timed, as every wait on this lock off the control thread: a connect
    // attempt holds it for as long as it runs.
    std::unique_lock<std::timed_mutex> session(mutex_, std::defer_lock);
    if (!session.try_lock_for(kSessionLockWait)) {
      networkRoutesFeed_->Retry(std::move(*work), kSessionLockWait);
      continue;
    }
    if (!networkRoutesFeed_->Current(work->session) || !device_ || !netConfig_) continue;
    bool ok = false;
    try {
      ok = ApplyNetworkRoutesLocked(work->routes ? *work->routes : PrefixesOf(device_->getBridgeRoutes()));
    } catch (const std::exception&) {
      LogError("routes: the network's own routes could not be read from the sdk");
    }
    if (!ok) networkRoutesFeed_->Retry(std::move(*work), kNetworkRoutesRetry);
  }
}

}  // namespace urnw
