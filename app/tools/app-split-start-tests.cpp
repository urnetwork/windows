// The apps a tunnel starts with around it or through it, compiled with the
// function tests/change_storms_test.go takes out of App/SdkHost.cpp. The sdk
// derives the same sets from the same rules once the session is up
// (DeviceLocal.GetLocalOverrideAppIds): an app through the tunnel makes the
// list an allowlist, which lets every other app out, so a rule that is not
// about the tunnel must not count as one.
//
// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

namespace urnet {
using StringList = std::vector<std::string>;
struct RouteOverride {
  bool Local = false;
  bool Pin = false;
};
struct BlockActionOverride {
  std::optional<StringList> AppIds;
  std::optional<urnet::RouteOverride> RouteOverride;
};
using BlockActionOverrideList = std::vector<BlockActionOverride>;
}  // namespace urnet

// @ACTUAL_METHODS@

int failures = 0;
void Expect(char const* what, urnet::BlockActionOverrideList const& rules,
            std::vector<std::string> const& wantPaths, bool wantAllowlist) {
  std::vector<std::string> paths;
  bool allowlist = false;
  ComputeAppSplit(rules, paths, allowlist);
  if (paths == wantPaths && allowlist == wantAllowlist) return;
  ++failures;
  std::printf("FAIL: %s\n", what);
}

int main() {
  using Route = urnet::RouteOverride;
  const urnet::BlockActionOverride around{urnet::StringList{"browser.exe"}, Route{true, false}};
  const urnet::BlockActionOverride through{urnet::StringList{"mail.exe"}, Route{false, false}};
  const urnet::BlockActionOverride pinned{urnet::StringList{"bank.exe"}, Route{false, true}};
  const urnet::BlockActionOverride unrouted{urnet::StringList{"ads.exe"}, std::nullopt};
  const urnet::BlockActionOverride host{std::nullopt, Route{false, false}};
  Expect("no rule leaves every app in the tunnel", {}, {}, false);
  Expect("an app around the tunnel", {around, host}, {"browser.exe"}, false);
  Expect("an app through the tunnel takes precedence", {around, through}, {"mail.exe"}, true);
  Expect("a pin keeps every other app in the tunnel", {pinned}, {}, false);
  Expect("a pin leaves the apps around the tunnel there", {around, pinned}, {"browser.exe"}, false);
  Expect("a rule with no route lets no app out", {around, unrouted}, {"browser.exe"}, false);
  Expect("Include mode keeps a pinned app in the tunnel, as Android does", {through, pinned},
         {"mail.exe", "bank.exe"}, true);
  std::printf("%s\n", failures == 0 ? "ok" : "failed");
  return failures == 0 ? 0 : 1;
}
