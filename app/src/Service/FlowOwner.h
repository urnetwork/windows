// Per-flow app attribution — "which program owns this connection" — feeding
// the SDK's FlowOwnerLookup seam (sdk reliability_controls.go FlowOwnerLookup;
// hpp `DeviceLocal::setFlowOwnerLookup`), which is what holds a pinned app's
// flows to one exit (connect's `app:<id>` affinity group).
//
// THE LOOKUP ANSWERS ONLY FOR A PINNED APP. The seam's contract (sdk
// reliability_controls.go FlowOwnerLookup; connect ip_remote_multi_client.go,
// SetFlowOwnerLookup) is "the PINNED app that owns this flow, or none", and the
// platform installs it only while at least one app is pinned, as Android does
// (MainService.applyPinnedAppLookup). connect treats any answer as a pin. This
// class answers with the pinned app's own id (the rule's, so connect's group is
// the one every platform names), "" for any other owner, and does no work at
// all while nothing is pinned (SetPinnedApps); TunnelController installs it
// only while an app is pinned.
//
// ---------------------------------------------------------------------------
// THE ANSWER MUST BE RIGHT AT THE FLOW'S FIRST PACKET
//
// connect asks once per new flow, at its first packet, and keeps the answer
// for the flow's life, "" included (ip_remote_multi_client.go flowOwnerAppId).
// This class used to answer only from a read of the OS connection tables made
// about once a second, and "" on a miss, so every flow opened since the last
// read was unpinned for good: nearly every new TCP flow, since the SYN reaches
// the tun microseconds after connect() (SPLIT-WIN, 2026-12-21). Reading more
// often only narrows that race; any interval loses it.
//
// The order the OS keeps closes it instead. A TCP connection is in the TCP
// table (SYN_SENT) before its SYN leaves, and a UDP socket is bound (at its
// first send at the latest) before its first datagram. So a read that STARTS
// AFTER the flow's first packet reached the sdk names the flow's owner, unless
// its socket has already closed. A lookup the newest read cannot answer asks
// the worker for a read that starts after the ask and waits for it, up to
// kMaxWait. One read answers every lookup that asked before it started, so a
// burst of new flows costs one read, not one each.
//
// The wait runs on the sdk's packet path (the pump's thread, through cgo),
// which connect's contract allows: Android blocks there on one binder call.
// A read takes about a millisecond, happens only for a flow the newest read
// does not know and only while an app is pinned, and kMaxWait bounds it. A
// lookup that runs out of time answers no app, and its flow takes an exit as
// any unpinned flow does: a missed pin never leaks a flow out of the tunnel.
//
// A read's answers stand for kFreshFor, so the other flows of a burst are
// answered at once. Past that a flow is read again: a TCP 4-tuple or a UDP
// port can be reused by another process, and so can a pid, which is why a
// process is checked against its creation time before its image is trusted.
//
// ---------------------------------------------------------------------------
// WHAT IS PURE AND WHAT IS NOT
//
// Everything here is pure C++ over a FlowTableSource: the index, the reads'
// ordering, the waits, the process check and the answer, so
// app/tools/flow-owner-tests.cpp drives the real worker with a scripted
// source. FlowOwner.cpp holds the Windows source (GetExtendedTcpTable/
// GetExtendedUdpTable, OpenProcess) and the parse of the sdk's text addresses.
//
// WHY THE KEY IS BINARY, NOT THE WIRE'S TEXT: the sdk hands the lookup Go's
// net.IP.String() text, and nothing promises that matches how the tables'
// addresses would print. Both sides are compared in FlowKey's 16-byte form.
//
// Thread safety: every public method may be called from any thread. mutex_
// guards the reads' state and is never held across a source call; pinnedMutex_
// is a leaf, taken under mutex_ or alone.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iterator>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "SplitRules.h"
#include "ThreadGuard.h"

