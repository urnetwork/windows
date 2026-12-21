// What a change of the per-app rules sends the split-tunnel driver, compiled
// with the method tests/change_storms_test.go takes out of App/SdkHost.cpp,
// over a fake sdk: a device whose getter answers its last read and starts the
// next, as the sdk's DeviceRemote does (device_remote_getter_read.go), and a
// block action controller that derives its sets from each report of the rules
// before it tells. Asked of the device, a session's first push sent no app at
// all, over the ones it had started with, and each later one the sets from
// before the change it answered.
//
// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cstdio>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

template <class... Args>
void LogWarn(char const*, Args const&...) {}

namespace urnet {
using StringList = std::vector<std::string>;
struct OverrideLocalAppIds {
  std::optional<StringList> Included;  // around the tunnel
  std::optional<StringList> Excluded;  // through it
};
// The service's rules, and the two ways the app can read the apps they name.
struct Rules {
  OverrideLocalAppIds now;
  std::optional<OverrideLocalAppIds> lastRead;
};
struct DeviceRemote {
  Rules* rules;
  std::optional<OverrideLocalAppIds> getLocalOverrideAppIds() const {
    const auto answer = rules->lastRead;
    rules->lastRead = rules->now;  // the read it started lands after the answer
    return answer;
  }
};
struct BlockActionViewController {
  Rules* rules;
  std::optional<OverrideLocalAppIds> getLocalOverrideAppIds() const { return rules->now; }
};
}  // namespace urnet

namespace proto {
struct SetSplitTunnel {
  std::vector<std::string> excluded_app_paths;
  bool allowlist_mode = false;
  std::vector<std::string> pinned_app_paths;
  std::vector<std::string> bypass_routes;
};
}  // namespace proto

struct Service {
  struct Push {
    std::vector<std::string> paths;
    bool allowlist;
    std::vector<std::string> pinned = {};
    std::vector<std::string> routes = {};
    bool operator==(Push const&) const = default;
  };
  std::vector<Push> pushes;
  bool IsConnected() const { return true; }
  void SetSplitTunnel(proto::SetSplitTunnel const& rules) {
    pushes.push_back({rules.excluded_app_paths, rules.allowlist_mode, rules.pinned_app_paths,
                      rules.bypass_routes});
  }
};

class SdkHost {
 public:
  explicit SdkHost(urnet::Rules* rules) : device_({rules}), blockVc_({rules}) {}
  void PushLocalOverrideAppsToDriver();

  std::optional<urnet::DeviceRemote> device_;
  std::optional<urnet::BlockActionViewController> blockVc_;
  std::mutex appSplitPushMutex_;
  std::vector<std::string> splitPinnedApps_;
  std::vector<std::string> splitBypassRoutes_;
  Service service_;
};

// @ACTUAL_METHODS@

int failures = 0;
void Expect(bool ok, char const* what) {
  if (ok) return;
  ++failures;
  std::printf("FAIL: %s\n", what);
}

int main() {
  // the saved rules the session started with: one app around the tunnel
  urnet::Rules rules{{urnet::StringList{"browser.exe"}, urnet::StringList{}}, std::nullopt};
  SdkHost host(&rules);
  host.PushLocalOverrideAppsToDriver();
  Expect(host.service_.pushes.back() == Service::Push{{"browser.exe"}, false},
         "a session's first push keeps the app around the tunnel");
  // a second app joins it
  rules.now.Included->push_back("game.exe");
  host.PushLocalOverrideAppsToDriver();
  Expect(host.service_.pushes.back() == Service::Push{{"browser.exe", "game.exe"}, false},
         "a change sends the sets with the change in them");
  // an app sent through the tunnel makes the list an allowlist
  rules.now.Excluded = urnet::StringList{"mail.exe"};
  host.PushLocalOverrideAppsToDriver();
  Expect(host.service_.pushes.back() == Service::Push{{"mail.exe"}, true},
         "an app through the tunnel is the keep-set");
  // a pinned app and a host routed locally ride along, and Include mode keeps
  // the pinned app in the tunnel, as Android does
  host.splitPinnedApps_ = {"bank.exe"};
  host.splitBypassRoutes_ = {"192.0.2.77"};
  host.PushLocalOverrideAppsToDriver();
  Expect(host.service_.pushes.back() ==
             Service::Push{{"mail.exe", "bank.exe"}, true, {"bank.exe"}, {"192.0.2.77"}},
         "the pinned apps and the hosts routed locally are sent, and a pinned app stays in the keep-set");
  host.splitPinnedApps_.clear();
  host.splitBypassRoutes_.clear();
  // the last rule removed
  rules.now = {urnet::StringList{}, urnet::StringList{}};
  host.PushLocalOverrideAppsToDriver();
  Expect(host.service_.pushes.back() == Service::Push{{}, false},
         "the last rule removed leaves no app around the tunnel");
  // no controller: the window is hidden, and nothing is sent
  const size_t sent = host.service_.pushes.size();
  host.blockVc_.reset();
  host.PushLocalOverrideAppsToDriver();
  Expect(host.service_.pushes.size() == sent, "with no controller nothing is pushed");
  std::printf("%s\n", failures == 0 ? "ok" : "failed");
  return failures == 0 ? 0 : 1;
}
