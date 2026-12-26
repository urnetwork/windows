// A session that runs on another device or in an enclave (T2, T9), whole: what this
// computer holds of it and what comes while it is watched, as in a run of its own. The
// session goes on where it is, also once this page is closed.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>

#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

// What opens it: the harness's key with the agent there and its run, either of which may
// be "" where the other is known, and how the person knows the two.
struct RemoteSession {
  std::string harnessKey;
  std::string agentId;
  std::string runId;
  std::string harnessName;
  std::string label;
};
Route RouteOf(const RemoteSession& session);
// The session of a route that RouteOf made, with nothing in it for any other.
RemoteSession RemoteSessionOf(const Route& route);

// Why another device that a page works through can't be followed, by its name: an id of the
// sdk's SidecarThreadLink*. "" for none.
kit::hstring ThreadLinkWords(const std::string& errorId, const std::string& device);

// The route, and the previews.
void AddRemoteSession(Areas& areas);

}  // namespace urnw::sidecar::bot