namespace urnw {

// Only the two values the SDK ever passes for `version`; anything else is
// read as V4 (see FlowOwner::Lookup) rather than rejected outright.
enum class FlowIpVersion : int64_t { V4 = 4, V6 = 6 };

inline constexpr int64_t kFlowProtocolTcp = 6;   // IPPROTO_TCP
inline constexpr int64_t kFlowProtocolUdp = 17;  // IPPROTO_UDP

// A flow's 5-tuple, in the binary form described above. For a table row the
// source is the socket's local endpoint; a UDP row has no destination (zero).
struct FlowKey {
  FlowIpVersion version = FlowIpVersion::V4;
  int64_t protocol = 0;
  std::array<uint8_t, 16> sourceAddr{};  // v4 lives in the first 4 bytes
  int64_t sourcePort = 0;
  std::array<uint8_t, 16> destAddr{};  // v4 lives in the first 4 bytes
  int64_t destPort = 0;

  // Memberwise: flows that differ only in a port, or only in ip version, are
  // never the same key.
  bool operator==(const FlowKey&) const = default;
};

struct FlowKeyHash {
  size_t operator()(const FlowKey& k) const noexcept {
    size_t h = std::hash<int64_t>{}(static_cast<int64_t>(k.version));
    auto mix = [&h](size_t v) {
      h ^= v + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    };
    mix(std::hash<int64_t>{}(k.protocol));
    mix(std::hash<int64_t>{}(k.sourcePort));
    mix(std::hash<int64_t>{}(k.destPort));
    uint64_t a0, a1, b0, b1;
    std::memcpy(&a0, k.sourceAddr.data(), 8);
    std::memcpy(&a1, k.sourceAddr.data() + 8, 8);
    std::memcpy(&b0, k.destAddr.data(), 8);
    std::memcpy(&b1, k.destAddr.data() + 8, 8);
    mix(std::hash<uint64_t>{}(a0));
    mix(std::hash<uint64_t>{}(a1));
    mix(std::hash<uint64_t>{}(b0));
    mix(std::hash<uint64_t>{}(b1));
    return h;
  }
};

// One row of the OS connection tables: a socket and the pid that owns it.
struct FlowRow {
  FlowKey key;
  uint32_t pid = 0;
};

// A process as the OS names it. The creation time tells the process that held
// a pid from a later one the OS gave the same pid.
struct FlowProcess {
  std::string imagePath;
  uint64_t createdTime = 0;
};

// The OS side of the lookup: the connection tables and the processes. Called
// only from the worker thread, one call at a time.
class FlowTableSource {
 public:
  virtual ~FlowTableSource() = default;
  // Appends every TCP and UDP row, IPv4 and IPv6, as the tables read now.
  virtual void CollectRows(std::vector<FlowRow>& rows) = 0;
  // The process holding `pid` now: its creation time, and its image path when
  // `withImage`. False when it has exited or cannot be opened.
  virtual bool ReadProcess(uint32_t pid, bool withImage, FlowProcess& process) = 0;
};

// The Windows tables (FlowOwner.cpp).
FlowTableSource& SystemFlowTables();

// One read of the tables, indexed the way a flow's first packet is matched:
// TCP by its 4-tuple; UDP by its local endpoint (the tables keep no remote
// for UDP), else by a socket on that port bound to every address (0.0.0.0, or
// a dual-stack [::] for an IPv4 flow). A v4-mapped IPv6 row also answers the
// IPv4 flow. A key two processes share answers kSharedPid: no single owner.
class FlowIndex {
 public:
  static constexpr uint32_t kSharedPid = std::numeric_limits<uint32_t>::max();

  // False when the index is full and the row was left out.
  bool Add(const FlowRow& row, size_t maxRows) {
    if (row.pid == 0) return true;  // TIME_WAIT and closed rows name no owner
    if (maxRows <= rows_) return false;
    ++rows_;
    pids_.insert(row.pid);
    AddKey(row.key, row.pid);
    if (row.key.version == FlowIpVersion::V6 && IsV4Mapped(row.key.sourceAddr) &&
        (row.key.protocol == kFlowProtocolUdp || IsV4Mapped(row.key.destAddr))) {
      FlowKey v4 = row.key;
      v4.version = FlowIpVersion::V4;
      v4.sourceAddr = V4Of(row.key.sourceAddr);
      v4.destAddr = row.key.protocol == kFlowProtocolUdp ? std::array<uint8_t, 16>{}
                                                         : V4Of(row.key.destAddr);
      AddKey(v4, row.pid);
    }
    return true;
  }

