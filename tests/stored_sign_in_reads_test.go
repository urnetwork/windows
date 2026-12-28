// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"context"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
	"testing"
	"time"
)

// the stored sign-in's reads on the ui thread: ParsedJwt (the window's
// identity and first connect, the balance store, the wallet, settings,
// sessions, protocol and Bittensor pages) and StoredClaimsJwt (the balance store's
// Pro decision). The sdk reads the stored sign-in under the LocalState's auth
// lock (sdk local_state.go GetByJwt, ParseByJwt), which every write of it holds
// through its sync to disk (local_state_auth.go writeAuthStateLocked: a sign-in,
// a jwt refresh, the api's renewal of the network jwt, a sign-out's wipe), so
// each of them waited out any write's sync on the ui thread. They answer from
// the stored sign-in as a read off the ui thread last published it now
// (SdkHost::StoredSignIn), and a read that lands after a newer one, a
// sign-out's among them, is dropped. Beside them, two asks the ui makes waited
// too: the device's token refresh (RefreshJwt) took mutex_, which a pass holds
// through a whole bring-up, and the account sign-in notice's close took mutex_
// and wrote the stored sign-in under the auth lock. The refresh runs on the
// write worker now, and the close is the shared host's
// (SidecarHost::DismissAccountNotice), on its holder's worker
type storedSignInPart struct {
	// the class, whose files are its name's: "" for SdkHost
	class       string
	name        string
	declaration *regexp.Regexp
	definition  string
}

// the ui's calls
var storedSignInCalls = []storedSignInPart{
	{
		name:        "ParsedJwt",
		declaration: regexp.MustCompile(`std::optional<urnet::ByJwt> ParsedJwt\(\)[^;{]*;`),
		definition:  "std::optional<urnet::ByJwt> SdkHost::ParsedJwt(",
	},
	{
		name:        "StoredClaimsJwt",
		declaration: regexp.MustCompile(`std::string StoredClaimsJwt\(\)[^;{]*;`),
		definition:  "std::string SdkHost::StoredClaimsJwt(",
	},
	{
		name:        "RefreshJwt",
		declaration: regexp.MustCompile(`void RefreshJwt\(\)[^;{]*;`),
		definition:  "void SdkHost::RefreshJwt(",
	},
	{
		class:       "SidecarHost",
		name:        "DismissAccountNotice",
		declaration: regexp.MustCompile(`void DismissAccountNotice\(\)[^;{]*;`),
		definition:  "void SidecarHost::DismissAccountNotice(",
	},
}

// what the calls use, which SdkHost declared before this change
var storedSignInUsed = []storedSignInPart{
	{
		name:        "PostWrite",
		declaration: regexp.MustCompile(`void PostWrite\([^;{]*;`),
		definition:  "void SdkHost::PostWrite(",
	},
	{
		name:        "LocalStateForRead",
		declaration: regexp.MustCompile(`std::shared_ptr<const urnet::LocalState> LocalStateForRead\(\)[^;{]*;`),
		definition:  "std::shared_ptr<const urnet::LocalState> SdkHost::LocalStateForRead(",
	},
}

// the published stored sign-in's reader and publish, which the fixture takes
// when SdkHost.h declares ReadStoredSignIn, with the type and members below
var storedSignInReader = []storedSignInPart{
	{
		name:        "ReadStoredSignInFrom",
		declaration: regexp.MustCompile(`static StoredSignIn ReadStoredSignInFrom\([^;{]*;`),
		definition:  "SdkHost::StoredSignIn SdkHost::ReadStoredSignInFrom(",
	},
	{
		name:        "BeginStoredSignInRead",
		declaration: regexp.MustCompile(`std::uint64_t BeginStoredSignInRead\(\)[^;{]*;`),
		definition:  "std::uint64_t SdkHost::BeginStoredSignInRead(",
	},
	{
		name:        "PublishStoredSignIn",
		declaration: regexp.MustCompile(`void PublishStoredSignIn\([^;{]*;`),
		definition:  "void SdkHost::PublishStoredSignIn(",
	},
	{
		name:        "ReadStoredSignIn",
		declaration: regexp.MustCompile(`void ReadStoredSignIn\(\)[^;{]*;`),
		definition:  "void SdkHost::ReadStoredSignIn(",
	},
}

var (
	storedSignInType    = regexp.MustCompile(`(?s)\n  struct StoredSignIn \{.*?\n  \};`)
	storedSignInMembers = regexp.MustCompile(`(?m)^  [^\n]*\bstoredSignIn\w*_[^\n]*;[ \t]*$`)
)

// the publish's revision check, which a control removes
const storedSignInRevisionCheck = "if (revision <= storedSignInPublished_) return;"

