// The Windows half of the flow-owner lookup (FlowOwner.h): the connection
// tables and the processes as SystemFlowTables reads them, and the parse of
// the sdk's text addresses. Every decision is the header's.
//
// SPDX-License-Identifier: MPL-2.0
#include "FlowOwner.h"

// Same ordering discipline as EgressMonitor.h/NetworkConfig.cpp: winsock2
// before the IP helpers, and ws2tcpip before iphlpapi so iphlpapi's IPv6
// table types see ws2ipdef's types already declared.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

#include <atomic>

#include "Log.h"
#include "Strings.h"

namespace urnw {
namespace {

// Parse a textual address into FlowKey's 16-byte form. v4 addresses land in
// the first 4 bytes with the rest left zero, matching how CollectTcp/CollectUdp
// place a DWORD address, so a key from the wire and a key from the tables
// compare equal byte for byte.
bool ParseAddr(const std::string& text, int64_t version, std::array<uint8_t, 16>& out) {
  out.fill(0);
  if (text.empty()) return false;
  if (version == 6) {
    return ::inet_pton(AF_INET6, text.c_str(), out.data()) == 1;
  }
  in_addr a4{};
  if (::inet_pton(AF_INET, text.c_str(), &a4) != 1) return false;
  std::memcpy(out.data(), &a4, sizeof(a4));
  return true;
}

// GetExtendedTcpTable/GetExtendedUdpTable size their own buffer: guess, then
// resize on ERROR_INSUFFICIENT_BUFFER, a few times, since the table can grow
// between the sizing call and the fetch on a busy machine.
template <class Fn>
DWORD FetchTable(std::vector<uint8_t>& buf, Fn&& fetch) {
  DWORD size = static_cast<DWORD>(buf.size());
  DWORD err = fetch(buf.data(), &size);
  for (int attempt = 0; err == ERROR_INSUFFICIENT_BUFFER && attempt < 3; ++attempt) {
    buf.resize(size);
    err = fetch(buf.data(), &size);
  }
  return err;
}

// Every TCP row of one family, SYN_SENT included (TCP_TABLE_OWNER_PID_ALL):
// a connection is in the table before its SYN leaves, which is what the
// lookup's ordering rests on.
void CollectTcp(int addressFamily, std::vector<uint8_t>& buf, std::vector<FlowRow>& out) {
  const DWORD err = FetchTable(buf, [&](void* p, DWORD* size) {
    return ::GetExtendedTcpTable(p, size, /*bOrder=*/FALSE, addressFamily,
                                 TCP_TABLE_OWNER_PID_ALL, 0);
  });
  if (err != NO_ERROR) {
    LogWarn("flowowner: GetExtendedTcpTable({}) failed: {}",
            addressFamily == AF_INET ? "v4" : "v6", err);
    return;
  }
  if (addressFamily == AF_INET) {
    const auto* table = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(buf.data());
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
      const auto& row = table->table[i];
      FlowRow flow;
      flow.key.version = FlowIpVersion::V4;
      flow.key.protocol = kFlowProtocolTcp;
      std::memcpy(flow.key.sourceAddr.data(), &row.dwLocalAddr, sizeof(row.dwLocalAddr));
      flow.key.sourcePort = ntohs(static_cast<u_short>(row.dwLocalPort));
      std::memcpy(flow.key.destAddr.data(), &row.dwRemoteAddr, sizeof(row.dwRemoteAddr));
      flow.key.destPort = ntohs(static_cast<u_short>(row.dwRemotePort));
      flow.pid = row.dwOwningPid;
      out.push_back(flow);
    }
  } else {
    const auto* table = reinterpret_cast<const MIB_TCP6TABLE_OWNER_PID*>(buf.data());
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
      const auto& row = table->table[i];
      FlowRow flow;
      flow.key.version = FlowIpVersion::V6;
      flow.key.protocol = kFlowProtocolTcp;
      std::memcpy(flow.key.sourceAddr.data(), row.ucLocalAddr, sizeof(row.ucLocalAddr));
      flow.key.sourcePort = ntohs(static_cast<u_short>(row.dwLocalPort));
      std::memcpy(flow.key.destAddr.data(), row.ucRemoteAddr, sizeof(row.ucRemoteAddr));
      flow.key.destPort = ntohs(static_cast<u_short>(row.dwRemotePort));
      flow.pid = row.dwOwningPid;
      out.push_back(flow);
    }
  }
}