  // The owning pid, kSharedPid, or nullopt when this read does not have it.
  std::optional<uint32_t> Find(const FlowKey& key) const {
    if (key.protocol == kFlowProtocolTcp) return Get(tcp_, key);
    if (key.protocol != kFlowProtocolUdp) return std::nullopt;
    if (auto pid = Get(udp_, LocalOf(key))) return pid;
    if (key.version == FlowIpVersion::V4) {
      if (auto pid = Get(udpAny4_, key.sourcePort)) return pid;
    }
    return Get(udpAny6_, key.sourcePort);
  }

  bool HasPid(uint32_t pid) const { return pids_.contains(pid); }

 private:
  static bool IsV4Mapped(const std::array<uint8_t, 16>& a) {
    static constexpr uint8_t kPrefix[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    return std::memcmp(a.data(), kPrefix, sizeof(kPrefix)) == 0;
  }
  static std::array<uint8_t, 16> V4Of(const std::array<uint8_t, 16>& mapped) {
    std::array<uint8_t, 16> v4{};
    std::memcpy(v4.data(), mapped.data() + 12, 4);
    return v4;
  }
  static bool IsAny(const std::array<uint8_t, 16>& a) {
    for (uint8_t b : a) {
      if (b != 0) return false;
    }
    return true;
  }
  // A UDP key as the tables have it: the local endpoint only.
  static FlowKey LocalOf(FlowKey key) {
    key.destAddr.fill(0);
    key.destPort = 0;
    return key;
  }

  template <class Map, class K>
  static void Put(Map& map, const K& key, uint32_t pid) {
    auto [it, inserted] = map.emplace(key, pid);
    if (!inserted && it->second != pid) it->second = kSharedPid;
  }
  template <class Map, class K>
  static std::optional<uint32_t> Get(const Map& map, const K& key) {
    auto it = map.find(key);
    if (it == map.end()) return std::nullopt;
    return it->second;
  }

  void AddKey(const FlowKey& key, uint32_t pid) {
    if (key.protocol == kFlowProtocolTcp) {
      Put(tcp_, key, pid);
    } else if (key.protocol == kFlowProtocolUdp) {
      if (IsAny(key.sourceAddr)) {
        Put(key.version == FlowIpVersion::V4 ? udpAny4_ : udpAny6_, key.sourcePort, pid);
      } else {
        Put(udp_, LocalOf(key), pid);
      }
    }
  }

  size_t rows_ = 0;
  std::unordered_map<FlowKey, uint32_t, FlowKeyHash> tcp_;
  std::unordered_map<FlowKey, uint32_t, FlowKeyHash> udp_;
  std::unordered_map<int64_t, uint32_t> udpAny4_;  // port -> pid of a 0.0.0.0 bind
  std::unordered_map<int64_t, uint32_t> udpAny6_;  // port -> pid of a [::] bind
  std::unordered_set<uint32_t> pids_;
};

// See the file header.
class FlowOwner {
 public:
  using Clock = std::function<std::chrono::steady_clock::time_point()>;

  // Rows past this are left out of a read (their flows answer no app); a busy
  // desktop has a few thousand.
  static constexpr size_t kMaxFlows = 16384;
  // The longest a lookup holds the sdk's packet path for a read. The tun's
  // 4 MiB ring holds more than 30 ms of a 1 Gbit/s upload, so the pump drops
  // nothing while it waits.
  static constexpr std::chrono::milliseconds kMaxWait{25};
  // How long a read's answers stand for flows it already had.
  static constexpr std::chrono::milliseconds kFreshFor{500};
  // The lookups that may wait at once; past this a lookup answers no app.
  static constexpr size_t kMaxWaitingLookups = 256;

  // What the lookup has done since its start, for the service log.
  struct Stats {
    uint64_t lookups = 0;
    uint64_t pinnedAnswers = 0;
    uint64_t waits = 0;
    uint64_t timeouts = 0;
    uint64_t reads = 0;
    uint64_t droppedRows = 0;
  };

  FlowOwner() : FlowOwner(SystemFlowTables()) {}
  explicit FlowOwner(FlowTableSource& source, Clock clock = std::chrono::steady_clock::now,
                     std::chrono::milliseconds maxWait = kMaxWait, size_t maxFlows = kMaxFlows)
      : source_(source), clock_(std::move(clock)), maxWait_(maxWait), maxFlows_(maxFlows) {}
  ~FlowOwner() { Stop(); }

