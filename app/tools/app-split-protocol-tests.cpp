// Executable spec for the wire of per-app split tunneling's availability: the
// three TunnelStatus fields (Common/Protocol.h) the service reports it in, as
// JSON, read and written through Common/AppSplit.h - run against the SAME
// headers the service and the app compile, on any host with a C++20 compiler
// and nlohmann/json.
//
//   c++ -std=c++20 -I ../src/Common -isystem <json include> app-split-protocol-tests.cpp -o /tmp/app-split-protocol-tests && /tmp/app-split-protocol-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "AppSplit.h"
#include "Protocol.h"

using namespace urnw;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

std::string Describe(const appsplit::State& state) {
  const std::string reason = appsplit::ToString(state.reason);
  return std::string(appsplit::ToString(state.availability)) + "/" +
         (reason.empty() ? "none" : reason) + "/" + std::to_string(state.error);
}

// A status the service composed, through the pipe's JSON, as the app reads it.
proto::TunnelStatus OverTheWire(const proto::TunnelStatus& status) {
  const nlohmann::json json = status;
  return nlohmann::json::parse(json.dump()).get<proto::TunnelStatus>();
}

}  // namespace

int main() {
  // every state the service reports reaches the app as it was
  const std::vector<appsplit::State> states{
      {},
      appsplit::StateAfterLoad({}),
      appsplit::StateBeforeLoad(false),
      appsplit::StateAfterLoad({appsplit::LoadStep::StartService, 577}),
      appsplit::StateAfterLoad({appsplit::LoadStep::StartService, 1275}),
      appsplit::StateAfterLoad({appsplit::LoadStep::CreateService, 1072}),
  };
  for (const appsplit::State& state : states) {
    proto::TunnelStatus status;
    status.protocol_version = proto::kProtocolVersion;
    appsplit::ReportInto(status, state);
    const appsplit::State read = appsplit::FromStatus(OverTheWire(status));
    Check(read == state, "status: " + Describe(state) + " reads back as " + Describe(read));
  }

  // the report (windows#28) on the wire
  proto::TunnelStatus reported;
  appsplit::ReportInto(reported,
                       appsplit::StateAfterLoad({appsplit::LoadStep::StartService, 577}));
  const nlohmann::json wire = reported;
  Check(wire.value("app_split", std::string()) == "unavailable",
        "status: app_split is " + wire.value("app_split", std::string()));
  Check(wire.value("app_split_reason", std::string()) == "driver_not_signed",
        "status: app_split_reason is " + wire.value("app_split_reason", std::string()));
  Check(wire.value("app_split_error", std::int64_t{0}) == 577,
        "status: app_split_error is " + std::to_string(wire.value("app_split_error", std::int64_t{0})));

  // a service too old to send them: the fields absent read as unknown, which
  // draws the App split rules sheet as before
  nlohmann::json old = proto::TunnelStatus{};
  old.erase("app_split");
  old.erase("app_split_reason");
  old.erase("app_split_error");
  const appsplit::State fromOld = appsplit::FromStatus(old.get<proto::TunnelStatus>());
  Check(fromOld == appsplit::State{}, "status: an older service's status reads " + Describe(fromOld));
  // and a status no service sent (a failed call's default) says unknown, never
  // available
  const appsplit::State fromDefault = appsplit::FromStatus(proto::TunnelStatus{});
  Check(fromDefault == appsplit::State{}, "status: the default status reads " + Describe(fromDefault));

  std::cout << (gFailures == 0 ? "PASS" : "FAIL") << " app-split-protocol-tests: " << gCases
            << " checks, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