// A host with the real declarations and definitions over a fake sdk: the
// space's stored sign-in under the sdk's auth lock, which a write holds through
// its sync to disk (a barrier, not a sleep), a device whose token refresh is
// asked, and the shared host, whose notice dismissal writes the stored sign-in
// under the auth lock. The write worker, the reader and the shared host's holder
// with its worker are the real ones (OrderedWorker.h, CoalescedWorker.h,
// ControllerHolder.h, Strand.h). mutex_ and the auth lock tell when the ui thread waits on
// them. Each ui call is made on a ui thread while what it must not wait on is
// held: it must answer. Then the effects: a write nothing reports (the api's
// renewal of the network jwt) reaches the ui's reads through the read the ui's
// read asked for, a read held between its read and its publish while a
// sign-out's read publishes the wiped sign-in is dropped, and what the workers
// were asked reaches the device and the shared host. The time bounds
// only end a run that does neither
const storedSignInFixture = `#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "CoalescedWorker.h"
#include "OrderedWorker.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Core/Strand.h"

using urnw::CoalescedWorker;

template <typename... Args>
void LogWarn(const char*, Args&&...) {}
template <typename... Args>
void LogInfo(const char*, Args&&...) {}

// what the ui thread waits on, told to the test's main thread: only the ui
// thread's waits count, and every other thread's wait on the auth lock apart,
// as a read in the background
struct Watch {
  std::mutex lock;
  std::condition_variable changed;
  std::thread::id ui;
  int mutexWaiting = 0;
  int authWaiting = 0;
  int otherAuthWaiting = 0;
  bool done = false;
  bool answered = false;

  void Reset(std::thread::id thread) {
    std::lock_guard<std::mutex> guard(lock);
    ui = thread;
    mutexWaiting = 0;
    authWaiting = 0;
    done = false;
    answered = false;
  }
  void Count(bool auth, int delta) {
    {
      std::lock_guard<std::mutex> guard(lock);
      if (ui == std::this_thread::get_id()) {
        (auth ? authWaiting : mutexWaiting) += delta;
      } else if (auth) {
        otherAuthWaiting += delta;
      }
    }
    changed.notify_all();
  }
  bool Done() {
    std::lock_guard<std::mutex> guard(lock);
    return done;
  }
  bool WaitOtherAuthWaiting() {
    std::unique_lock<std::mutex> guard(lock);
    return changed.wait_for(guard, std::chrono::seconds(30), [&] { return 0 < otherAuthWaiting; });
  }
};
Watch watch;

namespace urnet {
struct ByJwt {
  std::optional<std::string> UserId;
  std::string NetworkName{};
  std::optional<std::string> NetworkId;
  bool GuestMode{};
  bool Pro{};
};

// the space's stored sign-in under the sdk's auth lock (local_state.go
// authStateLock). A read can be held after it read, holding nothing, where the
// scheduler can park a reader between its read and its publish
struct AuthStore {
  std::mutex authStateLock;
  // under authStateLock
  std::string byJwt;
  std::string byClientJwt;

  std::mutex gateLock;
  std::condition_variable gateChanged;
  // under gateLock
  bool holdNext = false;
  bool holding = false;
  bool released = false;

  // the auth lock as the sdk takes it, telling a wait
  void Lock() {
    if (authStateLock.try_lock()) return;
    watch.Count(true, 1);
    authStateLock.lock();
    watch.Count(true, -1);
  }
  // after a read let go of the lock: the next read after HoldNextRead waits here
  void AfterRead() {
    std::unique_lock<std::mutex> guard(gateLock);
    if (!holdNext) return;
    holdNext = false;
    holding = true;
    gateChanged.notify_all();
    gateChanged.wait(guard, [&] { return released; });
    holding = false;
  }
  void HoldNextRead() {
    std::lock_guard<std::mutex> guard(gateLock);
    holdNext = true;
    released = false;
  }
  bool WaitHolding() {
    std::unique_lock<std::mutex> guard(gateLock);
    return gateChanged.wait_for(guard, std::chrono::seconds(30), [&] { return holding; });
  }
  void ReleaseHeld() {
    {
      std::lock_guard<std::mutex> guard(gateLock);
      released = true;
    }
    gateChanged.notify_all();
  }
};

// a jwt of this fake is "<network>:<guest 0|1>:<pro 0|1>"; one that does not
// parse is an error, as the sdk's parse answers it
inline ByJwt ParseJwt(const std::string& jwt) {
  const size_t first = jwt.find(':');
  const size_t second = first == std::string::npos ? std::string::npos : jwt.find(':', first + 1);
  if (second == std::string::npos) throw std::runtime_error("decode admin JWT");
  ByJwt claims;
  claims.NetworkName = jwt.substr(0, first);
  claims.NetworkId = "id-" + claims.NetworkName;
  claims.GuestMode = jwt.substr(first + 1, second - first - 1) == "1";
  claims.Pro = jwt.substr(second + 1) == "1";
  return claims;
}

// one read of the auth state: its getters read it, not the store
class LocalAuthStateSnapshot {
 public:
  LocalAuthStateSnapshot(std::string byJwt, std::string byClientJwt)
      : byJwt_(std::move(byJwt)), byClientJwt_(std::move(byClientJwt)) {}
  std::string getByJwt() const { return byJwt_; }
  std::string getByClientJwt() const { return byClientJwt_; }
  std::optional<ByJwt> parseByJwt() const {
    if (byJwt_.empty()) throw std::runtime_error("Not found.");
    return ParseJwt(byJwt_);
  }
  std::optional<ByJwt> parseByClientJwt() const {
    if (byClientJwt_.empty()) throw std::runtime_error("Not found.");
    return ParseJwt(byClientJwt_);
  }

 private:
  std::string byJwt_;
  std::string byClientJwt_;
};

// a handle on the space's LocalState: each read of the stored sign-in takes the
// auth lock, as the sdk's do
class LocalState {
 public:
  explicit LocalState(std::shared_ptr<AuthStore> store) : store_(std::move(store)) {}
  LocalAuthStateSnapshot getAuthStateSnapshot() const {
    store_->Lock();
    LocalAuthStateSnapshot snapshot(store_->byJwt, store_->byClientJwt);
    store_->authStateLock.unlock();
    store_->AfterRead();
    return snapshot;
  }
  std::string getByJwt() const {
    store_->Lock();
    std::string byJwt = store_->byJwt;
    store_->authStateLock.unlock();
    return byJwt;
  }
  std::optional<ByJwt> parseByJwt() const {
    const std::string byJwt = getByJwt();
    if (byJwt.empty()) throw std::runtime_error("Not found.");
    return ParseJwt(byJwt);
  }

 private:
  std::shared_ptr<AuthStore> store_;
};

// what the device or the shared host was asked, in order
struct Asks {
  std::mutex lock;
  std::vector<std::string> made;
  void Add(const char* ask) {
    std::lock_guard<std::mutex> guard(lock);
    made.push_back(ask);
  }
};

// the device's token refresh, asked
class DeviceRemote {
 public:
  explicit DeviceRemote(std::shared_ptr<Asks> asks) : asks_(std::move(asks)) {}
  void refreshToken(int64_t) const { asks_->Add("refresh"); }

 private:
  std::shared_ptr<Asks> asks_;
};

struct SidecarDesktopHostSnapshot {
  std::string account_notice_id;
};

// the shared host's dismissal of the account sign-in notice, which the sdk
// writes into the stored sign-in under the auth lock (local_state.go
// dismissAccountSignInNotice): here within the call, the longest it could take
class SidecarDesktopHost {
 public:
  SidecarDesktopHost(std::shared_ptr<AuthStore> store, std::shared_ptr<Asks> asks)
      : store_(std::move(store)), asks_(std::move(asks)) {}
  void dismissAccountNotice() const {
    store_->Lock();
    asks_->Add("dismiss");
    store_->authStateLock.unlock();
  }

 private:
  std::shared_ptr<AuthStore> store_;
  std::shared_ptr<Asks> asks_;
};
}  // namespace urnet

// mutex_ as a pass holds it: it tells when the ui thread waits on it
struct SessionLock {
  std::mutex held;

  void lock() {
    if (held.try_lock()) return;
    watch.Count(false, 1);
    held.lock();
    watch.Count(false, -1);
  }
  void unlock() { held.unlock(); }
};

struct SdkHost {
/*types*/
/*declarations*/

  SessionLock mutex_;
  std::optional<urnet::DeviceRemote> device_;
  mutable std::mutex localStateReadMutex_;
  std::shared_ptr<const urnet::LocalState> localStateRead_;
/*members*/
  urnw::OrderedWorker writer_;
};

struct HostView {
  int64_t version = 0;
  urnet::SidecarDesktopHostSnapshot said;
};

// the sdk's host as the holder takes it
class DesktopHost {
 public:
  explicit DesktopHost(std::shared_ptr<const urnet::SidecarDesktopHost> host) : host_(std::move(host)) {}
  explicit operator bool() const { return host_ != nullptr; }
  std::shared_ptr<int> addListener(std::function<void()>) const { return {}; }
  HostView getSnapshot() const { return {}; }
  void start() const {}
  void stop() const {}
  void close() const {}
  const urnet::SidecarDesktopHost& host() const { return *host_; }

 private:
  std::shared_ptr<const urnet::SidecarDesktopHost> host_;
};

// the shared host, open and saying that the account needs its sign-in
struct SidecarHost {
  SidecarHost(std::shared_ptr<const urnet::SidecarDesktopHost> host, SessionLock& mutex)
      : mutex_(mutex), host_(std::move(host)) {
    view_.said.account_notice_id = "sign_in";
    holder_.Open([host = host_] { return DesktopHost(host); });
  }

/*host declarations*/

  // SdkHost's, for the control whose calls take it
  SessionLock& mutex_;
  urnw::sidecar::Workers workers_{urnw::sidecar::DefaultWorkersSettings()};
  HostView view_;
  // no window turns here: what the holder reads is not drawn
  const urnw::sidecar::Loops loops_{urnw::sidecar::MakeStrand(workers_.Poster()),
                                    [](urnw::sidecar::Task) { return false; }, nullptr};
  std::shared_ptr<const urnet::SidecarDesktopHost> host_;
  urnw::sidecar::ControllerHolder<DesktopHost, HostView> holder_{loops_, nullptr};
};

/*definitions*/

namespace {
// a thread that holds lock from construction to Release, as a bring-up holds
// mutex_ or a write holds the auth lock through its sync; commit runs under it
// at the release, as the write's rename does
class Holder {
 public:
  explicit Holder(std::mutex& lock, std::function<void()> commit = {}) {
    std::promise<void> held;
    std::future<void> heldFuture = held.get_future();
    thread_ = std::thread([&lock, commit = std::move(commit), held = std::move(held),
                           release = release_.get_future()]() mutable {
      lock.lock();
      held.set_value();
      release.wait();
      if (commit) commit();
      lock.unlock();
    });
    heldFuture.wait();
  }
  ~Holder() {
    Release();
    thread_.join();
  }
  void Release() {
    if (released_) return;
    released_ = true;
    release_.set_value();
  }

 private:
  std::promise<void> release_;
  bool released_ = false;
  std::thread thread_;
};

struct Call {
  const char* name;
  std::function<bool(SdkHost&)> answers;
};

// makes the call on a new ui thread and reports whether it answered, or what
// it waits on, whileHeld saying what is held meanwhile; release ends that hold
// once the call settled
bool Answers(SdkHost& host, const Call& call, const char* whileHeld,
             const std::function<void()>& release) {
  std::promise<std::thread::id> started;
  std::promise<void> go;
  std::thread ui([&] {
    started.set_value(std::this_thread::get_id());
    go.get_future().wait();
    const bool ok = call.answers(host);
    {
      std::lock_guard<std::mutex> guard(watch.lock);
      watch.answered = ok;
      watch.done = true;
    }
    watch.changed.notify_all();
  });
  watch.Reset(started.get_future().get());
  go.set_value();
  bool passed = false;
  {
    std::unique_lock<std::mutex> guard(watch.lock);
    const bool settled = watch.changed.wait_for(guard, std::chrono::seconds(30), [&] {
      return watch.done || 0 < watch.mutexWaiting || 0 < watch.authWaiting;
    });
    if (!settled) {
      std::printf("%s: neither answered nor waited %s in 30 s\n", call.name, whileHeld);
    } else if (!watch.done && 0 < watch.mutexWaiting) {
      std::printf("%s: waits on mutex_ %s\n", call.name, whileHeld);
    } else if (!watch.done) {
      std::printf("%s: waits on the sdk's auth lock %s\n", call.name, whileHeld);
    } else if (!watch.answered) {
      std::printf("%s: wrong answer %s\n", call.name, whileHeld);
    } else {
      std::printf("%s: answered %s\n", call.name, whileHeld);
      passed = true;
    }
  }
  // what held it ends; a call that waited goes on and ends too
  release();
  ui.join();
  return passed;
}

// what the ui reads of the stored sign-in, said for a failure
[[maybe_unused]] std::string Shown(SdkHost& host) {
  const std::optional<urnet::ByJwt> jwt = host.ParsedJwt();
  return "jwt '" + host.StoredClaimsJwt() + "', claims " +
         (jwt ? jwt->NetworkName + (jwt->Pro ? " pro" : " free") : std::string("none"));
}
}  // namespace

int main() {
  auto store = std::make_shared<urnet::AuthStore>();
  store->byJwt = "example-a:0:0";
  store->byClientJwt = "example-client-a";
  auto asks = std::make_shared<urnet::Asks>();
  auto closes = std::make_shared<urnet::Asks>();
  int failures = 0;
  {
    SdkHost host;
    // a signed-in account as Initialize leaves it
    host.localStateRead_ = std::make_shared<const urnet::LocalState>(store);
    host.device_.emplace(asks);
    SidecarHost sidecarHost(std::make_shared<const urnet::SidecarDesktopHost>(store, closes), host.mutex_);
/*seed*/

    // the stored sign-in's reads while a bring-up holds mutex_ and a write
    // holds the auth lock through its sync
    const std::vector<Call> reads = {
        {"ParsedJwt",
         [](SdkHost& h) {
           const std::optional<urnet::ByJwt> jwt = h.ParsedJwt();
           return jwt && jwt->NetworkName == "example-a" && !jwt->Pro;
         }},
        {"StoredClaimsJwt", [](SdkHost& h) { return h.StoredClaimsJwt() == "example-a:0:0"; }},
    };
    for (const Call& call : reads) {
      Holder bringUp(host.mutex_.held);
      Holder write(store->authStateLock);
      if (!Answers(host, call, "while a bring-up holds mutex_ and a write holds the sdk's auth lock",
                   [&] {
                     bringUp.Release();
                     write.Release();
                   })) {
        ++failures;
      }
    }
/*phases*/

    // the device's token refresh and the notice's close, asked on the ui
    // thread while a bring-up holds mutex_, and the close again while a write
    // holds the auth lock
    const std::vector<Call> asked = {
        {"RefreshJwt",
         [](SdkHost& h) {
           h.RefreshJwt();
           return true;
         }},
        {"DismissAccountNotice",
         [&sidecarHost](SdkHost&) {
           sidecarHost.DismissAccountNotice();
           return sidecarHost.view_.said.account_notice_id.empty();
         }},
    };
    for (const Call& call : asked) {
      Holder bringUp(host.mutex_.held);
      if (!Answers(host, call, "while a bring-up holds mutex_", [&] { bringUp.Release(); })) {
        ++failures;
      }
    }
    {
      Holder write(store->authStateLock);
      if (!Answers(host, asked[1], "while a write holds the sdk's auth lock", [&] { write.Release(); })) {
        ++failures;
      }
    }
    // the workers' asks run once nothing holds them
    host.writer_.Stop();
    if (!sidecarHost.workers_.Settle(30000)) {
      std::printf("the shared host's worker did not end in 30 s\n");
      ++failures;
    }
  }

  const auto asked = [&](const char* whom, urnet::Asks& of, const std::vector<std::string>& want) {
    std::lock_guard<std::mutex> guard(of.lock);
    if (of.made == want) return;
    std::printf("%s was not asked what the ui asked of it:", whom);
    for (const std::string& ask : of.made) std::printf(" [%s]", ask.c_str());
    std::printf("\n");
    ++failures;
  };
  asked("the device", *asks, {"refresh"});
  asked("the shared host", *closes, {"dismiss", "dismiss"});
  return failures == 0 ? 0 : 1;
}
`

