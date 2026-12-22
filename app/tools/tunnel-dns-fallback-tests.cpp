// Executable spec for the netsh fallback of the tunnel's resolvers (Service/
// TunnelDnsFallback.h): it starts netsh by its full path or not at all, a run that
// does not end is killed, every run of one write shares one budget, and the first
// resolver alone counts as resolving. Runs against the SAME header the service
// compiles, on any C++20 host.
//
//   c++ -std=c++20 -I ../src/Service tunnel-dns-fallback-tests.cpp -o /tmp/tunnel-dns-fallback-tests && /tmp/tunnel-dns-fallback-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <chrono>
#include <iostream>
#include <string>
#include <vector>

#include "TunnelDnsFallback.h"

using namespace std::chrono_literals;
namespace dnsfallback = urnw::dnsfallback;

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

// A netsh whose runs each take `runtime` and exit with `exitCode`.
struct FakeProcess {
  std::chrono::milliseconds runtime{100};
  unsigned long exitCode = 0;
  std::size_t failFrom = 1000;  // the run (from 0) that starts exiting 1
  std::chrono::milliseconds now{5000};
  std::vector<std::wstring> programs;
  std::vector<std::wstring> commands;
  int killed = 0;
  int closed = 0;

  bool Start(const std::wstring& program, const std::wstring& commandLine) {
    programs.push_back(program);
    commands.push_back(commandLine);
    return true;
  }
  bool Wait(std::chrono::milliseconds timeout) {
    const bool exited = runtime <= timeout;
    now += exited ? runtime : timeout;
    return exited;
  }
  unsigned long ExitCode() { return failFrom < commands.size() ? 1 : exitCode; }
  void Kill() { ++killed; }
  void Close() { ++closed; }
  std::chrono::milliseconds Now() { return now; }
};

const std::wstring kNetsh = L"C:\\Windows\\System32\\netsh.exe";
const std::wstring kAlias = L"Example Tunnel";
const std::vector<std::wstring> kServers = {L"192.0.2.1", L"192.0.2.2", L"192.0.2.3"};

void NoSystemDirectoryStartsNothing() {
  Check(dnsfallback::NetshPath(L"C:\\Windows\\System32") == kNetsh, "netsh by its full path");
  Check(dnsfallback::NetshPath(L"").empty(), "no system directory, no path");
  FakeProcess process;
  const std::wstring none = dnsfallback::NetshPath(L"");
  Check(dnsfallback::SetServers(process, none, false, kAlias, kServers) == 0, "no path writes nothing");
  Check(!dnsfallback::ClearServers(process, none, false, kAlias, process.Now() + 1s), "no path clears nothing");
  Check(process.programs.empty(), "no path starts no program");
}

void EveryServerIsWrittenInOrder() {
  FakeProcess process;
  Check(dnsfallback::SetServers(process, kNetsh, false, kAlias, kServers) == 3, "three resolvers written");
  Check(process.commands.size() == 3 && process.closed == 3 && process.killed == 0, "three runs, each closed");
  Check(process.commands[0] ==
            L"\"C:\\Windows\\System32\\netsh.exe\" interface ipv4 set dnsservers name=\"Example Tunnel\" "
            L"source=static address=192.0.2.1 register=primary validate=no",
        "the first replaces the list");
  Check(process.commands[2] ==
            L"\"C:\\Windows\\System32\\netsh.exe\" interface ipv4 add dnsservers name=\"Example Tunnel\" "
            L"address=192.0.2.3 index=3 validate=no",
        "a later one is added at its place");
  for (const auto& program : process.programs) Check(program == kNetsh, "the program is the full path");
}

void ARunThatDoesNotEndIsKilled() {
  FakeProcess process;
  process.runtime = 1h;
  const auto start = process.Now();
  Check(dnsfallback::SetServers(process, kNetsh, true, kAlias, kServers) == 0, "a hung write is not a write");
  Check(process.killed == 1 && process.closed == 1, "the hung run is killed, then closed");
  Check(process.commands.size() == 1, "nothing runs after it");
  Check(process.Now() - start == dnsfallback::kSetBudget, "it had the whole budget");
}

void TheRunsShareOneBudget() {
  FakeProcess process;
  process.runtime = 4s;
  const auto start = process.Now();
  Check(dnsfallback::SetServers(process, kNetsh, false, kAlias, kServers) == 2, "two runs fit");
  Check(process.Now() - start == dnsfallback::kSetBudget, "the third ends at the budget");
  Check(process.killed == 1, "and is killed");
}

void TheFamiliesShareTheClearBudget() {
  FakeProcess process;
  process.runtime = 1h;
  const auto start = process.Now();
  const auto deadline = start + dnsfallback::kClearBudget;
  Check(!dnsfallback::ClearServers(process, kNetsh, false, kAlias, deadline), "the IPv4 clear hangs");
  Check(!dnsfallback::ClearServers(process, kNetsh, true, kAlias, deadline), "no time is left for IPv6");
  Check(process.commands.size() == 1 && process.killed == 1, "one run, killed");
  Check(process.Now() - start == dnsfallback::kClearBudget, "both together take one budget");
}

void ARefusalKeepsWhatWasWritten() {
  FakeProcess process;
  process.failFrom = 1;
  Check(dnsfallback::SetServers(process, kNetsh, false, kAlias, kServers) == 1, "the first stays written");
  Check(process.commands.size() == 2, "nothing runs after the refusal");
  FakeProcess refused;
  refused.exitCode = 1;
  Check(dnsfallback::SetServers(refused, kNetsh, false, kAlias, kServers) == 0, "a refused first writes none");
  Check(refused.killed == 0, "a run that ended is not killed");
}

}  // namespace

int main() {
  NoSystemDirectoryStartsNothing();
  EveryServerIsWrittenInOrder();
  ARunThatDoesNotEndIsKilled();
  TheRunsShareOneBudget();
  TheFamiliesShareTheClearBudget();
  ARefusalKeepsWhatWasWritten();
  std::cout << "tunnel dns fallback: " << gCases << " checks, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
