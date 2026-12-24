// The netsh fallback for the tunnel's resolvers (plan R6), as decisions over a
// process interface: which program runs, with which arguments, for how long, and
// what its answer means. NetworkConfig.cpp has the Windows half (NetshProcess).
//
// Pure C++ with no Windows header, so tools/tunnel-dns-fallback-tests.cpp runs it
// on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

namespace urnw::dnsfallback {

// How long one family's resolvers may take to write, every netsh run together. A
// start holds the tunnel's lock and the user's traffic meanwhile, so the bound is
// on the whole write and not on each run.
inline constexpr std::chrono::milliseconds kSetBudget{10000};

// How long the clear may take, both families together. It runs inside the network
// rollback, which StopBudget.h counts on finishing first, and the adapter's own
// teardown takes the resolvers with it if the clear gives up.
inline constexpr std::chrono::milliseconds kClearBudget{1000};

// netsh.exe by full path, or empty when the system directory is not known. The
// caller is a LocalSystem service: a bare "netsh.exe" would be looked up in the
// current directory, so with no path there is no fallback.
inline std::wstring NetshPath(const std::wstring& systemDirectory) {
  if (systemDirectory.empty()) return {};
  return systemDirectory + L"\\netsh.exe";
}

inline std::wstring CommandPrefix(const std::wstring& netsh, bool ipv6) {
  return L"\"" + netsh + L"\" interface " + (ipv6 ? L"ipv6" : L"ipv4") + L" ";
}

// The first resolver replaces the interface's list; each later one is added at
// its place in it.
inline std::wstring SetServerCommand(const std::wstring& netsh, bool ipv6, const std::wstring& alias,
                                     const std::wstring& address, std::size_t index) {
  if (index == 0) {
    return CommandPrefix(netsh, ipv6) + L"set dnsservers name=\"" + alias +
           L"\" source=static address=" + address + L" register=primary validate=no";
  }
  return CommandPrefix(netsh, ipv6) + L"add dnsservers name=\"" + alias + L"\" address=" + address +
         L" index=" + std::to_wstring(index + 1) + L" validate=no";
}

// The tunnel has no DHCP server, so source=dhcp leaves it with no resolver.
inline std::wstring ClearCommand(const std::wstring& netsh, bool ipv6, const std::wstring& alias) {
  return CommandPrefix(netsh, ipv6) + L"set dnsservers name=\"" + alias +
         L"\" source=dhcp validate=no";
}

// `Process` is one child at a time:
//   bool Start(const std::wstring& program, const std::wstring& commandLine);
//   bool Wait(std::chrono::milliseconds timeout);  // true once it exited
//   unsigned long ExitCode();
//   void Kill();
//   void Close();
//   std::chrono::milliseconds Now();               // a monotonic clock

// Runs `program` to its end or to `deadline`. True only when it exited 0 in time.
// One still running then is killed: left alone it could write the resolvers after
// the caller has moved on.
template <class Process>
bool Run(Process& process, const std::wstring& program, const std::wstring& commandLine,
         std::chrono::milliseconds deadline) {
  const std::chrono::milliseconds left = deadline - process.Now();
  if (program.empty() || left <= std::chrono::milliseconds::zero()) return false;
  if (!process.Start(program, commandLine)) return false;
  const bool exited = process.Wait(left);
  const bool ok = exited && process.ExitCode() == 0;
  if (!exited) process.Kill();
  process.Close();
  return ok;
}

// Writes one family's resolvers in order and returns how many were written, from
// the first. It stops at the first refusal. The first alone resolves every name,
// so only 0 leaves the tunnel without a resolver.
template <class Process>
std::size_t SetServers(Process& process, const std::wstring& netsh, bool ipv6, const std::wstring& alias,
                       const std::vector<std::wstring>& servers) {
  if (netsh.empty() || alias.empty()) return 0;
  const std::chrono::milliseconds deadline = process.Now() + kSetBudget;
  std::size_t written = 0;
  while (written < servers.size() &&
         Run(process, netsh, SetServerCommand(netsh, ipv6, alias, servers[written], written), deadline)) {
    ++written;
  }
  return written;
}

// Clears one family's resolvers by `deadline`, which the caller shares between the
// families (kClearBudget).
template <class Process>
bool ClearServers(Process& process, const std::wstring& netsh, bool ipv6, const std::wstring& alias,
                  std::chrono::milliseconds deadline) {
  if (netsh.empty() || alias.empty()) return false;
  return Run(process, netsh, ClearCommand(netsh, ipv6, alias), deadline);
}

}  // namespace urnw::dnsfallback
