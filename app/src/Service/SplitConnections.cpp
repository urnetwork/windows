// SPDX-License-Identifier: MPL-2.0
#include "SplitConnections.h"

// Same ordering discipline as FlowOwner.cpp: winsock2 before the IP helpers,
// ws2tcpip before iphlpapi.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#include <tlhelp32.h>

#include <map>
#include <set>

#include "Log.h"
#include "NetPolicy.h"
#include "Strings.h"

#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")

namespace urnw::split {
namespace {

// The file name of a path, folded (FoldPath).
std::string FoldedBaseName(std::string_view path) {
  const std::string folded = FoldPath(path);
  const size_t slash = folded.find_last_of('\\');
  return slash == std::string::npos ? folded : folded.substr(slash + 1);
}

// A process's full image path and creation time, or an empty path when it
// cannot be opened (a protected process, or one that has exited).
Process OpenProcessInfo(uint32_t pid, uint32_t parentPid) {
  Process p;
  p.pid = pid;
  p.parent_pid = parentPid;
  HANDLE h = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (!h) return p;
  wchar_t buf[MAX_PATH * 2];
  DWORD size = static_cast<DWORD>(std::size(buf));
  if (::QueryFullProcessImageNameW(h, 0, buf, &size)) p.image_path = Narrow(std::wstring_view(buf, size));
  FILETIME created{}, exited{}, kernel{}, user{};
  if (::GetProcessTimes(h, &created, &exited, &kernel, &user)) {
    p.created = (static_cast<uint64_t>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
  }
  ::CloseHandle(h);
  return p;
}

// The image path of `pid`, read once per call through `cache`.
const std::string& ImageOf(uint32_t pid, std::map<uint32_t, std::string>& cache) {
  auto it = cache.find(pid);
  if (it != cache.end()) return it->second;
  return cache.emplace(pid, OpenProcessInfo(pid, 0).image_path).first->second;
}

}  // namespace

std::vector<Process> ReadProcessTree(const Rules& rules) {
  std::vector<Process> out;
  if (rules.app_paths.empty() || IncludesNothing(rules)) return out;
  std::set<std::string> namedBaseNames;
  for (const auto& path : rules.app_paths) namedBaseNames.insert(FoldedBaseName(path));

  struct Entry {
    uint32_t pid;
    uint32_t parent;
    std::string baseName;
  };
  std::vector<Entry> entries;
  HANDLE snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snapshot == INVALID_HANDLE_VALUE) {
    LogWarn("split: the process table could not be read: {}", ::GetLastError());
    return out;
  }
  PROCESSENTRY32W pe{};
  pe.dwSize = sizeof(pe);
  for (BOOL ok = ::Process32FirstW(snapshot, &pe); ok; ok = ::Process32NextW(snapshot, &pe)) {
    entries.push_back({pe.th32ProcessID, pe.th32ParentProcessID, FoldPath(Narrow(pe.szExeFile))});
  }
  ::CloseHandle(snapshot);

  std::multimap<uint32_t, const Entry*> children;
  for (const auto& e : entries) children.emplace(e.parent, &e);
  // The named apps, by file name first and then by full path, and every
  // process under them by parent id; DescendantImages decides with the
  // creation times, which guard against a reused parent id.
  std::vector<const Entry*> frontier;
  std::set<uint32_t> visited;
  for (const auto& e : entries) {
    if (!namedBaseNames.contains(e.baseName)) continue;
    Process p = OpenProcessInfo(e.pid, e.parent);
    if (!Names(rules, p.image_path)) continue;
    visited.insert(e.pid);
    frontier.push_back(&e);
    out.push_back(std::move(p));
  }
  while (!frontier.empty()) {
    const Entry* parent = frontier.back();
    frontier.pop_back();
    const auto [begin, end] = children.equal_range(parent->pid);
    for (auto it = begin; it != end; ++it) {
      const Entry* child = it->second;
      if (child->pid == parent->pid || !visited.insert(child->pid).second) continue;
      out.push_back(OpenProcessInfo(child->pid, child->parent));
      frontier.push_back(child);
    }
  }
  return out;
}

std::string SystemRoot() {
  wchar_t buf[MAX_PATH];
  const UINT n = ::GetWindowsDirectoryW(buf, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) return {};
  return Narrow(std::wstring_view(buf, n));
}

std::vector<Connection> ReadTcpConnectionsV4(const std::string& tunAddressV4) {
  std::vector<Connection> out;
  IN_ADDR tun{};
  const bool haveTun = !tunAddressV4.empty() && ::inet_pton(AF_INET, tunAddressV4.c_str(), &tun) == 1;
  std::vector<uint8_t> buf(64 * 1024);
  DWORD size = static_cast<DWORD>(buf.size());
  DWORD err = ::GetExtendedTcpTable(buf.data(), &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_CONNECTIONS, 0);
  for (int attempt = 0; err == ERROR_INSUFFICIENT_BUFFER && attempt < 3; ++attempt) {
    buf.resize(size);
    err = ::GetExtendedTcpTable(buf.data(), &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_CONNECTIONS, 0);
  }
  if (err != NO_ERROR) {
    LogWarn("split: the TCP connection table could not be read: {}", err);
    return out;
  }
  const auto* table = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(buf.data());
  std::map<uint32_t, std::string> images;
  for (DWORD i = 0; i < table->dwNumEntries; ++i) {
    const MIB_TCPROW_OWNER_PID& row = table->table[i];
    if (row.dwOwningPid == 0 || row.dwState == MIB_TCP_STATE_LISTEN) continue;
    Connection c;
    c.pid = row.dwOwningPid;
    c.image_path = ImageOf(row.dwOwningPid, images);
    c.local = ::ntohl(row.dwLocalAddr);
    c.remote = ::ntohl(row.dwRemoteAddr);
    c.local_port = ::ntohs(static_cast<u_short>(row.dwLocalPort));
    c.remote_port = ::ntohs(static_cast<u_short>(row.dwRemotePort));
    c.on_tun = haveTun && row.dwLocalAddr == tun.S_un.S_addr;
    c.local_destination = (c.remote >> 24) == 127 || net::IsLocalBypassV4(c.remote);
    out.push_back(std::move(c));
  }
  return out;
}

int ResetConnections(const std::vector<Connection>& connections, const std::vector<size_t>& which) {
  int reset = 0;
  for (size_t index : which) {
    if (index >= connections.size()) continue;
    const Connection& c = connections[index];
    MIB_TCPROW row{};
    row.dwState = MIB_TCP_STATE_DELETE_TCB;
    row.dwLocalAddr = ::htonl(c.local);
    row.dwLocalPort = ::htons(c.local_port);
    row.dwRemoteAddr = ::htonl(c.remote);
    row.dwRemotePort = ::htons(c.remote_port);
    const DWORD err = ::SetTcpEntry(&row);
    if (err == NO_ERROR) {
      ++reset;
    } else {
      LogWarn("split: could not reset a connection of pid {} ({}): {}", c.pid, c.image_path, err);
    }
  }
  return reset;
}

}  // namespace urnw::split
