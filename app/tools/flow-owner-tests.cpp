// Executable spec for the flow-owner lookup (Service/FlowOwner.h), run with the
// real worker thread over a scripted FlowTableSource:
//   * it names the PINNED app that owns a flow, as its rule names it, nothing
//     for any other owner, and with no app pinned it answers nothing and reads
//     nothing (the seam's contract: sdk reliability_controls.go
//     FlowOwnerLookup, connect ip_remote_multi_client.go SetFlowOwnerLookup);
//   * it is right at a flow's first packet: a flow opened after the newest
//     read is answered from a read that starts after the lookup asks. connect
//     asks once per flow and keeps the answer, and before, a lookup answered
//     from a read up to a second old and "" on a miss, so nearly every new TCP
//     flow of a pinned app was left unpinned (SPLIT-WIN, 2026-12-21);
//   * a UDP socket bound to every address, a dual-stack socket and a v4-mapped
//     row answer their flows; a pid the OS gave to another process is named
//     again; a read that overruns the max wait answers no app.
// tests/split_rules_test.go builds and runs it, with negative controls that
// rewrite a copy of the header to the old behavior.
//
// SPDX-License-Identifier: MPL-2.0

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "FlowOwner.h"

namespace urnw {

// ThreadGuard.cpp needs Windows; the worker's guard does nothing here.
void ArmThreadGuard(const char*) {}
namespace detail {
[[noreturn]] void ReportGuardedThreadFailure(const char* threadName, const char* what) {
  std::cerr << "thread " << threadName << " failed: " << (what ? what : "unknown") << std::endl;
  std::abort();
}
}  // namespace detail

}  // namespace urnw

using namespace urnw;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << std::endl;
  }
}

// The OS as the test scripts it: the rows the tables hold, the process behind
// each pid, and a gate that holds a read until the test opens it.
class ScriptedTables final : public FlowTableSource {
 public:
  void CollectRows(std::vector<FlowRow>& rows) override {
    std::unique_lock<std::mutex> lock(mutex_);
    gateChanged_.wait(lock, [this] { return gateOpen_; });
    ++reads_;
    rows.insert(rows.end(), rows_.begin(), rows_.end());
  }

  bool ReadProcess(uint32_t pid, bool withImage, FlowProcess& process) override {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = processes_.find(pid);
    if (it == processes_.end()) return false;
    process.createdTime = it->second.createdTime;
    if (withImage) {
      ++imageReads_;
      process.imagePath = it->second.imagePath;
    }
    return true;
  }

  // A socket opens: its row is in the tables from now on.
  void Open(const FlowKey& key, uint32_t pid) {
    std::lock_guard<std::mutex> lock(mutex_);
    rows_.push_back(FlowRow{key, pid});
  }
  void Run(uint32_t pid, const std::string& image, uint64_t createdTime) {
    std::lock_guard<std::mutex> lock(mutex_);
    processes_[pid] = FlowProcess{image, createdTime};
  }
  void SetGate(bool open) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      gateOpen_ = open;
    }
    gateChanged_.notify_all();
  }
  int Reads() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return reads_;
  }
  int ImageReads() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return imageReads_;
  }

 private:
  mutable std::mutex mutex_;
  std::condition_variable gateChanged_;
  bool gateOpen_ = true;
  int reads_ = 0;
  int imageReads_ = 0;
  std::vector<FlowRow> rows_;
  std::map<uint32_t, FlowProcess> processes_;
};

// A clock the test moves.
struct TestClock {
  std::atomic<int64_t> millis{0};
  std::chrono::steady_clock::time_point Now() const {
    return std::chrono::steady_clock::time_point{} + std::chrono::hours(1) +
           std::chrono::milliseconds(millis.load());
  }
};

std::array<uint8_t, 16> V4(uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
  return {a, b, c, d};
}

std::array<uint8_t, 16> V4Mapped(uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
  return {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, a, b, c, d};
}