// Every bound UDP socket of one family. The table has the local endpoint only
// (0.0.0.0 or [::] for a socket bound to every address); FlowIndex matches a
// flow to it by its source.
void CollectUdp(int addressFamily, std::vector<uint8_t>& buf, std::vector<FlowRow>& out) {
  const DWORD err = FetchTable(buf, [&](void* p, DWORD* size) {
    return ::GetExtendedUdpTable(p, size, /*bOrder=*/FALSE, addressFamily,
                                 UDP_TABLE_OWNER_PID, 0);
  });
  if (err != NO_ERROR) {
    LogWarn("flowowner: GetExtendedUdpTable({}) failed: {}",
            addressFamily == AF_INET ? "v4" : "v6", err);
    return;
  }
  if (addressFamily == AF_INET) {
    const auto* table = reinterpret_cast<const MIB_UDPTABLE_OWNER_PID*>(buf.data());
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
      const auto& row = table->table[i];
      FlowRow flow;
      flow.key.version = FlowIpVersion::V4;
      flow.key.protocol = kFlowProtocolUdp;
      std::memcpy(flow.key.sourceAddr.data(), &row.dwLocalAddr, sizeof(row.dwLocalAddr));
      flow.key.sourcePort = ntohs(static_cast<u_short>(row.dwLocalPort));
      flow.pid = row.dwOwningPid;
      out.push_back(flow);
    }
  } else {
    const auto* table = reinterpret_cast<const MIB_UDP6TABLE_OWNER_PID*>(buf.data());
    for (DWORD i = 0; i < table->dwNumEntries; ++i) {
      const auto& row = table->table[i];
      FlowRow flow;
      flow.key.version = FlowIpVersion::V6;
      flow.key.protocol = kFlowProtocolUdp;
      std::memcpy(flow.key.sourceAddr.data(), row.ucLocalAddr, sizeof(row.ucLocalAddr));
      flow.key.sourcePort = ntohs(static_cast<u_short>(row.dwLocalPort));
      flow.pid = row.dwOwningPid;
      out.push_back(flow);
    }
  }
}

// The tables and processes of this machine. Stateless, so any number of
// lookups may share it.
class SystemTables final : public FlowTableSource {
 public:
  void CollectRows(std::vector<FlowRow>& rows) override {
    std::vector<uint8_t> buf(1 << 15);
    CollectTcp(AF_INET, buf, rows);
    CollectTcp(AF_INET6, buf, rows);
    CollectUdp(AF_INET, buf, rows);
    CollectUdp(AF_INET6, buf, rows);
    static std::atomic<bool> warned{false};
    if (FlowOwner::kMaxFlows < rows.size() && !warned.exchange(true)) {
      LogWarn("flowowner: the tables hold {} rows, more than the {} a read keeps; the "
              "rest answer no app (logged once)",
              rows.size(), FlowOwner::kMaxFlows);
    }
  }

  bool ReadProcess(uint32_t pid, bool withImage, FlowProcess& process) override {
    // QUERY_LIMITED_INFORMATION is enough for GetProcessTimes and
    // QueryFullProcessImageNameW, and is granted on protected processes too.
    HANDLE h = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;  // exited since the read, or denied
    FILETIME created{}, exited{}, kernel{}, user{};
    bool ok = ::GetProcessTimes(h, &created, &exited, &kernel, &user) != FALSE;
    if (ok) {
      process.createdTime =
          (static_cast<uint64_t>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
    }
    if (ok && withImage) {
      // the longest path the API returns, so a long-path install still
      // matches its rule
      std::wstring image(32768, L'\0');
      DWORD len = static_cast<DWORD>(image.size());
      ok = ::QueryFullProcessImageNameW(h, 0, image.data(), &len) != FALSE;
      if (ok) process.imagePath = Narrow(std::wstring_view(image.data(), len));
    }
    ::CloseHandle(h);
    return ok;
  }
};

}  // namespace

FlowTableSource& SystemFlowTables() {
  // never destroyed: a lookup's worker may outlive static destruction's order
  static SystemTables* tables = new SystemTables();
  return *tables;
}

std::string FlowOwner::Lookup(int64_t version, int64_t protocol, const std::string& sourceIp,
                              int64_t sourcePort, const std::string& destIp,
                              int64_t destPort) {
  // nothing pinned: no answer, and not even the parse below
  if (!HasPinnedApps()) return {};
  FlowKey key;
  key.version = version == 6 ? FlowIpVersion::V6 : FlowIpVersion::V4;
  key.protocol = protocol;
  if (!ParseAddr(sourceIp, version, key.sourceAddr)) return {};
  key.sourcePort = sourcePort;
  if (!ParseAddr(destIp, version, key.destAddr)) return {};
  key.destPort = destPort;
  return LookupKey(key);
}

}  // namespace urnw
