// Executable spec for one control pipe connection (Common/PipeLines.h) with
// the service's admission rule (Common/PipeAccess.h) in front of it, composed
// the way PipeServer::ServeConnection composes them: the client is judged at
// its first request, on the gate the service keeps, and every request passes
// that judgment before the handler sees it. A refused client gets the refusal
// and nothing else, whatever verb it sends; an admitted one reaches the
// handler with every verb. Needs nlohmann/json, like the app:
//
//   c++ -std=c++20 -I ../src/Common -I <dir with nlohmann/json.hpp> pipe-lines-tests.cpp -o /tmp/pipe-lines-tests && /tmp/pipe-lines-tests
//
// The SIDs are synthetic (S-1-5-21-1-2-3-*), not any machine's.
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "PipeAccess.h"
#include "PipeLines.h"
#include "Protocol.h"

using namespace urnw;
using namespace urnw::pipeaccess;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "FAIL: " << what << "\n";
  }
}

// Every verb the app sends the service (Protocol.h, "app -> service"). The
// contract test (tests/pipe_access_test.go) keeps this list whole.
const std::vector<std::string> kAppVerbs = {
    proto::msg::kHello,
    proto::msg::kStartTunnel,
    proto::msg::kStopTunnel,
    proto::msg::kGetState,
    proto::msg::kSetSplitTunnel,
    proto::msg::kSetKillSwitch,
    proto::msg::kLogout,
    proto::msg::kStartProvider,
    proto::msg::kStopProvider,
    proto::msg::kGetProviderStats,
    proto::msg::kSetNetworkCountry,
    proto::msg::kUploadLogs,
    proto::msg::kSetProvideExtender,
    proto::msg::kSetMeasurementsEnabled,
    proto::msg::kSetProvideExtenderPortMapping,
    proto::msg::kResetExtenders,
    proto::msg::kSetIngressDns,
    proto::msg::kHoldStart,
    proto::msg::kReleaseStartHold,
};

constexpr const char* kUserA = "S-1-5-21-1-2-3-1001";
constexpr const char* kUserB = "S-1-5-21-1-2-3-1002";

ClientIdentity Interactive(const char* sid, uint32_t session) {
  ClientIdentity c;
  c.user_sid = sid;
  c.session_id = session;
  c.interactive = true;
  return c;
}

ClientIdentity ServiceAccount() {
  ClientIdentity c;
  c.user_sid = "S-1-5-20";
  c.session_id = 0;
  return c;
}

ServiceActivity LiveTunnel() {
  ServiceActivity a;
  a.tunnel_session = true;
  a.firewall_in_force = true;
  return a;
}

std::string Line(const std::string& verb) {
  nlohmann::json request = {{"type", verb}};
  if (verb == proto::msg::kSetKillSwitch) request["on"] = false;
  return request.dump() + "\n";
}

// One connection to a service whose gate already serves `controller` and
// holds `activity` for it, from `client`; the handler records what reaches it.
struct Connection {
  Gate& gate;
  ClientIdentity client;
  ServiceActivity activity;
  std::vector<std::string> handled;
  int screens = 0;
  std::optional<Admission> admission;
  PipeLines lines{
      [this](const nlohmann::json& request) {
        handled.push_back(proto::TypeOf(request));
        proto::Reply r;
        r.ok = true;
        r.in_reply_to = proto::TypeOf(request);
        return nlohmann::json(r);
      },
      [this]() {
        ++screens;
        if (!admission) admission = gate.Admit(client, activity);
        return *admission;
      }};

  Connection(Gate& g, ClientIdentity c, ServiceActivity a)
      : gate(g), client(std::move(c)), activity(a) {}
};

Gate GateServing(const char* controller) {
  Gate gate;
  gate.Admit(Interactive(controller, 1), {});
  return gate;
}

// The report's proof of concept, line for line: hello, get_state,
// set_kill_switch, stop_tunnel, sent by another standard user of the machine
// while the user's tunnel runs. One answer, the refusal to hello; the
// connection closes; nothing reached the handler.
void TestTheProofOfConceptIsRefused() {
  Gate gate = GateServing(kUserA);
  Connection c(gate, Interactive(kUserB, 2), LiveTunnel());
  const std::vector<std::string> out = c.lines.Take(
      Line(proto::msg::kHello) + Line(proto::msg::kGetState) +
      Line(proto::msg::kSetKillSwitch) + Line(proto::msg::kStopTunnel));
  Check(out.size() == 1, "one reply, the refusal, for four requests");
  Check(c.handled.empty(), "no request of the other user reached the handler");
  Check(c.lines.Closed(), "the connection closes after the refusal");
  if (!out.empty()) {
    const nlohmann::json reply = nlohmann::json::parse(out[0]);
    Check(reply.value("type", "") == proto::msg::kReply, "the refusal is a reply");
    Check(reply.value("in_reply_to", "") == proto::msg::kHello, "it answers hello");
    Check(reply.value("ok", true) == false, "it is not ok");
    Check(reply.value("error", "").starts_with("refused"), "it says refused");
    Check(!reply.contains("status") || reply["status"].is_null(),
          "it carries no status of the controller's session");
  }
  Check(c.lines.Take(Line(proto::msg::kLogout)).empty(), "nothing is answered after the refusal");
  Check(c.handled.empty(), "nothing reaches the handler after the refusal");
  Check(gate.Controller() == kUserA, "the controller is unchanged");
}