// the read a sign-in, a sign-out or a launch makes off the ui thread before the
// ui is told: what the ui reads first
const storedSignInSeed = `    host.ReadStoredSignIn();`

const storedSignInPhases = `
    // a write nothing reports (the api's renewal of the network jwt, with the
    // Pro claim) reaches the ui's reads: the ui's read asks the reader, whose
    // read waits on the lock off the ui thread, then reads the renewal
    {
      Holder renewal(store->authStateLock, [&] { store->byJwt = "example-a:0:1"; });
      const Call read = {"StoredClaimsJwt", [](SdkHost& h) { return h.StoredClaimsJwt() == "example-a:0:0"; }};
      if (!Answers(host, read, "while the api's renewal holds the sdk's auth lock", [&] {
            if (watch.Done() && !watch.WaitOtherAuthWaiting()) {
              std::printf("no read off the ui thread followed the ui's read in 30 s\n");
              ++failures;
            }
            renewal.Release();
          })) {
        ++failures;
      }
    }
    // the read in flight is waited out; nothing reads in the background after
    host.storedSignInReader_.Stop();
    {
      const std::optional<urnet::ByJwt> jwt = host.ParsedJwt();
      if (!jwt || !jwt->Pro || host.StoredClaimsJwt() != "example-a:0:1") {
        std::printf("the renewal never reached the ui's reads: %s\n", Shown(host).c_str());
        ++failures;
      }
    }

    // a store that keeps no network jwt: the claims are the device's client's
    {
      std::lock_guard<std::mutex> write(store->authStateLock);
      store->byJwt.clear();
      store->byClientJwt = "example-a:0:1";
    }
    host.ReadStoredSignIn();
    {
      const std::optional<urnet::ByJwt> jwt = host.ParsedJwt();
      if (!jwt || jwt->NetworkName != "example-a" || !jwt->Pro || host.StoredClaimsJwt() != "example-a:0:1") {
        std::printf("the device's client doesn't say whose it is: %s\n", Shown(host).c_str());
        ++failures;
      }
    }

    // a read begun before a sign-out's wipe, held between its read and its
    // publish, lands after the sign-out tail's read published the wiped
    // sign-in: it is dropped
    {
      store->HoldNextRead();
      std::thread stale([&] { host.ReadStoredSignIn(); });
      if (!store->WaitHolding()) {
        std::printf("the read begun before the sign-out never read in 30 s\n");
        ++failures;
      }
      {
        std::lock_guard<std::mutex> wipe(store->authStateLock);
        store->byJwt.clear();
        store->byClientJwt.clear();
      }
      std::thread tail([&] { host.ReadStoredSignIn(); });
      tail.join();
      if (host.ParsedJwt() || !host.StoredClaimsJwt().empty()) {
        std::printf("the ui told of the sign-out reads the account: %s\n", Shown(host).c_str());
        ++failures;
      }
      store->ReleaseHeld();
      stale.join();
      if (host.ParsedJwt() || !host.StoredClaimsJwt().empty()) {
        std::printf("a read that landed after the sign-out's showed the signed-out account: %s\n",
                    Shown(host).c_str());
        ++failures;
      }
    }
`

