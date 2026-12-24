// The Windows halves of the split rules' upkeep (SplitRules.h, which holds
// every decision): the process tree under the apps the rules name, the IPv4
// TCP connection table a change of the rules is checked against, and the reset
// that moves a connection to its new path.
//
// IPv6 TCP and every UDP socket have no reset on Windows (SetTcpEntry takes
// IPv4 TCP only): such a socket keeps its old path until its program opens a
// new one. Where the firewall no longer permits that path it is held there,
// which a program sees as a stalled connection rather than a refused one.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <string>
#include <vector>

#include "SplitRules.h"

namespace urnw::split {

// How often the service reads the process tree under the named apps while a
// policy is in force, for children started since (TunnelController::
// RunSplitWatch).
inline constexpr std::chrono::milliseconds kSplitWatchInterval{2000};

// The processes the rules name, by image, and every running process that
// descends from one by parent id, each with its full image path and creation
// time. Only those are opened, so the read costs a process table snapshot
// and a handful of opens. Empty when the rules name no app.
std::vector<Process> ReadProcessTree(const Rules& rules);

// The Windows directory (%SystemRoot%), whose images are never added as a
// named app's children (DescendantImages). Empty when it cannot be read.
std::string SystemRoot();

// The open IPv4 TCP connections, each with its program's image path and its
// path: through the tun when its local address is `tunAddressV4` (dotted;
// empty for no tunnel), and whether its destination is loopback or a local
// network the routes always leave to the LAN.
std::vector<Connection> ReadTcpConnectionsV4(const std::string& tunAddressV4);

// Reset the connections at `which` (indices into `connections`): the program
// sees the connection reset and opens a new one, which takes its new path.
// Returns how many were reset.
int ResetConnections(const std::vector<Connection>& connections, const std::vector<size_t>& which);

}  // namespace urnw::split