// A flow as the sdk asks about it: from the tun's address (169.254.2.1).
FlowKey Flow(int64_t protocol, int64_t sourcePort, uint8_t destLast, int64_t destPort) {
  FlowKey key;
  key.version = FlowIpVersion::V4;
  key.protocol = protocol;
  key.sourceAddr = V4(169, 254, 2, 1);
  key.sourcePort = sourcePort;
  key.destAddr = V4(192, 0, 2, destLast);
  key.destPort = destPort;
  return key;
}

// A UDP socket's row: its local endpoint only.
FlowKey UdpSocket(FlowIpVersion version, std::array<uint8_t, 16> local, int64_t port) {
  FlowKey key;
  key.version = version;
  key.protocol = kFlowProtocolUdp;
  key.sourceAddr = local;
  key.sourcePort = port;
  return key;
}

}  // namespace

int main() {
  const std::string pinnedRule = "C:\\Program Files\\Example Games\\Game.exe";
  const std::string gameImage = "C:\\PROGRAM FILES\\EXAMPLE GAMES\\GAME.EXE";
  const std::string mailImage = "C:\\Program Files\\Example Mail\\mail.exe";
  const uint32_t gamePid = 10;
  const uint32_t mailPid = 20;

  ScriptedTables tables;
  TestClock clock;
  // a long max wait: a loaded host must not turn a slow worker into a miss
  FlowOwner owner(tables, [&clock] { return clock.Now(); }, std::chrono::seconds(30));
  owner.Start();
  tables.Run(gamePid, gameImage, 1000);
  tables.Run(mailPid, mailImage, 2000);
  const FlowKey mailFlow = Flow(kFlowProtocolTcp, 50002, 2, 443);
  tables.Open(mailFlow, mailPid);

  std::cout << "nothing pinned\n";
  Check(!owner.HasPinnedApps(), "a new lookup has no pinned app");
  Check(owner.LookupKey(mailFlow).empty() && owner.LookupKey(Flow(kFlowProtocolTcp, 50003, 3, 443)).empty(),
        "with no app pinned every flow is answered with no app, so connect pins nothing");
  Check(tables.Reads() == 0 && owner.GetStats().lookups == 0,
        "with no app pinned no lookup reads the tables: no attribution work at all");

  std::cout << "a pinned app opens connections after the newest read\n";
  owner.SetPinnedApps({pinnedRule});
  Check(owner.HasPinnedApps(), "the pinned set is kept");
  Check(owner.LookupKey(mailFlow).empty(), "a flow of an app that is not pinned is answered with no app");
  Check(tables.Reads() == 1, "that first lookup read the tables once");
  // the game connects now: its TCB is in the table before its SYN reaches the
  // tun, and the lookup is asked at that SYN
  const FlowKey gameFlow = Flow(kFlowProtocolTcp, 50001, 1, 443);
  const FlowKey gameFlow2 = Flow(kFlowProtocolTcp, 50004, 4, 443);
  tables.Open(gameFlow, gamePid);
  tables.Open(gameFlow2, gamePid);
  Check(owner.LookupKey(gameFlow) == pinnedRule,
        "a flow opened after the newest read is answered at its first packet with the pinned app, "
        "as its rule names it (a read that starts after the lookup asks)");
  Check(tables.Reads() == 2, "that answer took one new read");
  Check(owner.LookupKey(gameFlow2) == pinnedRule && tables.Reads() == 2,
        "the burst's other flow, already in that read, is answered without another read");

  std::cout << "the fresh window\n";
  clock.millis += (FlowOwner::kFreshFor + std::chrono::milliseconds(1)).count();
  Check(owner.LookupKey(gameFlow2) == pinnedRule && tables.Reads() == 3,
        "past the fresh window a flow the last read had is read again");

  std::cout << "UDP and dual-stack sockets\n";
  tables.Open(UdpSocket(FlowIpVersion::V4, V4(0, 0, 0, 0), 50010), gamePid);
  Check(owner.LookupKey(Flow(kFlowProtocolUdp, 50010, 7, 3478)) == pinnedRule,
        "a UDP socket bound to every address (0.0.0.0) answers its flows from the tun's address");
  tables.Open(UdpSocket(FlowIpVersion::V6, {}, 50011), gamePid);
  Check(owner.LookupKey(Flow(kFlowProtocolUdp, 50011, 8, 3478)) == pinnedRule,
        "a dual-stack UDP socket bound to [::] answers its IPv4 flows");
  tables.Open(UdpSocket(FlowIpVersion::V4, V4(169, 254, 2, 1), 50013), gamePid);
  Check(owner.LookupKey(Flow(kFlowProtocolUdp, 50013, 9, 53)) == pinnedRule,
        "a UDP socket bound to the tun's address answers its flows");
  FlowKey mappedRow;
  mappedRow.version = FlowIpVersion::V6;
  mappedRow.protocol = kFlowProtocolTcp;
  mappedRow.sourceAddr = V4Mapped(169, 254, 2, 1);
  mappedRow.sourcePort = 50014;
  mappedRow.destAddr = V4Mapped(192, 0, 2, 10);
  mappedRow.destPort = 443;
  tables.Open(mappedRow, gamePid);
  Check(owner.LookupKey(Flow(kFlowProtocolTcp, 50014, 10, 443)) == pinnedRule,
        "a dual-stack TCP socket's v4-mapped row answers its IPv4 flow");
  tables.Open(UdpSocket(FlowIpVersion::V4, V4(0, 0, 0, 0), 50012), gamePid);
  tables.Open(UdpSocket(FlowIpVersion::V4, V4(0, 0, 0, 0), 50012), mailPid);
  Check(owner.LookupKey(Flow(kFlowProtocolUdp, 50012, 11, 3478)).empty(),
        "a UDP port two processes share names no owner, so no pin");
  Check(owner.LookupKey(Flow(1, 0, 12, 0)).empty(), "a flow that is neither TCP nor UDP is answered with no app");

  std::cout << "a socket that is gone, and a reused pid\n";
  const uint64_t timeoutsBefore = owner.GetStats().timeouts;
  Check(owner.LookupKey(Flow(kFlowProtocolTcp, 50020, 20, 443)).empty() &&
            owner.GetStats().timeouts == timeoutsBefore,
        "a flow whose socket is in no read is answered with no app once a read is done");
  // the game exits and the OS gives its pid to the mail app
  tables.Run(gamePid, mailImage, 3000);
  const int imageReadsBefore = tables.ImageReads();
  const FlowKey reusedPidFlow = Flow(kFlowProtocolTcp, 50021, 21, 443);
  tables.Open(reusedPidFlow, gamePid);
  Check(owner.LookupKey(reusedPidFlow).empty(),
        "a pid the OS gave to another process is named again, not taken for the pinned app");
  Check(tables.ImageReads() == imageReadsBefore + 1, "the new process's image was read once");

  std::cout << "the max wait\n";
  {
    ScriptedTables slow;
    slow.Run(gamePid, gameImage, 1000);
    FlowOwner bounded(slow, std::chrono::steady_clock::now, std::chrono::milliseconds(50));
    bounded.SetPinnedApps({pinnedRule});
    bounded.Start();
    slow.SetGate(false);
    slow.Open(gameFlow, gamePid);
    const auto started = std::chrono::steady_clock::now();
    const std::string answer = bounded.LookupKey(gameFlow);
    const auto held = std::chrono::steady_clock::now() - started;
    slow.SetGate(true);
    Check(answer.empty() && bounded.GetStats().timeouts == 1,
          "a read that does not finish within the max wait answers no app, so the flow is placed "
          "as an unpinned one");
    Check(held < std::chrono::seconds(5), "the lookup returned at the max wait, not when the read finished");
    bounded.Stop();
  }

  std::cout << "unpinned again\n";
  owner.SetPinnedApps({});
  const int readsBefore = tables.Reads();
  Check(!owner.HasPinnedApps() && owner.LookupKey(Flow(kFlowProtocolTcp, 50030, 30, 443)).empty() &&
            tables.Reads() == readsBefore,
        "an emptied set answers no app again and reads nothing");
  owner.Stop();

  std::cout << gCases << " cases, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