// the fixture's parts from SdkHost.h and SdkHost.cpp
type storedSignInSources struct {
	types, declarations, hostDeclarations, members, used, calls []string
	reader                                                      bool
}

func readStoredSignInSources(t *testing.T) storedSignInSources {
	t.Helper()
	header := StripComments(ReadAppSource(t, "SdkHost.h"))
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	sidecarHeader := StripComments(ReadAppSource(t, "Sidecar/Host/SidecarHost.h"))
	sidecarHost := StripComments(ReadAppSource(t, "Sidecar/Host/SidecarHost.cpp"))
	var sources storedSignInSources
	declare := func(part storedSignInPart) {
		file, in, to := "SdkHost.h", header, &sources.declarations
		if part.class == "SidecarHost" {
			file, in, to = "SidecarHost.h", sidecarHeader, &sources.hostDeclarations
		}
		declaration := part.declaration.FindString(in)
		if declaration == "" {
			t.Fatalf("%s no longer declares %s", file, part.name)
		}
		*to = append(*to, "  "+declaration)
	}
	// the real code's lock_guard over mutex_ reads as the scoped_lock it is, so
	// the fixture's mutex_ can tell a wait
	define := func(part storedSignInPart) string {
		if part.class == "SidecarHost" {
			return DefinitionBody(t, "SidecarHost.cpp", sidecarHost, part.definition)
		}
		return strings.ReplaceAll(DefinitionBody(t, "SdkHost.cpp", host, part.definition),
			"std::lock_guard<std::mutex> lock(mutex_);", "std::scoped_lock lock(mutex_);")
	}
	for _, part := range append(append([]storedSignInPart{}, storedSignInUsed...), storedSignInCalls...) {
		declare(part)
	}
	for _, part := range storedSignInUsed {
		sources.used = append(sources.used, define(part))
	}
	sources.reader = storedSignInReader[len(storedSignInReader)-1].declaration.MatchString(header)
	if sources.reader {
		structure := storedSignInType.FindString(header)
		if structure == "" {
			t.Fatal("SdkHost.h declares ReadStoredSignIn but not struct StoredSignIn")
		}
		sources.types = append(sources.types, structure)
		for _, part := range storedSignInReader {
			declare(part)
			sources.used = append(sources.used, define(part))
		}
		sources.members = storedSignInMembers.FindAllString(header, -1)
		for _, want := range []string{"storedSignInMutex_", "storedSignIn_", "storedSignInBegun_",
			"storedSignInPublished_", "storedSignInReader_"} {
			found := false
			for _, member := range sources.members {
				found = found || regexp.MustCompile(`\b`+want+`\b`).MatchString(member)
			}
			if !found {
				t.Fatalf("SdkHost.h declares ReadStoredSignIn but not %s", want)
			}
		}
	}
	for _, part := range storedSignInCalls {
		sources.calls = append(sources.calls, define(part))
	}
	return sources
}