  FlowOwner(const FlowOwner&) = delete;
  FlowOwner& operator=(const FlowOwner&) = delete;

  // The apps pinned now (the plan's PinnedAppIds), as their rules name them:
  // full image paths. Replaces the set. Empty means nothing is pinned: every
  // lookup then answers "" at once and reads nothing.
  void SetPinnedApps(const std::vector<std::string>& appIds) {
    std::vector<std::pair<std::string, std::string>> pinned;
    for (const auto& id : appIds) {
      if (!id.empty()) pinned.emplace_back(split::FoldPath(id), id);
    }
    std::lock_guard<std::mutex> lock(pinnedMutex_);
    pinned_ = std::move(pinned);
  }

  bool HasPinnedApps() const {
    std::lock_guard<std::mutex> lock(pinnedMutex_);
    return !pinned_.empty();
  }

  // The pinned app that owns `key`, or "". Answers from the newest read when
  // it is fresh and has the flow; otherwise waits, up to the max wait, for a
  // read that starts after this call (the file header's ordering).
  std::string LookupKey(const FlowKey& key) {
    if (!HasPinnedApps()) return {};
    if (key.protocol != kFlowProtocolTcp && key.protocol != kFlowProtocolUdp) return {};
    std::unique_lock<std::mutex> lock(mutex_);
    ++stats_.lookups;
    if (auto answer = FreshAnswerLocked(key)) return CountLocked(std::move(*answer));
    if (!running_ || kMaxWaitingLookups <= waitingKeys_.size()) return {};
    // the first read to start from now: the worker takes waitingKeys_ and
    // bumps readsStarted_ in one step under this lock
    const uint64_t target = readsStarted_ + 1;
    waitingKeys_.push_back(key);
    ++stats_.waits;
    work_.notify_one();
    const bool read = readDone_.wait_for(lock, maxWait_, [&] {
      return target <= readsDone_ || !running_;
    });
    if (!read || readsDone_ < target) {
      ++stats_.timeouts;
      return {};
    }
    return CountLocked(AnswerAfterLocked(key, target));
  }

  // The sdk's lookup, over its text addresses (FlowOwner.cpp parses them).
  std::string Lookup(int64_t version, int64_t protocol, const std::string& sourceIp,
                     int64_t sourcePort, const std::string& destIp, int64_t destPort);

  // Starts the worker that reads the tables when a lookup asks. Idempotent.
  void Start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (running_) return;
    running_ = true;
    stopping_ = false;
    stats_ = {};
    worker_ = StartGuardedThread("flowowner-read", [this] {
      while (ServeOnce()) {
      }
    });
  }

  // Stops the worker, answers every waiting lookup with no app and drops the
  // reads. Idempotent; safe if Start() was never called.
  void Stop() {
    std::thread worker;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (!running_) return;
      running_ = false;
      stopping_ = true;
      waitingKeys_.clear();
      worker = std::move(worker_);
    }
    work_.notify_all();
    readDone_.notify_all();
    if (worker.joinable()) worker.join();
    std::lock_guard<std::mutex> lock(mutex_);
    index_ = FlowIndex{};
    indexGeneration_ = 0;
    processes_.clear();
  }