// Whatever verb a refused client sends first, a read included, the handler
// never sees it.
void TestEveryVerbFromARefusedClientIsRefused() {
  for (const ClientIdentity& refused : {Interactive(kUserB, 2), ServiceAccount()}) {
    for (const std::string& verb : kAppVerbs) {
      Gate gate = GateServing(kUserA);
      Connection c(gate, refused, LiveTunnel());
      const std::vector<std::string> out = c.lines.Take(Line(verb));
      Check(c.handled.empty(), verb + " from a refused client reached the handler");
      Check(out.size() == 1 && nlohmann::json::parse(out[0]).value("in_reply_to", "") == verb &&
                !nlohmann::json::parse(out[0]).value("ok", true),
            verb + " from a refused client is answered with the refusal");
      Check(c.lines.Closed(), verb + " from a refused client closes the connection");
    }
  }
}

// A malformed line from a refused client gets the refusal too, not a parse
// error that keeps the connection open.
void TestMalformedLineFromARefusedClientIsRefused() {
  Gate gate = GateServing(kUserA);
  Connection c(gate, Interactive(kUserB, 2), LiveTunnel());
  const std::vector<std::string> out = c.lines.Take("{not json\n");
  Check(out.size() == 1 && nlohmann::json::parse(out[0]).value("error", "").starts_with("refused"),
        "a malformed line from a refused client is refused");
  Check(c.lines.Closed(), "and the connection closes");
}

// The controller's app, and the next user on an idle service, reach the
// handler with every verb, in order, split across reads however the pipe
// delivers them; the client is judged once, at its first request.
void TestTheControllerIsServedEveryVerb() {
  Gate gate = GateServing(kUserA);
  Connection c(gate, Interactive(kUserA, 1), LiveTunnel());
  std::string all;
  for (const std::string& verb : kAppVerbs) all += Line(verb);
  std::vector<std::string> out;
  for (size_t at = 0; at < all.size(); at += 7) {
    for (std::string& line : c.lines.Take(std::string_view(all).substr(at, 7))) {
      out.push_back(std::move(line));
    }
  }
  Check(c.handled == kAppVerbs, "every verb of the controller reached the handler, in order");
  Check(out.size() == kAppVerbs.size(), "every verb of the controller was answered");
  Check(!c.lines.Closed(), "the controller's connection stays open");
  Check(c.screens == static_cast<int>(kAppVerbs.size()), "every request passed the screen");

  Connection next(gate, Interactive(kUserB, 2), ServiceActivity{});
  next.lines.Take(Line(proto::msg::kHello) + Line(proto::msg::kStartTunnel));
  Check(next.handled.size() == 2, "the next user on an idle service is served");
  Check(gate.Controller() == kUserB, "and becomes the controller");
}

// A screen that cannot judge (it throws) refuses.
void TestAScreenThatThrowsRefuses() {
  std::vector<std::string> handled;
  PipeLines lines(
      [&](const nlohmann::json& request) {
        handled.push_back(proto::TypeOf(request));
        return nlohmann::json::object();
      },
      []() -> Admission { throw std::runtime_error("no token"); });
  const std::vector<std::string> out = lines.Take(Line(proto::msg::kStopTunnel));
  Check(handled.empty(), "a throwing screen lets nothing through");
  Check(out.size() == 1 && !nlohmann::json::parse(out[0]).value("ok", true),
        "a throwing screen answers with a refusal");
  Check(lines.Closed(), "a throwing screen closes the connection");
}

// No screen at all is no admission.
void TestNoScreenRefuses() {
  std::vector<std::string> handled;
  PipeLines lines(
      [&](const nlohmann::json& request) {
        handled.push_back(proto::TypeOf(request));
        return nlohmann::json::object();
      },
      nullptr);
  lines.Take(Line(proto::msg::kHello));
  Check(handled.empty() && lines.Closed(), "a connection with no screen is refused");
}

}  // namespace

int main() {
  TestTheProofOfConceptIsRefused();
  TestEveryVerbFromARefusedClientIsRefused();
  TestMalformedLineFromARefusedClientIsRefused();
  TestTheControllerIsServedEveryVerb();
  TestAScreenThatThrowsRefuses();
  TestNoScreenRefuses();
  std::cout << (gCases - gFailures) << "/" << gCases << " pipe line checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