// builds the fixture over the given parts and definitions and runs it; the
// error is the program's. the context bound only ends a run that hangs
func runStoredSignInCalls(t *testing.T, sources storedSignInSources, definitions []string) (string, error) {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("stored sign-in read tests require a C++20 compiler: ", err)
	}
	source := strings.Replace(storedSignInFixture, "/*types*/", strings.Join(sources.types, "\n"), 1)
	source = strings.Replace(source, "/*declarations*/", strings.Join(sources.declarations, "\n"), 1)
	source = strings.Replace(source, "/*host declarations*/", strings.Join(sources.hostDeclarations, "\n"), 1)
	source = strings.Replace(source, "/*members*/", strings.Join(sources.members, "\n"), 1)
	source = strings.Replace(source, "/*definitions*/", strings.Join(definitions, "\n"), 1)
	seed, phases := "", ""
	if sources.reader {
		seed, phases = storedSignInSeed, storedSignInPhases
	}
	source = strings.Replace(source, "/*seed*/", seed, 1)
	source = strings.Replace(source, "/*phases*/", phases, 1)
	dir := t.TempDir()
	cpp := filepath.Join(dir, "stored-sign-in-calls.cpp")
	program := filepath.Join(dir, "stored-sign-in-calls")
	if err := os.WriteFile(cpp, []byte(source), 0600); err != nil {
		t.Fatal(err)
	}
	root := RepositoryRoot(t)
	if output, err := exec.Command(compiler, "-std=c++20", "-pthread", "-Wall", "-Wextra", "-Werror",
		"-I", filepath.Join(root, "app", "src", "App"), "-I", filepath.Join(root, "app", "src", "Common"),
		cpp, "-o", program).CombinedOutput(); err != nil {
		t.Fatalf("build the stored sign-in calls: %v\n%s", err, output)
	}
	ctx, cancel := context.WithTimeout(context.Background(), 3*time.Minute)
	defer cancel()
	output, err := exec.CommandContext(ctx, program).CombinedOutput()
	return string(output), err
}