  Stats GetStats() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return stats_;
  }

 private:
  // A process a read named, and when it was last checked.
  struct ProcessEntry {
    FlowProcess process;
    uint64_t generation = 0;
    std::chrono::steady_clock::time_point checkedAt{};
  };

  // The pinned app's id, as its rule names it, when `imagePath` is one; ""
  // otherwise.
  std::string PinnedAppFor(const std::string& imagePath) const {
    const std::string folded = split::FoldPath(imagePath);
    std::lock_guard<std::mutex> lock(pinnedMutex_);
    for (const auto& [foldedId, id] : pinned_) {
      if (foldedId == folded) return id;
    }
    return {};
  }

  std::string CountLocked(std::string answer) {
    if (!answer.empty()) ++stats_.pinnedAnswers;
    return answer;
  }

  // The answer of a fresh read that has the flow, its owner checked within
  // the fresh window too; nullopt when the flow needs a new read.
  std::optional<std::string> FreshAnswerLocked(const FlowKey& key) const {
    if (indexGeneration_ == 0) return std::nullopt;
    const auto now = clock_();
    if (kFreshFor < now - indexReadAt_) return std::nullopt;
    const auto pid = index_.Find(key);
    if (!pid) return std::nullopt;
    if (*pid == FlowIndex::kSharedPid) return std::string();
    auto it = processes_.find(*pid);
    if (it == processes_.end() || kFreshFor < now - it->second.checkedAt) return std::nullopt;
    return PinnedAppFor(it->second.process.imagePath);
  }

  // The answer of a read that started after the lookup asked (generation
  // `target` or later): the flow's owner, or no app when its socket is gone
  // or shared or its process could not be read.
  std::string AnswerAfterLocked(const FlowKey& key, uint64_t target) const {
    const auto pid = index_.Find(key);
    if (!pid || *pid == FlowIndex::kSharedPid) return {};
    auto it = processes_.find(*pid);
    if (it == processes_.end() || it->second.generation < target) return {};
    return PinnedAppFor(it->second.process.imagePath);
  }

  // One read for the lookups waiting now: the tables, then the processes
  // those lookups need, each checked against its creation time so that a
  // reused pid is named again. False once stopped.
  bool ServeOnce() {
    std::vector<FlowKey> keys;
    uint64_t generation = 0;
    std::unordered_map<uint32_t, ProcessEntry> known;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      work_.wait(lock, [this] { return !waitingKeys_.empty() || stopping_; });
      if (stopping_) return false;
      keys.swap(waitingKeys_);
      generation = ++readsStarted_;
      known = processes_;
    }
    const auto readAt = clock_();
    std::vector<FlowRow> rows;
    source_.CollectRows(rows);
    FlowIndex index;
    uint64_t dropped = 0;
    for (const auto& row : rows) {
      if (!index.Add(row, maxFlows_)) ++dropped;
    }

    std::unordered_map<uint32_t, ProcessEntry> checked;
    for (const auto& key : keys) {
      const auto pid = index.Find(key);
      if (!pid || *pid == FlowIndex::kSharedPid || checked.contains(*pid)) continue;
      FlowProcess process;
      if (!source_.ReadProcess(*pid, false, process)) continue;
      auto it = known.find(*pid);
      if (it != known.end() && it->second.process.createdTime == process.createdTime) {
        process.imagePath = it->second.process.imagePath;
      } else if (!source_.ReadProcess(*pid, true, process)) {
        continue;
      }
      checked.emplace(*pid, ProcessEntry{std::move(process), generation, readAt});
    }

    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (stopping_) return false;
      index_ = std::move(index);
      indexGeneration_ = generation;
      indexReadAt_ = readAt;
      // a process with no socket in this read is named again when it has one
      for (auto it = processes_.begin(); it != processes_.end();) {
        it = index_.HasPid(it->first) ? std::next(it) : processes_.erase(it);
      }
      for (auto& [pid, entry] : checked) processes_[pid] = std::move(entry);
      readsDone_ = generation;
      ++stats_.reads;
      stats_.droppedRows += dropped;
    }
    readDone_.notify_all();
    return true;
  }

  FlowTableSource& source_;
  const Clock clock_;
  const std::chrono::milliseconds maxWait_;
  const size_t maxFlows_;

  mutable std::mutex mutex_;
  std::condition_variable work_;
  std::condition_variable readDone_;
  bool running_ = false;
  bool stopping_ = false;
  std::thread worker_;
  std::vector<FlowKey> waitingKeys_;
  uint64_t readsStarted_ = 0;
  uint64_t readsDone_ = 0;
  FlowIndex index_;
  uint64_t indexGeneration_ = 0;
  std::chrono::steady_clock::time_point indexReadAt_{};
  std::unordered_map<uint32_t, ProcessEntry> processes_;
  Stats stats_;

  // {folded path, the rule's id} of each pinned app; a handful at most, so a
  // scan.
  mutable std::mutex pinnedMutex_;
  std::vector<std::pair<std::string, std::string>> pinned_;
};

}  // namespace urnw