// replaces the definition of the call named in sources.calls; the rest as read
func storedSignInCallsWith(t *testing.T, sources storedSignInSources, name, definition string) []string {
	t.Helper()
	definitions := append([]string{}, sources.used...)
	replaced := false
	for i, call := range sources.calls {
		if storedSignInCalls[i].name == name {
			call, replaced = definition, true
		}
		definitions = append(definitions, call)
	}
	if !replaced {
		t.Fatalf("no call %s to replace", name)
	}
	return definitions
}

func TestStoredSignInReadsDoNotWaitOnTheAuthLock(t *testing.T) {
	t.Parallel()
	sources := readStoredSignInSources(t)
	if !sources.reader {
		t.Error("SdkHost.h does not declare ReadStoredSignIn: the ui's reads of the stored sign-in have no reader off the ui thread")
	}
	output, err := runStoredSignInCalls(t, sources, append(append([]string{}, sources.used...), sources.calls...))
	if err != nil {
		t.Fatalf("stored sign-in calls: %v\n%s", err, output)
	}
	t.Logf("%s", output)

	// the control: the two reads reading through the LocalState on the ui
	// thread again, as they did, are caught waiting on the auth lock
	readThrough := map[string]string{
		"ParsedJwt": "std::optional<urnet::ByJwt> SdkHost::ParsedJwt() {\n" +
			"  const std::shared_ptr<const urnet::LocalState> localState = LocalStateForRead();\n" +
			"  if (!localState) return std::nullopt;\n" +
			"  try {\n" +
			"    return localState->parseByJwt();\n" +
			"  } catch (const std::exception& e) {\n" +
			"    LogWarn(\"sdkhost: parse jwt failed: {}\", e.what());\n" +
			"    return std::nullopt;\n" +
			"  }\n}\n",
		"StoredClaimsJwt": "std::string SdkHost::StoredClaimsJwt() {\n" +
			"  const std::shared_ptr<const urnet::LocalState> localState = LocalStateForRead();\n" +
			"  if (!localState) return std::string();\n" +
			"  try {\n" +
			"    return localState->getByJwt();\n" +
			"  } catch (const std::exception& e) {\n" +
			"    LogWarn(\"sdkhost: read stored jwt failed: {}\", e.what());\n" +
			"    return std::string();\n" +
			"  }\n}\n",
	}
	definitions := append([]string{}, sources.used...)
	for i, call := range sources.calls {
		if body, ok := readThrough[storedSignInCalls[i].name]; ok {
			call = body
		}
		definitions = append(definitions, call)
	}
	output, err = runStoredSignInCalls(t, sources, definitions)
	if err == nil {
		t.Fatalf("reads through the LocalState passed: the fixture no longer catches the wait\n%s", output)
	}
	for _, name := range []string{"ParsedJwt", "StoredClaimsJwt"} {
		if !strings.Contains(output, name+": waits on the sdk's auth lock while a bring-up holds mutex_ and a write holds the sdk's auth lock") {
			t.Errorf("the control did not catch %s waiting on the auth lock\n%s", name, output)
		}
	}

	// the control: every call taking mutex_ first again is caught waiting on it
	opening := regexp.MustCompile(`\{[ \t]*\n`)
	definitions = append([]string{}, sources.used...)
	for i, call := range sources.calls {
		at := opening.FindStringIndex(call)
		if at == nil {
			t.Fatalf("cannot find the body of %s", storedSignInCalls[i].name)
		}
		definitions = append(definitions, call[:at[1]]+"  std::scoped_lock controlLock(mutex_);\n"+call[at[1]:])
	}
	output, err = runStoredSignInCalls(t, sources, definitions)
	if err == nil {
		t.Fatalf("calls that take mutex_ passed: the fixture no longer catches the wait\n%s", output)
	}
	for _, name := range []string{"ParsedJwt", "StoredClaimsJwt"} {
		if !strings.Contains(output, name+": waits on mutex_ while a bring-up holds mutex_ and a write holds the sdk's auth lock") {
			t.Errorf("the control did not catch %s waiting on mutex_\n%s", name, output)
		}
	}
	for _, name := range []string{"RefreshJwt", "DismissAccountNotice"} {
		if !strings.Contains(output, name+": waits on mutex_ while a bring-up holds mutex_") {
			t.Errorf("the control did not catch %s waiting on mutex_\n%s", name, output)
		}
	}

	// the control: the notice's close writing on the ui thread, as it did, is
	// caught waiting on the auth lock
	output, err = runStoredSignInCalls(t, sources, storedSignInCallsWith(t, sources, "DismissAccountNotice",
		"void SidecarHost::DismissAccountNotice() {\n"+
			"  view_.said.account_notice_id.clear();\n"+
			"  host_->dismissAccountNotice();\n}\n"))
	if err == nil {
		t.Fatalf("a close that writes on the ui thread passed: the fixture no longer catches the wait\n%s", output)
	}
	if !strings.Contains(output, "DismissAccountNotice: waits on the sdk's auth lock while a write holds the sdk's auth lock") {
		t.Errorf("the control did not catch the close waiting on the auth lock\n%s", output)
	}

	// the control: a publish that shows every read, the newest or not, is
	// caught showing a read that landed after the sign-out's
	if !sources.reader {
		return
	}
	stale := append([]string{}, sources.used...)
	checks := 0
	for i, definition := range stale {
		if strings.Contains(definition, "SdkHost::PublishStoredSignIn(") {
			checks = strings.Count(definition, storedSignInRevisionCheck)
			stale[i] = strings.Replace(definition, storedSignInRevisionCheck, "", 1)
		}
	}
	if checks != 1 {
		t.Fatalf("SdkHost::PublishStoredSignIn has %d of %q: update this control", checks, storedSignInRevisionCheck)
	}
	output, err = runStoredSignInCalls(t, sources, append(stale, sources.calls...))
	if err == nil {
		t.Fatalf("a publish of every read passed: the fixture no longer catches a stale read\n%s", output)
	}
	if !strings.Contains(output, "a read that landed after the sign-out's showed the signed-out account") {
		t.Errorf("the control did not catch the stale read\n%s", output)
	}
}

// Where the stored sign-in changes, it is read again and published before the
// ui is told, on the thread that changed it, never the ui thread: a sign-in's
// credentials stored (RegisterNetworkClient, before its auth push), a
// sign-out's wipe (the tail, before LoggedOut), and what the sdk's listeners
// report (the device's jwt refresh before the balance store reads the jwt
// again, the device's and the api's logout and the account sign-in required,
// each after the sdk changed the stored sign-in and before the ui is told).
// Initialize and ApplyNetworkServer read it once, as one snapshot, and
// publish it before their auth push: the window reads it at once. The reader
// the ui's reads ask is stopped before anything it reads goes.
func TestStoredSignInIsReadWhereItChanges(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	body := func(signature string) string {
		return DefinitionBody(t, "SdkHost.cpp", host, signature)
	}
	quote := regexp.QuoteMeta

	for _, signature := range []string{"bool SdkHost::Initialize() {", "bool SdkHost::ApplyNetworkServer("} {
		quitRequireSequence(t, signature, body(signature),
			quote("PublishLocalStateReadLocked();"),
			quote("const std::uint64_t storedRevision = BeginStoredSignInRead();"),
			quote("StoredSignIn stored = ReadStoredSignInFrom(*localState_);"),
			quote("loggedIn_.store("),
			quote("PublishStoredSignIn(storedRevision, std::move(stored));"),
			quote("SetAuthState("))
	}
	initialize := body("bool SdkHost::Initialize() {")
	quitRequireSequence(t, "SdkHost::Initialize", initialize,
		quote("networkSpace_->restoreApiAuthorization();"),
		quote("loggedIn_.store(!stored.byClientJwt.empty(), std::memory_order_release);"),
		quote("PublishStoredSignIn("))

	// the registration's success and its persistence failure both follow the read
	register := body("void SdkHost::RegisterNetworkClient(")
	quitRequireSequence(t, "SdkHost::RegisterNetworkClient", register,
		quote("localState_->setByJwt(byJwt);"),
		quote("localState_->setByClientJwt(*result->by_client_jwt);"),
		quote("ReadStoredSignIn();"),
		// not the client that administers the account, which goes before anything is stored
		`if \(signedOutMeanwhile \|\| !persistenceError\.empty\(\)\) \{\s*RemoveAbandonedClientLocked\(result->client_id\);`,
		quote("complete(AuthResult{false, false, persistenceError});"),
		quote(`AuthResult r{true, false, ""};`))

	tail := body("void SdkHost::SignOutTailLocked() {")
	quitRequireSequence(t, "SdkHost::SignOutTailLocked", tail,
		quote("if (localState_) localState_->logout();"),
		quote("ReadStoredSignIn();"),
		quote("SetAuthState(AuthState::LoggedOut);"))

	// each listener, from its registration to the end of its lambda
	listener := func(where, text, opener string) string {
		start := strings.Index(text, opener)
		if start < 0 {
			t.Fatalf("%s no longer registers %s; update this contract", where, opener)
		}
		end := strings.Index(text[start:], "}));")
		if end < 0 {
			t.Fatalf("cannot find the end of the %s registration in %s", opener, where)
		}
		return text[start : start+end]
	}
	bind := body("void SdkHost::BindApiLocked() {")
	bootstrap := body("bool SdkHost::BootstrapSession(const char* reason, bool attachOnly) {")
	for _, report := range []struct {
		where, text, opener, told string
	}{
		{"SdkHost::BindApiLocked", bind, "api_->addAuthLogoutListener(", "ReadStoredSignIn();"},
		{"SdkHost::BindApiLocked", bind, "api_->addAccountSignInRequiredListener(", "ReadStoredSignIn();"},
		{"SdkHost::BootstrapSession", bootstrap, "device_->addAuthLogoutListener(", "ReadStoredSignIn();"},
		{"SdkHost::BootstrapSession", bootstrap, "device_->addJwtRefreshListener(", "onJwtRefreshed_();"},
	} {
		quitRequireSequence(t, report.where+"'s "+report.opener+" listener",
			listener(report.where, report.text, report.opener), quote("ReadStoredSignIn();"), quote(report.told))
	}

	// the reader: the revision first, then the handle, so a read begun after a
	// network switch published its handle reads the new space
	quitRequireSequence(t, "SdkHost::ReadStoredSignIn", body("void SdkHost::ReadStoredSignIn() {"),
		quote("const std::uint64_t revision = BeginStoredSignInRead();"),
		quote("LocalStateForRead()"),
		quote("ReadStoredSignInFrom(*localState);"),
		quote("PublishStoredSignIn(revision, std::move(read));"))
	quitRequireSequence(t, "SdkHost::PublishStoredSignIn", body("void SdkHost::PublishStoredSignIn("),
		quote("std::scoped_lock lock(storedSignInMutex_);"),
		quote(storedSignInRevisionCheck),
		quote("storedSignInPublished_ = revision;"),
		quote("std::swap(storedSignIn_, read);"))
	// the ui's reads answer from the published sign-in and ask the reader again
	for _, signature := range []string{"std::optional<urnet::ByJwt> SdkHost::ParsedJwt() {", "std::string SdkHost::StoredClaimsJwt() {"} {
		read := body(signature)
		quitRequireSequence(t, signature, read,
			quote("storedSignInReader_.Request();"),
			quote("std::scoped_lock lock(storedSignInMutex_);"),
			quote("return storedSignIn_."))
		quitForbid(t, signature, read, "the sdk reads the stored sign-in under its auth lock",
			"LocalStateForRead", "localState", "ReadStoredSignIn", "mutex_)")
	}

	header := StripComments(ReadAppSource(t, "SdkHost.h"))
	ProvideRequire(t, "SdkHost.h", header,
		"CoalescedWorker storedSignInReader_{[this] { ReadStoredSignIn(); }};")
	for _, signature := range []string{"SdkHost::~SdkHost() {", "void SdkHost::QuitInOrder("} {
		quitRequireSequence(t, signature, body(signature),
			quote("storedSignInReader_.Stop();"), quote("std::scoped_lock lock(mutex_);"))
	}
}

// The scan: no app source but SdkHost.cpp calls the LocalState's stored
// sign-in, and in SdkHost.cpp each function that does runs off the ui thread,
// or is Initialize's and ApplyNetworkServer's one snapshot (ReadStoredSignInFrom,
// TestStoredSignInIsReadWhereItChanges). A read of the stored sign-in added to
// a function the ui thread calls fails here until it is answered off the ui
// thread like ParsedJwt's.
func TestNoUiThreadReadsTheStoredSignIn(t *testing.T) {
	reads := regexp.MustCompile(
		`\b(?:localState_?|localStateRead_)\s*(?:->|\.)\s*(getByJwt|parseByJwt|parseByClientJwt|getByClientJwt|getInstanceId|getAuthStateSnapshot)\(`)
	// the functions that read it, with the thread each runs on
	allowed := map[string]string{
		"ReadStoredSignInFrom":         "the reader's, the sdk's listeners', a sign-in's and the sign-out tail's, and Initialize's and ApplyNetworkServer's one snapshot",
		"BootstrapSession":             "the session worker",
		"ReconcileProviderLocked":      "the session worker",
		"AskServiceToUploadLogs":       "the feedback upload's thread",
		"OpenManageDevicesOnApiLocked": "the write worker, or a session teardown's thread",
	}
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	definition := regexp.MustCompile(`(?m)^[A-Za-z][^\n;]*\bSdkHost::(\w+)\(`)
	starts := definition.FindAllStringSubmatchIndex(host, -1)
	if len(starts) < 100 {
		t.Fatalf("read only %d SdkHost definitions in SdkHost.cpp; update this scan", len(starts))
	}
	// the SdkHost definition the offset is in
	owner := func(at int) string {
		name := ""
		for _, start := range starts {
			if at < start[0] {
				break
			}
			name = host[start[2]:start[3]]
		}
		return name
	}
	readers := map[string][]string{}
	for _, call := range reads.FindAllStringSubmatchIndex(host, -1) {
		readers[owner(call[0])] = append(readers[owner(call[0])], host[call[2]:call[3]])
	}
	if len(readers) == 0 {
		t.Fatal("SdkHost.cpp reads no stored sign-in: update this scan")
	}
	names := make([]string, 0, len(readers))
	for name := range readers {
		names = append(names, name)
	}
	sort.Strings(names)
	for _, name := range names {
		if _, ok := allowed[name]; !ok {
			t.Errorf("SdkHost::%s reads the stored sign-in (%s) and is not a function the ui thread never runs",
				name, strings.Join(readers[name], ", "))
		}
	}
	// the one snapshot's callers; its definition names it SdkHost::
	snapshot := regexp.MustCompile(`(SdkHost::)?\bReadStoredSignInFrom\(`)
	callers := map[string]int{}
	for _, call := range snapshot.FindAllStringSubmatchIndex(host, -1) {
		if call[2] < 0 {
			callers[owner(call[0])]++
		}
	}
	want := map[string]int{"ReadStoredSignIn": 1, "Initialize": 1, "ApplyNetworkServer": 1}
	for name, count := range callers {
		if want[name] != count {
			t.Errorf("SdkHost::%s reads the stored sign-in's snapshot %d times; only ReadStoredSignIn, Initialize and ApplyNetworkServer do, once each", name, count)
		}
	}
	for name := range want {
		if callers[name] == 0 {
			t.Errorf("SdkHost::%s no longer reads the stored sign-in's snapshot: update this scan", name)
		}
	}

	// no other app source calls the LocalState
	calls := regexp.MustCompile(`\b(?:getByJwt|parseByJwt|parseByClientJwt|getByClientJwt|getInstanceId|getAuthStateSnapshot|getLocalState|LocalStateForRead)\(`)
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		if name == "SdkHost.cpp" || name == "SdkHost.h" {
			continue
		}
		if found := calls.FindAllString(StripComments(source), -1); len(found) != 0 {
			t.Errorf("%s calls the LocalState's stored sign-in (%s): only SdkHost reads it, off the ui thread",
				name, strings.Join(found, ", "))
		}
	}
}
