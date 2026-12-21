// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"context"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
	"time"
)

// The UI thread's file work and lock waits the owner asked fixed (2026-12-06,
// Question 99), each run here through the real code over fakes that tell when
// the UI thread waits:
//   - the saved settings the pages read (StoredKillSwitch,
//     StoredProvideControlMode, StoredPerformanceSettings, CurrentAppRules)
//     read their LocalState files on the UI thread; they answer from the
//     stored settings a read off the UI thread published now;
//   - the instant account's confirm took mutex_, which a pass holds through a
//     bring-up, and started the registration, which takes it again, on the UI
//     thread; it runs on the write worker;
//   - a network's first connect (MainWindow::NoteConnected, on every stats
//     push while connected) and the referral celebration's count
//     (SubscriptionBalanceStore::MaybeCelebrateReferrals) read and wrote the
//     app preferences file on the UI thread, and the balance store handed every
//     plan response to the re-engagement's file there (ReengageInApp::SetPlan);
//     they run on SdkHost's file worker (PostFileWork) and what they decide
//     comes back to the UI thread;
//   - a save of the app preferences, now made from that worker too, could lose
//     another thread's save between its read and its write; a load and a save
//     hold the preferences' lock (Paths.cpp AppPrefsLock);
//   - the Bittensor key sheet's reveal, and the two words a keep or a delete
//     asks, read the stored phrase (BittensorKeyStore: the key file and DPAPI's
//     unprotect) on the UI thread; they run on the file worker (StepOffUi);
//   - the favorites and the excluded exit locations (FavoriteLocations,
//     ExcludedExitLocations: the star and the chooser on every locations push,
//     the excluded-locations sheet) were read, and written, on the UI thread
//     under the sdk's auth lock; the reads answer from the stored settings, the
//     writes run on the file worker, and a read that changed them tells the
//     page (SetExitLocationPreferencesHandler).

// A fixture's part: its declaration in a header, and the signature its
// definition starts with.
type uiWaitPart struct {
	name        string
	declaration *regexp.Regexp
	definition  string
}

// what each fixture shares: the ui thread's watch, the disk a test holds as a
// slow disk does (a barrier, not a sleep), mutex_ as a pass holds it, a holder
// thread, the ui thread's queue, and the call that is made on a new ui thread
// and reports whether it answered or what it waits on
const uiWaitPrelude = `#include <chrono>
#include <condition_variable>
#include <coroutine>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <functional>
#include <future>
#include <map>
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

using urnw::CoalescedWorker;
using urnw::OrderedWorker;

template <typename... Args>
void LogWarn(const char*, Args&&...) {}
template <typename... Args>
void LogInfo(const char*, Args&&...) {}

// what the ui thread waits on, told to the test's main thread: only the ui
// thread's waits count
struct Watch {
  std::mutex lock;
  std::condition_variable changed;
  std::thread::id ui;
  int mutexWaiting = 0;
  int diskWaiting = 0;
  bool done = false;
  bool answered = false;

  void Reset(std::thread::id thread) {
    std::lock_guard<std::mutex> guard(lock);
    ui = thread;
    mutexWaiting = 0;
    diskWaiting = 0;
    done = false;
    answered = false;
  }
  void Count(int& counter, int delta) {
    {
      std::lock_guard<std::mutex> guard(lock);
      if (ui != std::this_thread::get_id()) return;
      counter += delta;
    }
    changed.notify_all();
  }
};
Watch watch;

// the disk: a file read or written, DPAPI's unprotect. A test holds it as a
// slow disk does; the ui thread's use of it is told
struct Disk {
  std::mutex held;
  void Use() {
    if (held.try_lock()) {
      held.unlock();
      return;
    }
    watch.Count(watch.diskWaiting, 1);
    held.lock();
    held.unlock();
    watch.Count(watch.diskWaiting, -1);
  }
};
Disk disk;

// mutex_ as a pass holds it
struct SessionLock {
  std::mutex held;
  void lock() {
    if (held.try_lock()) return;
    watch.Count(watch.mutexWaiting, 1);
    held.lock();
    watch.Count(watch.mutexWaiting, -1);
  }
  void unlock() { held.unlock(); }
};

// a thread that holds lock from construction to Release
class Holder {
 public:
  explicit Holder(std::mutex& lock) {
    std::promise<void> held;
    std::future<void> heldFuture = held.get_future();
    thread_ = std::thread([&lock, held = std::move(held), release = release_.get_future()]() mutable {
      lock.lock();
      held.set_value();
      release.wait();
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

// the ui thread's queue (DispatcherQueue): what is enqueued runs when the test
// runs it
struct UiTasks {
  std::mutex lock;
  std::condition_variable changed;
  std::vector<std::function<void()>> pending;
  void Add(std::function<void()> task) {
    {
      std::lock_guard<std::mutex> guard(lock);
      pending.push_back(std::move(task));
    }
    changed.notify_all();
  }
  void RunAll() {
    std::vector<std::function<void()>> run;
    {
      std::lock_guard<std::mutex> guard(lock);
      run.swap(pending);
    }
    for (auto& task : run) task();
  }
  bool WaitFor(size_t count) {
    std::unique_lock<std::mutex> guard(lock);
    return changed.wait_for(guard, std::chrono::seconds(30), [&] { return count <= pending.size(); });
  }
};
struct UiQueue {
  std::shared_ptr<UiTasks> tasks = std::make_shared<UiTasks>();
  bool TryEnqueue(std::function<void()> task) const {
    tasks->Add(std::move(task));
    return true;
  }
};

// makes the call on a new ui thread and reports whether it answered, or what
// it waits on, whileHeld saying what is held meanwhile; release ends that hold
// once the call settled
bool Answers(const char* name, const std::function<bool()>& call, const char* whileHeld,
             const std::function<void()>& release) {
  std::promise<std::thread::id> started;
  std::promise<void> go;
  std::thread ui([&] {
    started.set_value(std::this_thread::get_id());
    go.get_future().wait();
    const bool ok = call();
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
      return watch.done || 0 < watch.mutexWaiting || 0 < watch.diskWaiting;
    });
    if (!settled) {
      std::printf("%s: neither answered nor waited %s in 30 s\n", name, whileHeld);
    } else if (!watch.done && 0 < watch.mutexWaiting) {
      std::printf("%s: waits on mutex_ %s\n", name, whileHeld);
    } else if (!watch.done) {
      std::printf("%s: waits on the disk %s\n", name, whileHeld);
    } else if (!watch.answered) {
      std::printf("%s: wrong answer %s\n", name, whileHeld);
    } else {
      std::printf("%s: answered %s\n", name, whileHeld);
      passed = true;
    }
  }
  // what held it ends; a call that waited goes on and ends too
  release();
  ui.join();
  return passed;
}
`

// builds a fixture and runs it; the error is the program's. the context bound
// only ends a run that hangs
func runUiWaitFixture(t *testing.T, name, source string, extra ...string) (string, error) {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("ui thread tests require a C++20 compiler: ", err)
	}
	dir := t.TempDir()
	cpp := filepath.Join(dir, name+".cpp")
	program := filepath.Join(dir, name)
	if err := os.WriteFile(cpp, []byte(source), 0600); err != nil {
		t.Fatal(err)
	}
	root := repositoryRoot(t)
	args := []string{"-std=c++20", "-pthread", "-Wall", "-Wextra", "-Werror",
		"-I", filepath.Join(root, "app", "src", "App"), "-I", filepath.Join(root, "app", "src", "Common")}
	args = append(args, extra...)
	args = append(args, cpp, "-o", program)
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build %s: %v\n%s", name, err, output)
	}
	ctx, cancel := context.WithTimeout(context.Background(), 3*time.Minute)
	defer cancel()
	output, err := exec.CommandContext(ctx, program).CombinedOutput()
	return string(output), err
}

func fillFixture(fixture string, parts map[string]string) string {
	for placeholder, text := range parts {
		fixture = strings.Replace(fixture, placeholder, text, 1)
	}
	return fixture
}

// ---- the saved settings the pages read ------------------------------------

var storedSettingsGetters = []uiWaitPart{
	{"StoredKillSwitch", regexp.MustCompile(`bool StoredKillSwitch\(\)[^;{]*;`), "bool SdkHost::StoredKillSwitch("},
	{"StoredProvideControlMode", regexp.MustCompile(`std::string StoredProvideControlMode\(\)[^;{]*;`),
		"std::string SdkHost::StoredProvideControlMode("},
	{"StoredPerformanceSettings", regexp.MustCompile(`PerformanceSettings StoredPerformanceSettings\(\)[^;{]*;`),
		"PerformanceSettings SdkHost::StoredPerformanceSettings("},
	{"CurrentAppRules", regexp.MustCompile(`std::vector<AppRule> CurrentAppRules\(\)[^;{]*;`),
		"std::vector<AppRule> SdkHost::CurrentAppRules("},
	{"FavoriteLocations", regexp.MustCompile(`std::vector<urnet::ConnectLocation> FavoriteLocations\(\)[^;{]*;`),
		"std::vector<urnet::ConnectLocation> SdkHost::FavoriteLocations("},
	{"ExcludedExitLocations", regexp.MustCompile(`std::vector<urnet::ConnectLocation> ExcludedExitLocations\(\)[^;{]*;`),
		"std::vector<urnet::ConnectLocation> SdkHost::ExcludedExitLocations("},
}

var storedSettingsUsed = uiWaitPart{"LocalStateForRead",
	regexp.MustCompile(`std::shared_ptr<const urnet::LocalState> LocalStateForRead\(\)[^;{]*;`),
	"std::shared_ptr<const urnet::LocalState> SdkHost::LocalStateForRead("}

// the published read, which the fixture takes when SdkHost.h declares it
var storedSettingsReader = []uiWaitPart{
	{"ReadStoredSettingsFrom", regexp.MustCompile(`static StoredSettings ReadStoredSettingsFrom\([^;{]*;`),
		"SdkHost::StoredSettings SdkHost::ReadStoredSettingsFrom("},
	{"BeginStoredSettingsRead", regexp.MustCompile(`std::uint64_t BeginStoredSettingsRead\(\)[^;{]*;`),
		"std::uint64_t SdkHost::BeginStoredSettingsRead("},
	{"PublishStoredSettings", regexp.MustCompile(`void PublishStoredSettings\([^;{]*;`),
		"void SdkHost::PublishStoredSettings("},
	{"ReadStoredSettings", regexp.MustCompile(`void ReadStoredSettings\(\)[^;{]*;`), "void SdkHost::ReadStoredSettings("},
}

// the exit location preferences' writes and the page's notice, which the
// fixture takes when SdkHost.h declares the notice
var exitLocationSetters = []uiWaitPart{
	{"PostFileWork", regexp.MustCompile(`void PostFileWork\([^;{]*;`), "void SdkHost::PostFileWork("},
	{"SetFavoriteLocation", regexp.MustCompile(`void SetFavoriteLocation\([^;{]*;`), "void SdkHost::SetFavoriteLocation("},
	{"SetExcludedExitLocation", regexp.MustCompile(`void SetExcludedExitLocation\([^;{]*;`),
		"void SdkHost::SetExcludedExitLocation("},
	{"SetExitLocationPreferencesHandler", regexp.MustCompile(`void SetExitLocationPreferencesHandler\([^;{]*;`),
		"void SdkHost::SetExitLocationPreferencesHandler("},
}

const samePlacesSignature = "bool SamePlaces("

var (
	storedSettingsType    = regexp.MustCompile(`(?s)\n  struct StoredSettings \{.*?\n  \};`)
	storedSettingsMembers = regexp.MustCompile(`(?m)^  [^\n]*\b(storedSettings\w*|onExitLocationPreferences)_[^\n]*;[ \t]*$`)
	settingsTypes         = []*regexp.Regexp{
		regexp.MustCompile(`enum class ConnectionMode \{[^}]*\};`),
		regexp.MustCompile(`(?s)\nstruct PerformanceSettings \{.*?\n\};`),
		regexp.MustCompile(`(?s)\nstruct AppRule \{.*?\n\};`),
	}
)

const storedSettingsRevisionCheck = "if (revision <= storedSettingsPublished_) return;"

// A host with the real getters, the published read and the conversion of a
// profile, over a LocalState whose getters each read a file: the disk. Each
// getter is asked on a ui thread while a slow disk is held: it must answer what
// was read last. Then a setter's write and its read on the write worker reach
// the getters, and a read held between its read and its publish while a newer
// one (a sign-out's) publishes is dropped.
const storedSettingsFixture = uiWaitPrelude + `
namespace urnet {
struct WindowSizeSettings {
  int64_t window_size_min = 0;
  int64_t window_size_max = 0;
};
struct PerformanceProfile {
  std::string window_type;
  std::optional<WindowSizeSettings> window_size;
  bool allow_direct = false;
  bool post_quantum_encryption = false;
};
inline const std::string WindowTypeAuto = "auto";
inline const std::string WindowTypeQuality = "quality";
inline const std::string WindowTypeSpeed = "speed";
inline std::optional<PerformanceProfile> defaultPerformanceProfile() {
  PerformanceProfile profile;
  profile.window_type = WindowTypeAuto;
  profile.post_quantum_encryption = true;
  return profile;
}
// the sdk's reading of a profile as Fixed IP's, as it reads its own
inline bool isFixedIpPerformanceProfile(std::optional<PerformanceProfile> const& profile) {
  return profile && profile->window_size && profile->window_size->window_size_min == 1 &&
         profile->window_size->window_size_max == 1;
}
struct BlockActionOverride {
  struct Route {
    bool Local = false;
  };
  std::optional<std::vector<std::string>> AppIds;
  std::optional<Route> RouteOverride;
};
using BlockActionOverrideList = std::vector<BlockActionOverride>;
// the sdk's reading of a rule's mode (SplitRuleModeOf), for an app rule
inline std::string splitRuleModeOf(const BlockActionOverride& over) {
  return over.RouteOverride && over.RouteOverride->Local ? "bypass" : "include";
}
struct ConnectLocationId {
  std::optional<std::string> client_id;
  std::optional<std::string> location_id;
  std::optional<std::string> location_group_id;
  std::optional<bool> best_available;
};
struct ConnectLocation {
  std::optional<ConnectLocationId> connect_location_id;
  std::optional<std::string> name;
  std::optional<std::string> location_type;
};
using ConnectLocationList = std::vector<ConnectLocation>;

// the space's saved settings, each a file. A read can be held after it read,
// as the scheduler can park a reader between its read and its publish
struct SettingsStore {
  std::mutex lock;
  bool routeLocal = true;
  std::string provideControlMode = "auto";
  std::optional<PerformanceProfile> profile;
  std::optional<BlockActionOverrideList> overrides;
  std::optional<ConnectLocationList> favorites;
  std::optional<ConnectLocationList> excluded;
  // the excluded places the connection found each time it was told
  std::vector<size_t> connectionSaw;

  std::mutex gateLock;
  std::condition_variable gateChanged;
  bool holdNext = false;
  bool holding = false;
  bool released = false;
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

class LocalState {
 public:
  explicit LocalState(std::shared_ptr<SettingsStore> store) : store_(std::move(store)) {}
  bool getRouteLocal() const {
    disk.Use();
    std::lock_guard<std::mutex> guard(store_->lock);
    return store_->routeLocal;
  }
  std::string getProvideControlMode() const {
    disk.Use();
    std::lock_guard<std::mutex> guard(store_->lock);
    return store_->provideControlMode;
  }
  std::optional<PerformanceProfile> getPerformanceProfile() const {
    disk.Use();
    std::lock_guard<std::mutex> guard(store_->lock);
    return store_->profile;
  }
  std::optional<BlockActionOverrideList> getBlockActionOverrides() const {
    disk.Use();
    std::optional<BlockActionOverrideList> overrides;
    {
      std::lock_guard<std::mutex> guard(store_->lock);
      overrides = store_->overrides;
    }
    store_->AfterRead();
    return overrides;
  }
  std::optional<ConnectLocationList> getFavoriteLocations() const { return Read(store_->favorites); }
  std::optional<ConnectLocationList> getExcludedExitLocations() const { return Read(store_->excluded); }
  void addFavoriteLocation(const std::optional<ConnectLocation>& location) const { Add(store_->favorites, location); }
  void removeFavoriteLocation(const std::optional<ConnectLocation>& location) const {
    Remove(store_->favorites, location);
  }
  void addExcludedExitLocation(const std::optional<ConnectLocation>& location) const {
    Add(store_->excluded, location);
  }
  void removeExcludedExitLocation(const std::optional<ConnectLocation>& location) const {
    Remove(store_->excluded, location);
  }

 private:
  std::optional<ConnectLocationList> Read(const std::optional<ConnectLocationList>& list) const {
    disk.Use();
    std::lock_guard<std::mutex> guard(store_->lock);
    return list;
  }
  // the newest first
  void Add(std::optional<ConnectLocationList>& list, const std::optional<ConnectLocation>& location) const {
    disk.Use();
    std::lock_guard<std::mutex> guard(store_->lock);
    if (!list) list = ConnectLocationList{};
    list->insert(list->begin(), *location);
  }
  void Remove(std::optional<ConnectLocationList>& list, const std::optional<ConnectLocation>& location) const {
    disk.Use();
    std::lock_guard<std::mutex> guard(store_->lock);
    if (!list) return;
    std::erase_if(*list, [&](const ConnectLocation& kept) { return kept.name == location->name; });
  }
  std::shared_ptr<SettingsStore> store_;
};

// what a connection makes of the excluded places when it is told
class ConnectViewController {
 public:
  explicit ConnectViewController(std::shared_ptr<SettingsStore> store) : store_(std::move(store)) {}
  void excludedExitLocationsChanged() {
    std::lock_guard<std::mutex> guard(store_->lock);
    store_->connectionSaw.push_back(store_->excluded ? store_->excluded->size() : 0);
  }

 private:
  std::shared_ptr<SettingsStore> store_;
};
}  // namespace urnet

/*types*/

/*free*/

struct SdkHost {
/*nested*/
/*declarations*/

  std::optional<urnet::LocalState> localState_;
  mutable std::mutex localStateReadMutex_;
  std::shared_ptr<const urnet::LocalState> localStateRead_;
/*members*/
/*setterMembers*/
};

/*definitions*/

namespace {
urnet::ConnectLocation Place(const std::string& id, const std::string& name) {
  urnet::ConnectLocation place;
  place.connect_location_id = urnet::ConnectLocationId{std::nullopt, id, std::nullopt, std::nullopt};
  place.name = name;
  place.location_type = "country";
  return place;
}
// the account's settings as the getters show them
[[maybe_unused]] std::string Shown(SdkHost& host) {
  const PerformanceSettings settings = host.StoredPerformanceSettings();
  return std::string("kill switch ") + (host.StoredKillSwitch() ? "on" : "off") + ", provide " +
         host.StoredProvideControlMode() + ", mode " + std::to_string(static_cast<int>(settings.mode)) +
         ", " + std::to_string(host.CurrentAppRules().size()) + " app rules";
}
void Save(urnet::SettingsStore& store, bool killSwitch, const std::string& provideMode, bool web, bool rule) {
  std::lock_guard<std::mutex> guard(store.lock);
  store.routeLocal = !killSwitch;
  store.provideControlMode = provideMode;
  store.profile.reset();
  if (web) {
    urnet::PerformanceProfile profile;
    profile.window_type = urnet::WindowTypeQuality;
    profile.window_size = urnet::WindowSizeSettings{2, 4};
    profile.post_quantum_encryption = true;
    store.profile = profile;
  }
  store.overrides.reset();
  if (rule) {
    urnet::BlockActionOverride bypass;
    bypass.AppIds = std::vector<std::string>{"C:\\Example\\example.exe"};
    bypass.RouteOverride = urnet::BlockActionOverride::Route{true};
    store.overrides = urnet::BlockActionOverrideList{bypass};
  }
}
}  // namespace

int main() {
  auto store = std::make_shared<urnet::SettingsStore>();
  // the account's saved settings: the kill switch on, providing always, the
  // web mode with post-quantum, one app bypassing the tunnel, a favorite and
  // an excluded place
  Save(*store, true, "always", true, true);
  store->favorites = urnet::ConnectLocationList{Place("example-favorite", "Example favorite")};
  store->excluded = urnet::ConnectLocationList{Place("example-excluded", "Example excluded")};
  int failures = 0;
  {
    SdkHost host;
    host.localState_.emplace(store);
    host.localStateRead_ = std::make_shared<const urnet::LocalState>(store);
/*seed*/

    const std::vector<std::pair<const char*, std::function<bool()>>> reads = {
        {"StoredKillSwitch", [&host] { return host.StoredKillSwitch(); }},
        {"StoredProvideControlMode", [&host] { return host.StoredProvideControlMode() == "always"; }},
        {"StoredPerformanceSettings",
         [&host] {
           const PerformanceSettings settings = host.StoredPerformanceSettings();
           return settings.mode == ConnectionMode::Web && settings.postQuantum && !settings.fixedIp;
         }},
        {"CurrentAppRules",
         [&host] {
           const std::vector<AppRule> rules = host.CurrentAppRules();
           return rules.size() == 1 && rules[0].imagePath == "C:\\Example\\example.exe" &&
                  rules[0].mode == "bypass";
         }},
        {"FavoriteLocations",
         [&host] {
           const std::vector<urnet::ConnectLocation> favorites = host.FavoriteLocations();
           return favorites.size() == 1 && favorites[0].name == "Example favorite";
         }},
        {"ExcludedExitLocations",
         [&host] {
           const std::vector<urnet::ConnectLocation> excluded = host.ExcludedExitLocations();
           return excluded.size() == 1 && excluded[0].name == "Example excluded";
         }},
    };
    for (auto const& [name, call] : reads) {
      Holder slowDisk(disk.held);
      if (!Answers(name, call, "while a slow disk holds the settings' files", [&] { slowDisk.Release(); })) {
        ++failures;
      }
    }
/*phases*/
/*setters*/
  }
  return failures == 0 ? 0 : 1;
}
`

const storedSettingsSeed = `    // Initialize's read, before any page asks
    host.ReadStoredSettings();`

const storedSettingsPhases = `
    // the getters' reads again off the ui thread are waited out; nothing reads
    // in the background after
    host.storedSettingsReader_.Stop();

    // a setter's write, then its read on the write worker (SetKillSwitch and
    // its siblings): the ui reads what it wrote
    Save(*store, false, "never", false, false);
    std::thread writer([&] { host.ReadStoredSettings(); });
    writer.join();
    if (host.StoredKillSwitch() || host.StoredProvideControlMode() != "never" ||
        host.StoredPerformanceSettings().mode != ConnectionMode::Auto || !host.CurrentAppRules().empty()) {
      std::printf("the ui reads the settings from before a write it read after: %s\n", Shown(host).c_str());
      ++failures;
    }

    // a read begun before a sign-out's wipe, held between its read and its
    // publish, lands after the sign-out tail's read published the defaults: it
    // is dropped
    Save(*store, true, "always", true, true);
    store->HoldNextRead();
    std::thread stale([&] { host.ReadStoredSettings(); });
    if (!store->WaitHolding()) {
      std::printf("the read begun before the sign-out never read in 30 s\n");
      ++failures;
    }
    Save(*store, false, "auto", false, false);
    std::thread tail([&] { host.ReadStoredSettings(); });
    tail.join();
    store->ReleaseHeld();
    stale.join();
    if (host.StoredKillSwitch() || host.StoredProvideControlMode() != "auto" || !host.CurrentAppRules().empty()) {
      std::printf("a read that landed after a newer one showed what it read: %s\n", Shown(host).c_str());
      ++failures;
    }
`

// what the host takes for the exit location preferences' writes: the file
// worker, and as much of the write worker, mutex_ and the connection as the
// excluded places' change uses
const exitLocationSetterMembers = `  SessionLock mutex_;
  std::optional<urnet::ConnectViewController> connectVc_;
  std::vector<std::string> writes;
  // the write worker, run there and then: the change's job takes mutex_
  void PostWrite(const char* what, std::function<void()> job) {
    writes.push_back(what);
    job();
  }
  OrderedWorker fileWorker_;`

// A favorite kept and a place excluded while a slow disk holds the files: each
// answers, and the write and the read after it land on the file worker before
// done; the page is told once for each, and not for a read that found the
// places as they were; the connection applies the excluded place after its
// write.
const exitLocationSetterPhases = `
    host.connectVc_.emplace(store);
    std::mutex toldLock;
    int told = 0;
    host.SetExitLocationPreferencesHandler([&] {
      std::lock_guard<std::mutex> guard(toldLock);
      ++told;
    });
    const auto toldCount = [&] {
      std::lock_guard<std::mutex> guard(toldLock);
      return told;
    };
    std::promise<void> favorited;
    {
      Holder slowDisk(disk.held);
      if (!Answers("SetFavoriteLocation",
                   [&] {
                     host.SetFavoriteLocation(Place("example-second", "Example second"), true,
                                              [&] { favorited.set_value(); });
                     return true;
                   },
                   "while a slow disk holds the settings' files", [&] { slowDisk.Release(); })) {
        ++failures;
      }
    }
    if (favorited.get_future().wait_for(std::chrono::seconds(30)) != std::future_status::ready) {
      std::printf("SetFavoriteLocation: its done never came\n");
      ++failures;
    } else if (host.FavoriteLocations().size() != 2) {
      std::printf("SetFavoriteLocation: its done came before the favorite showed\n");
      ++failures;
    } else if (toldCount() != 1) {
      std::printf("the page was told %d times of a favorite kept, not once\n", toldCount());
      ++failures;
    }
    // a render reads them again: a read that found them as they were tells no
    // one, or each render would set off another
    host.ReadStoredSettings();
    if (toldCount() != 1) {
      std::printf("a read that found the places as they were told the page\n");
      ++failures;
    }
    std::promise<void> excludedDone;
    {
      Holder slowDisk(disk.held);
      if (!Answers("SetExcludedExitLocation",
                   [&] {
                     host.SetExcludedExitLocation(Place("example-second", "Example second"), true,
                                                  [&] { excludedDone.set_value(); });
                     return true;
                   },
                   "while a slow disk holds the settings' files", [&] { slowDisk.Release(); })) {
        ++failures;
      }
    }
    if (excludedDone.get_future().wait_for(std::chrono::seconds(30)) != std::future_status::ready) {
      std::printf("SetExcludedExitLocation: its done never came\n");
      ++failures;
    } else if (host.ExcludedExitLocations().size() != 2) {
      std::printf("SetExcludedExitLocation: its done came before the place showed excluded\n");
      ++failures;
    } else if (toldCount() != 2) {
      std::printf("the page was told %d times of a favorite kept and a place excluded, not twice\n", toldCount());
      ++failures;
    }
    // the file worker's jobs end, and with them the change they posted
    host.fileWorker_.Stop();
    {
      std::lock_guard<std::mutex> guard(store->lock);
      if (host.writes != std::vector<std::string>{"excluded exit locations changed"} ||
          store->connectionSaw != std::vector<size_t>{2}) {
        std::printf("the excluded place reached the connection %zu times, through %zu writes\n",
                    store->connectionSaw.size(), host.writes.size());
        ++failures;
      }
    }
`

type storedSettingsSources struct {
	parts   map[string]string
	used    []string
	calls   []string
	setters []string
	reader  bool
	notice  bool
}

func readStoredSettingsSources(t *testing.T) storedSettingsSources {
	t.Helper()
	header := stripComments(readAppSource(t, "SdkHost.h"))
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	sources := storedSettingsSources{parts: map[string]string{}}
	declarations := []string{}
	declare := func(part uiWaitPart) {
		declaration := part.declaration.FindString(header)
		if declaration == "" {
			t.Fatalf("SdkHost.h no longer declares %s", part.name)
		}
		declarations = append(declarations, "  "+declaration)
	}
	types := []string{}
	for _, pattern := range settingsTypes {
		found := pattern.FindString(header)
		if found == "" {
			t.Fatalf("SdkHost.h no longer declares %s", pattern)
		}
		types = append(types, found)
	}
	sources.parts["/*types*/"] = strings.Join(types, "\n")
	free := []string{definitionBody(t, "SdkHost.cpp", host, "PerformanceSettings PerformanceSettingsFrom(")}
	if strings.Contains(host, samePlacesSignature) {
		free = append(free, definitionBody(t, "SdkHost.cpp", host, samePlacesSignature))
	}
	sources.parts["/*free*/"] = strings.Join(free, "\n")
	declare(storedSettingsUsed)
	sources.used = append(sources.used, definitionBody(t, "SdkHost.cpp", host, storedSettingsUsed.definition))
	for _, part := range storedSettingsGetters {
		declare(part)
		sources.calls = append(sources.calls, definitionBody(t, "SdkHost.cpp", host, part.definition))
	}
	sources.reader = storedSettingsReader[len(storedSettingsReader)-1].declaration.MatchString(header)
	members := []string{}
	nested := ""
	if sources.reader {
		nested = storedSettingsType.FindString(header)
		if nested == "" {
			t.Fatal("SdkHost.h declares ReadStoredSettings but not struct StoredSettings")
		}
		for _, part := range storedSettingsReader {
			declare(part)
			sources.used = append(sources.used, definitionBody(t, "SdkHost.cpp", host, part.definition))
		}
		members = storedSettingsMembers.FindAllString(header, -1)
		for _, want := range []string{"storedSettingsMutex_", "storedSettings_", "storedSettingsBegun_",
			"storedSettingsPublished_", "storedSettingsReader_"} {
			if !regexp.MustCompile(`\b` + want + `\b`).MatchString(strings.Join(members, "\n")) {
				t.Fatalf("SdkHost.h declares ReadStoredSettings but not %s", want)
			}
		}
	}
	sources.notice = sources.reader && exitLocationSetters[len(exitLocationSetters)-1].declaration.MatchString(header)
	if sources.notice {
		for _, part := range exitLocationSetters {
			declare(part)
			sources.setters = append(sources.setters, definitionBody(t, "SdkHost.cpp", host, part.definition))
		}
		if !regexp.MustCompile(`\bonExitLocationPreferences_\b`).MatchString(strings.Join(members, "\n")) {
			t.Fatal("SdkHost.h declares SetExitLocationPreferencesHandler but not onExitLocationPreferences_")
		}
		sources.parts["/*setterMembers*/"] = exitLocationSetterMembers
	}
	sources.parts["/*nested*/"] = nested
	sources.parts["/*declarations*/"] = strings.Join(declarations, "\n")
	sources.parts["/*members*/"] = strings.Join(members, "\n")
	return sources
}

func runStoredSettings(t *testing.T, sources storedSettingsSources, used, calls []string) (string, error) {
	t.Helper()
	return runStoredSettingsWith(t, sources, used, calls, sources.setters)
}

func runStoredSettingsWith(t *testing.T, sources storedSettingsSources, used, calls, setters []string) (string, error) {
	t.Helper()
	definitions := append(append(append([]string{}, used...), calls...), setters...)
	parts := map[string]string{"/*definitions*/": strings.Join(definitions, "\n"),
		"/*seed*/": "", "/*phases*/": "", "/*setters*/": "", "/*setterMembers*/": ""}
	for placeholder, text := range sources.parts {
		parts[placeholder] = text
	}
	if sources.reader {
		parts["/*seed*/"], parts["/*phases*/"] = storedSettingsSeed, storedSettingsPhases
	}
	if sources.notice {
		parts["/*setters*/"] = exitLocationSetterPhases
	}
	return runUiWaitFixture(t, "stored-settings", fillFixture(storedSettingsFixture, parts))
}

func TestStoredSettingsReadsDoNotWaitOnTheDisk(t *testing.T) {
	t.Parallel()
	sources := readStoredSettingsSources(t)
	if !sources.reader {
		t.Error("SdkHost.h does not declare ReadStoredSettings: the pages' saved settings have no reader off the UI thread")
	}
	if !sources.notice {
		t.Error("SdkHost.h does not declare SetExitLocationPreferencesHandler: the favorites' and the excluded places' " +
			"writes are not off the UI thread, and no page is told when a read changes them")
	}
	output, err := runStoredSettings(t, sources, sources.used, sources.calls)
	if err != nil {
		t.Fatalf("stored settings reads: %v\n%s", err, output)
	}
	t.Logf("%s", output)

	// the control: the getters reading the LocalState again, as they did, are
	// caught waiting on the disk
	readThrough := map[string]string{
		"StoredKillSwitch": "bool SdkHost::StoredKillSwitch() {\n" +
			"  if (localState_) return !localState_->getRouteLocal();\n  return false;\n}\n",
		"StoredProvideControlMode": "std::string SdkHost::StoredProvideControlMode() {\n" +
			"  if (localState_) return localState_->getProvideControlMode();\n  return \"never\";\n}\n",
		"StoredPerformanceSettings": "PerformanceSettings SdkHost::StoredPerformanceSettings() {\n" +
			"  std::optional<urnet::PerformanceProfile> profile;\n" +
			"  if (localState_) profile = localState_->getPerformanceProfile();\n" +
			"  return PerformanceSettingsFrom(profile);\n}\n",
		"CurrentAppRules": "std::vector<AppRule> SdkHost::CurrentAppRules() {\n" +
			"  std::vector<AppRule> rules;\n" +
			"  if (const auto localState = LocalStateForRead()) {\n" +
			"    if (auto list = localState->getBlockActionOverrides()) {\n" +
			"      for (const auto& over : *list) {\n" +
			"        if (!over.AppIds || over.AppIds->empty()) continue;\n" +
			"        rules.push_back(AppRule{over.AppIds->front(), urnet::splitRuleModeOf(over)});\n" +
			"      }\n    }\n  }\n  return rules;\n}\n",
		"FavoriteLocations": "std::vector<urnet::ConnectLocation> SdkHost::FavoriteLocations() {\n" +
			"  if (localState_) {\n    if (auto favorites = localState_->getFavoriteLocations()) return *favorites;\n  }\n" +
			"  return {};\n}\n",
		"ExcludedExitLocations": "std::vector<urnet::ConnectLocation> SdkHost::ExcludedExitLocations() {\n" +
			"  if (localState_) {\n    if (auto excluded = localState_->getExcludedExitLocations()) return *excluded;\n  }\n" +
			"  return {};\n}\n",
	}
	calls := []string{}
	for _, getter := range storedSettingsGetters {
		calls = append(calls, readThrough[getter.name])
	}
	output, err = runStoredSettings(t, sources, sources.used, calls)
	if err == nil {
		t.Fatalf("getters that read the files passed: the fixture no longer catches the wait\n%s", output)
	}
	for _, getter := range storedSettingsGetters {
		if !strings.Contains(output, getter.name+": waits on the disk while a slow disk holds the settings' files") {
			t.Errorf("the control did not catch %s waiting on the disk\n%s", getter.name, output)
		}
	}

	// the control: a publish that shows every read is caught showing a read
	// that landed after a newer one
	if !sources.reader {
		return
	}
	stale := append([]string{}, sources.used...)
	checks := 0
	for i, definition := range stale {
		if strings.Contains(definition, "SdkHost::PublishStoredSettings(") {
			checks = strings.Count(definition, storedSettingsRevisionCheck)
			stale[i] = strings.Replace(definition, storedSettingsRevisionCheck, "", 1)
		}
	}
	if checks != 1 {
		t.Fatalf("SdkHost::PublishStoredSettings has %d of %q: update this control", checks, storedSettingsRevisionCheck)
	}
	output, err = runStoredSettings(t, sources, stale, sources.calls)
	if err == nil {
		t.Fatalf("a publish of every read passed: the fixture no longer catches a stale read\n%s", output)
	}
	if !strings.Contains(output, "a read that landed after a newer one showed what it read") {
		t.Errorf("the control did not catch the stale read\n%s", output)
	}

	if !sources.notice {
		return
	}
	// the control: a favorite written on the ui thread, as it was, is caught
	// waiting on the disk
	inline := append([]string{}, sources.setters...)
	replaced := 0
	for i, definition := range inline {
		if strings.Contains(definition, "SdkHost::SetFavoriteLocation(") {
			inline[i] = "void SdkHost::SetFavoriteLocation(const urnet::ConnectLocation& location, bool favorite,\n" +
				"                                  std::function<void()> done) {\n" +
				"  if (localState_) {\n" +
				"    if (favorite) {\n      localState_->addFavoriteLocation(location);\n" +
				"    } else {\n      localState_->removeFavoriteLocation(location);\n    }\n  }\n" +
				"  ReadStoredSettings();\n  if (done) done();\n}\n"
			replaced++
		}
	}
	if replaced != 1 {
		t.Fatalf("found SdkHost::SetFavoriteLocation %d times: update this control", replaced)
	}
	output, err = runStoredSettingsWith(t, sources, sources.used, sources.calls, inline)
	if err == nil {
		t.Fatalf("a favorite written on the ui thread passed: the fixture no longer catches the wait\n%s", output)
	}
	if !strings.Contains(output, "SetFavoriteLocation: waits on the disk while a slow disk holds the settings' files") {
		t.Errorf("the control did not catch the favorite's write waiting on the disk\n%s", output)
	}

	// the control: a publish that tells the page of every read is caught
	// telling it of one that found the places as they were (a render, which
	// reads them again, would set off another)
	free := sources.parts["/*free*/"]
	samePlaces := strings.Index(free, samePlacesSignature)
	if samePlaces < 0 {
		t.Fatal("SdkHost.cpp declares SetExitLocationPreferencesHandler but not SamePlaces: update this control")
	}
	always := sources
	always.parts = map[string]string{}
	for placeholder, text := range sources.parts {
		always.parts[placeholder] = text
	}
	always.parts["/*free*/"] = free[:samePlaces] + "bool SamePlaces(std::vector<urnet::ConnectLocation> const&,\n" +
		"                std::vector<urnet::ConnectLocation> const&) {\n  return false;\n}\n"
	output, err = runStoredSettings(t, always, always.used, always.calls)
	if err == nil {
		t.Fatalf("a publish that tells of every read passed: the fixture no longer catches it\n%s", output)
	}
	if !strings.Contains(output, "a read that found the places as they were told the page") {
		t.Errorf("the control did not catch the page told of an unchanged read\n%s", output)
	}
}

// ---- the instant account's confirm -----------------------------------------

var confirmInstantParts = []uiWaitPart{
	{"PostWrite", regexp.MustCompile(`void PostWrite\([^;{]*;`), "void SdkHost::PostWrite("},
	{"ConfirmInstantAccount", regexp.MustCompile(`void ConfirmInstantAccount\([^;{]*;`), "void SdkHost::ConfirmInstantAccount("},
}

// The confirm is made on a ui thread while a bring-up holds mutex_: it must
// answer. Then the write worker takes it, after the bring-up: Authenticating,
// then the registration (which takes mutex_ again) with the held credential;
// a second confirm finds nothing held and says so.
const confirmInstantFixture = uiWaitPrelude + `
enum class AuthState { LoggedOut, Authenticating, LoggedIn, Error };
struct AuthResult {
  bool ok = false;
  bool verification_required = false;
  std::string error;
};

struct Steps {
  std::mutex lock;
  std::vector<std::string> made;
  void Add(std::string step) {
    std::lock_guard<std::mutex> guard(lock);
    made.push_back(std::move(step));
  }
};
Steps steps;

struct SdkHost {
/*declarations*/

  SessionLock mutex_;
  std::optional<std::string> pendingInstantJwt_;
  std::uint64_t pendingInstantEpoch_ = 0;
  bool SetRegistrationAuthState(std::uint64_t epoch, AuthState state, const std::string& = {}) {
    steps.Add(std::string(state == AuthState::Authenticating ? "authenticating " : "state ") + std::to_string(epoch));
    return true;
  }
  // the registration takes mutex_ again
  void RegisterNetworkClient(const std::string& jwt, std::function<void(AuthResult)> done, std::uint64_t epoch) {
    std::scoped_lock lock(mutex_);
    steps.Add("register " + jwt + " " + std::to_string(epoch));
    if (done) done(AuthResult{true, false, ""});
  }
  // the saved new account's phrase mark (owner decision 10), its own leaf lock
  void NoteRecoveryPhraseConfirmed(const std::string&) {}
  OrderedWorker writer_;
};

/*definitions*/

int main() {
  int failures = 0;
  {
    SdkHost host;
    host.pendingInstantJwt_ = "example-instant-jwt";
    host.pendingInstantEpoch_ = 7;
    const auto done = [](AuthResult result) { steps.Add(result.ok ? "answered ok" : "answered " + result.error); };
    {
      Holder bringUp(host.mutex_.held);
      if (!Answers("ConfirmInstantAccount",
                   [&] {
                     host.ConfirmInstantAccount(done);
                     return true;
                   },
                   "while a bring-up holds mutex_", [&] { bringUp.Release(); })) {
        ++failures;
      }
    }
    host.ConfirmInstantAccount(done);
    // the worker's confirms run, in the order asked
    host.writer_.Stop();
  }
  const std::vector<std::string> want = {"authenticating 7", "register example-instant-jwt 7", "answered ok",
                                         "answered no instant account is pending"};
  std::lock_guard<std::mutex> guard(steps.lock);
  if (steps.made != want) {
    std::printf("the confirms took these steps:");
    for (const std::string& step : steps.made) std::printf(" [%s]", step.c_str());
    std::printf("\n");
    ++failures;
  }
  return failures == 0 ? 0 : 1;
}
`

func TestConfirmInstantAccountDoesNotWaitOnTheBringUp(t *testing.T) {
	t.Parallel()
	header := stripComments(readAppSource(t, "SdkHost.h"))
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	declarations, definitions := []string{}, []string{}
	for _, part := range confirmInstantParts {
		declaration := part.declaration.FindString(header)
		if declaration == "" {
			t.Fatalf("SdkHost.h no longer declares %s", part.name)
		}
		declarations = append(declarations, "  "+declaration)
		definitions = append(definitions, definitionBody(t, "SdkHost.cpp", host, part.definition))
	}
	run := func(definitions []string) (string, error) {
		return runUiWaitFixture(t, "confirm-instant", fillFixture(confirmInstantFixture, map[string]string{
			"/*declarations*/": strings.Join(declarations, "\n"), "/*definitions*/": strings.Join(definitions, "\n")}))
	}
	output, err := run(definitions)
	if err != nil {
		t.Fatalf("the instant account's confirm: %v\n%s", err, output)
	}
	t.Logf("%s", output)

	// the control: the confirm taking mutex_ first again is caught waiting
	confirm := definitions[len(definitions)-1]
	at := regexp.MustCompile(`\{[ \t]*\n`).FindStringIndex(confirm)
	if at == nil {
		t.Fatal("cannot find the body of ConfirmInstantAccount")
	}
	waiting := append(append([]string{}, definitions[:len(definitions)-1]...),
		confirm[:at[1]]+"  std::scoped_lock controlLock(mutex_);\n"+confirm[at[1]:])
	output, err = run(waiting)
	if err == nil {
		t.Fatalf("a confirm that takes mutex_ passed: the fixture no longer catches the wait\n%s", output)
	}
	if !strings.Contains(output, "ConfirmInstantAccount: waits on mutex_ while a bring-up holds mutex_") {
		t.Errorf("the control did not catch the confirm waiting on mutex_\n%s", output)
	}
}

// ---- the app preferences: a network's first connect, the referral count ---

// what the prefs callers are made with: the app preferences object, as much of
// nlohmann::json as they use, a file the disk holds, and a host whose file
// worker is the real ordered worker
const appPrefsFakes = `
namespace nlohmann {
class json {
 public:
  bool contains(const std::string& key) const { return values_.count(key) != 0; }
  template <typename T>
  T value(const std::string& key, T fallback) const {
    auto it = values_.find(key);
    return it == values_.end() ? fallback : static_cast<T>(it->second);
  }
  std::map<std::string, int64_t> values_;
};
}  // namespace nlohmann

namespace urnw {
struct Prefs {
  std::mutex lock;
  nlohmann::json stored;
};
Prefs prefs;
inline nlohmann::json LoadAppPrefs() {
  disk.Use();
  std::lock_guard<std::mutex> guard(prefs.lock);
  return prefs.stored;
}
template <typename T>
void SaveAppPref(const char* key, const T& value) {
  disk.Use();
  std::lock_guard<std::mutex> guard(prefs.lock);
  prefs.stored.values_[key] = static_cast<int64_t>(value);
}
}  // namespace urnw

namespace urnet {
struct ByJwt {
  std::optional<std::string> UserId;
  std::string NetworkName;
  std::optional<std::string> NetworkId;
  bool GuestMode = false;
  bool Pro = false;
};
}  // namespace urnet

struct Events {
  std::mutex lock;
  int connectFirst = 0;
  void ConnectFirst() {
    std::lock_guard<std::mutex> guard(lock);
    ++connectFirst;
  }
};

// SdkHost as the callers use it: the stored sign-in, the event queue and the
// file worker (PostFileWork)
struct Host {
  Events eventQueue;
  OrderedWorker fileWorker;
  bool eventsReady() const { return true; }
  Events& events() { return eventQueue; }
  std::optional<urnet::ByJwt> ParsedJwt() const {
    urnet::ByJwt jwt;
    jwt.NetworkName = "example";
    jwt.NetworkId = "example-network-id";
    return jwt;
  }
  void PostFileWork(const char*, std::function<void()> job) { fileWorker.Post(std::move(job)); }
};
Host host;
Host& Sdk() { return host; }
`

// MainWindow::NoteConnected, made on a ui thread while the disk is held: it
// must answer. Then the worker asks the memory and keeps it, and the event goes
// back to the ui thread, once; the next stats push for the same network asks
// nothing more and sends nothing.
const noteConnectedFixture = uiWaitPrelude + appPrefsFakes + `
struct MainWindow {
  UiQueue queue;
  std::string firstConnectAsked_;
  UiQueue DispatcherQueue() const { return queue; }
  void NoteConnected();
};

/*definitions*/

int main() {
  int failures = 0;
  MainWindow window;
  {
    Holder slowDisk(disk.held);
    if (!Answers("MainWindow::NoteConnected",
                 [&] {
                   window.NoteConnected();
                   return true;
                 },
                 "while a slow disk holds the app preferences", [&] { slowDisk.Release(); })) {
      ++failures;
    }
  }
  // the next stats push while connected
  window.NoteConnected();
  host.fileWorker.Stop();
  window.queue.tasks->RunAll();
  if (host.eventQueue.connectFirst != 1) {
    std::printf("connect.first went %d times for one network\n", host.eventQueue.connectFirst);
    ++failures;
  }
  if (!urnw::prefs.stored.value(std::string("connect_first_example-network-id"), false)) {
    std::printf("the network's first connect was not remembered\n");
    ++failures;
  }
  return failures == 0 ? 0 : 1;
}
`

// SubscriptionBalanceStore::MaybeCelebrateReferrals, made on a ui thread while
// the disk is held: it must answer. Then the worker compares and keeps the
// count, and the celebration comes back to the ui thread; one whose session
// ended meanwhile (a sign-out moved the generation) is dropped.
const celebrateReferralsFixture = uiWaitPrelude + appPrefsFakes + `
namespace urnw {
/*types*/

struct SubscriptionBalanceStore {
  using ReferralCelebrationHandler = std::function<void(ReferralCelebration const&)>;
  Host& sdk_ = host;
  UiQueue queue_;
  uint32_t generation_ = 1;
  ReferralCelebrationHandler onReferralCelebration_;
  void MaybeCelebrateReferrals(std::string const& code, int64_t count);
};

/*definitions*/
}  // namespace urnw

int main() {
  int failures = 0;
  urnw::prefs.stored.values_["referral_celebrated_count_example-network-id"] = 2;
  urnw::SubscriptionBalanceStore store;
  std::vector<std::string> celebrations;
  store.onReferralCelebration_ = [&](urnw::ReferralCelebration const& celebration) {
    celebrations.push_back(std::to_string(celebration.joined) + (celebration.isFirst ? " first" : ""));
  };
  {
    Holder slowDisk(disk.held);
    if (!Answers("SubscriptionBalanceStore::MaybeCelebrateReferrals",
                 [&] {
                   store.MaybeCelebrateReferrals("example-code", 5);
                   return true;
                 },
                 "while a slow disk holds the app preferences", [&] { slowDisk.Release(); })) {
      ++failures;
    }
  }
  // the first count's celebration lands on the ui thread (made there at once
  // by a store that decides on the ui thread)
  if (celebrations.empty()) {
    if (!store.queue_.tasks->WaitFor(1)) {
      std::printf("the first count's celebration never came back in 30 s\n");
      ++failures;
    }
    store.queue_.tasks->RunAll();
  }
  // a count of a session a sign-out ends before its answer lands: kept, and
  // not celebrated
  store.MaybeCelebrateReferrals("example-code", 9);
  host.fileWorker.Stop();
  /*signout*/
  store.queue_.tasks->RunAll();
  if (celebrations != std::vector<std::string>{"3"}) {
    std::printf("the celebrations were:");
    for (const std::string& celebration : celebrations) std::printf(" [%s]", celebration.c_str());
    std::printf(", not [3]\n");
    ++failures;
  }
  if (urnw::prefs.stored.value(std::string("referral_celebrated_count_example-network-id"), int64_t{0}) != 9) {
    std::printf("the referral count was not kept\n");
    ++failures;
  }
  return failures == 0 ? 0 : 1;
}
`

func TestAppPrefsWorkIsOffTheUiThread(t *testing.T) {
	t.Parallel()
	window := stripComments(readAppSource(t, "MainWindow.xaml.cpp"))
	noteConnected := definitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::NoteConnected() {")
	output, err := runUiWaitFixture(t, "note-connected",
		fillFixture(noteConnectedFixture, map[string]string{"/*definitions*/": noteConnected}))
	if err != nil {
		t.Errorf("MainWindow::NoteConnected: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}

	balance := stripComments(readAppSource(t, "SubscriptionBalance.cpp"))
	celebrate := definitionBody(t, "SubscriptionBalance.cpp", balance,
		"void SubscriptionBalanceStore::MaybeCelebrateReferrals(std::string const& code,")
	celebration := regexp.MustCompile(`(?s)\nstruct ReferralCelebration \{.*?\n\};`).FindString(
		stripComments(readAppSource(t, "SubscriptionBalance.h")))
	if celebration == "" {
		t.Fatal("SubscriptionBalance.h no longer declares struct ReferralCelebration")
	}
	// the sign-out the second count meets: after its count was taken off the ui
	// thread, before its answer lands there (a celebration answers through the
	// queue, which the test runs after this)
	output, err = runUiWaitFixture(t, "celebrate-referrals", fillFixture(celebrateReferralsFixture, map[string]string{
		"/*types*/": celebration, "/*definitions*/": celebrate, "/*signout*/": "  ++store.generation_;"}),
		// the store's code argument is not read there (nor before)
		"-Wno-unused-parameter")
	if err != nil {
		t.Errorf("SubscriptionBalanceStore::MaybeCelebrateReferrals: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}

	// the control: a celebration that lands with no session check shows the
	// ended session's count
	unchecked := strings.Replace(celebrate, "if (generation != generation_) return;", "(void)generation;", 1)
	if unchecked == celebrate {
		t.Fatal("MaybeCelebrateReferrals no longer checks its session where its celebration lands: update this control")
	}
	output, err = runUiWaitFixture(t, "celebrate-referrals", fillFixture(celebrateReferralsFixture, map[string]string{
		"/*types*/": celebration, "/*definitions*/": unchecked, "/*signout*/": "  ++store.generation_;"}),
		"-Wno-unused-parameter")
	if err == nil || !strings.Contains(output, "the celebrations were: [3] [4], not [3]") {
		t.Errorf("a celebration of an ended session was not caught: %v\n%s", err, output)
	}
}

// ---- the app preferences' lock ---------------------------------------------

// A save is held between its read and its write (its second ask for the file:
// a barrier), and another save starts: it must wait for the first, not read the
// file meanwhile, and both keys must be kept.
const appPrefsLockFixture = `#include <condition_variable>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

namespace urnw {
// the preferences file and what the threads asking for it do
struct PrefsFile {
  std::filesystem::path path;
  std::mutex lock;
  std::condition_variable changed;
  std::thread::id first;  // the save held between its read and its write
  int firstAsks = 0;
  bool firstHeld = false;
  bool released = false;
  bool otherRead = false;      // another thread asked for the file meanwhile
  int lockWaiting = 0;         // threads waiting on the preferences' lock
};
PrefsFile file;

std::filesystem::path AppPrefsFile() {
  std::unique_lock<std::mutex> guard(file.lock);
  if (std::this_thread::get_id() == file.first) {
    if (++file.firstAsks == 2) {
      file.firstHeld = true;
      file.changed.notify_all();
      file.changed.wait(guard, [] { return file.released; });
      file.firstHeld = false;
    }
  } else if (file.firstHeld) {
    file.otherRead = true;
    file.changed.notify_all();
  }
  return file.path;
}

// the preferences' lock, telling a wait
struct WatchedLock {
  std::mutex held;
  void lock() {
    if (held.try_lock()) return;
    {
      std::lock_guard<std::mutex> guard(file.lock);
      ++file.lockWaiting;
    }
    file.changed.notify_all();
    held.lock();
    std::lock_guard<std::mutex> guard(file.lock);
    --file.lockWaiting;
  }
  void unlock() { held.unlock(); }
};
WatchedLock& AppPrefsLock() {
  static WatchedLock lock;
  return lock;
}

/*definitions*/
}  // namespace urnw

int main(int, char** argv) {
  urnw::file.path = argv[0] + std::string(".json");
  std::filesystem::remove(urnw::file.path);
  int failures = 0;
  std::thread first([] {
    {
      std::lock_guard<std::mutex> guard(urnw::file.lock);
      urnw::file.first = std::this_thread::get_id();
    }
    urnw::SaveAppPref("first", 1);
  });
  {
    std::unique_lock<std::mutex> guard(urnw::file.lock);
    if (!urnw::file.changed.wait_for(guard, std::chrono::seconds(30), [] { return urnw::file.firstHeld; })) {
      std::printf("the first save never reached its write in 30 s\n");
      return 1;
    }
  }
  std::thread second([] { urnw::SaveAppPref("second", 2); });
  {
    std::unique_lock<std::mutex> guard(urnw::file.lock);
    urnw::file.changed.wait_for(guard, std::chrono::seconds(30),
                                [] { return urnw::file.otherRead || 0 < urnw::file.lockWaiting; });
    if (urnw::file.otherRead) {
      std::printf("a save read the preferences while another save was between its read and its write\n");
      ++failures;
    } else if (urnw::file.lockWaiting == 0) {
      std::printf("the second save neither waited nor read in 30 s\n");
      ++failures;
    } else {
      std::printf("a save waits for the save between its read and its write\n");
    }
    urnw::file.released = true;
  }
  urnw::file.changed.notify_all();
  first.join();
  second.join();
  // Two saves writing at once, as the unlocked control's do, can leave a torn
  // file: read it without throwing, so the run reports it rather than aborting
  // with its findings still unflushed.
  const nlohmann::json kept = nlohmann::json::parse(std::ifstream(urnw::file.path), nullptr, false);
  if (!kept.is_object() || !kept.contains("first") || !kept.contains("second")) {
    std::printf("a save lost another save's key: %s\n", kept.dump().c_str());
    ++failures;
  }
  std::filesystem::remove(urnw::file.path);
  return failures == 0 ? 0 : 1;
}
`

func TestAppPrefsSavesDoNotLoseEachOther(t *testing.T) {
	t.Parallel()
	root := repositoryRoot(t)
	jsonDir := jsonIncludeDir(t, root)
	data, err := os.ReadFile(filepath.Join(root, "app", "src", "Common", "Paths.cpp"))
	if err != nil {
		t.Fatal(err)
	}
	paths := stripComments(string(data))
	definitions := []string{}
	if strings.Contains(paths, "nlohmann::json ReadAppPrefsWithLock() {") {
		definitions = append(definitions, definitionBody(t, "Paths.cpp", paths, "nlohmann::json ReadAppPrefsWithLock() {"))
	}
	for _, signature := range []string{"nlohmann::json LoadAppPrefs() {", "void SaveAppPref(const char* key, const nlohmann::json& value) {"} {
		definitions = append(definitions, definitionBody(t, "Paths.cpp", paths, signature))
	}
	extra := []string{"-isystem", jsonDir}
	run := func(definitions []string) (string, error) {
		return runUiWaitFixture(t, "app-prefs-lock",
			fillFixture(appPrefsLockFixture, map[string]string{"/*definitions*/": strings.Join(definitions, "\n")}), extra...)
	}
	output, err := run(definitions)
	if err != nil {
		t.Fatalf("the app preferences' saves: %v\n%s", err, output)
	}
	t.Logf("%s", output)

	// the control: the saves without the lock are caught losing a key
	unlocked := []string{}
	for _, definition := range definitions {
		unlocked = append(unlocked, strings.ReplaceAll(definition, "std::scoped_lock lock(AppPrefsLock());", ""))
	}
	output, err = run(unlocked)
	if err == nil || !strings.Contains(output, "a save read the preferences while another save was between its read and its write") {
		t.Errorf("saves without the lock were not caught: %v\n%s", err, output)
	}
}

// ---- the Bittensor key sheet's reveal, keep and delete ---------------------

// TapToReveal made on a ui thread while the key store's read is held (the key
// file and DPAPI's unprotect: the disk): it must answer. The keep's and the
// delete's steps the same. Then the file worker reads, the flow takes the
// steps in the order asked, and the sheet refreshes on the ui thread.
const keyRevealFixture = uiWaitPrelude + `
namespace winrt {
struct fire_and_forget {
  struct promise_type {
    fire_and_forget get_return_object() const noexcept { return {}; }
    std::suspend_never initial_suspend() const noexcept { return {}; }
    std::suspend_never final_suspend() const noexcept { return {}; }
    void return_void() const noexcept {}
    void unhandled_exception() const noexcept { std::terminate(); }
  };
};
}  // namespace winrt

using HWND = void*;
inline std::string Loc(const char* key) { return key; }

// Windows Hello, which answers yes at once here
namespace btkeyplatform {
struct Verified {
  bool await_ready() const noexcept { return true; }
  void await_suspend(std::coroutine_handle<>) const noexcept {}
  bool await_resume() const noexcept { return true; }
};
inline Verified Authenticate(HWND, const std::string&) { return {}; }
}  // namespace btkeyplatform

namespace urnet {
// the flow's steps that read the stored phrase from the key store
struct FlowSteps {
  std::mutex lock;
  std::vector<std::string> taken;
  void Add(std::string step) {
    std::lock_guard<std::mutex> guard(lock);
    taken.push_back(std::move(step));
  }
};
class BittensorLocalKeyFlow {
 public:
  explicit BittensorLocalKeyFlow(std::shared_ptr<FlowSteps> steps) : steps_(std::move(steps)) {}
  void reveal(bool authenticated) const {
    disk.Use();
    steps_->Add(authenticated ? "reveal" : "reveal unauthenticated");
  }
  void confirmKeep() const {
    disk.Use();
    steps_->Add("keep");
  }
  void confirmDelete() const {
    disk.Use();
    steps_->Add("delete");
  }

 private:
  std::shared_ptr<FlowSteps> steps_;
};
}  // namespace urnet

struct Host {
  OrderedWorker fileWorker;
  void PostFileWork(const char*, std::function<void()> job) { fileWorker.Post(std::move(job)); }
};
Host host;
Host& Sdk() { return host; }

struct Screen {
  bool needs_authentication = true;
};

struct BittensorKeySheet : std::enable_shared_from_this<BittensorKeySheet> {
  winrt::fire_and_forget TapToReveal();
/*declarations*/
  void Refresh() { ++refreshes; }
  UiQueue queue_;
  HWND window_ = nullptr;
  std::shared_ptr<urnet::BittensorLocalKeyFlow> flow_;
  Screen screen_;
  bool authenticating_ = false;
  bool closed_ = false;
  int refreshes = 0;
};

/*definitions*/

int main() {
  int failures = 0;
  auto steps = std::make_shared<urnet::FlowSteps>();
  auto sheet = std::make_shared<BittensorKeySheet>();
  sheet->flow_ = std::make_shared<urnet::BittensorLocalKeyFlow>(steps);
  {
    Holder slowDisk(disk.held);
    if (!Answers("BittensorKeySheet::TapToReveal",
                 [&] {
                   sheet->TapToReveal();
                   return true;
                 },
                 "while the key store's read is held", [&] { slowDisk.Release(); })) {
      ++failures;
    }
  }
/*steps*/
  host.fileWorker.Stop();
  sheet->queue_.tasks->RunAll();
  std::lock_guard<std::mutex> guard(steps->lock);
  if (steps->taken != std::vector<std::string>{/*want*/}) {
    std::printf("the flow took these steps:");
    for (const std::string& step : steps->taken) std::printf(" [%s]", step.c_str());
    std::printf("\n");
    ++failures;
  }
  if (sheet->refreshes < 1) {
    std::printf("the sheet never refreshed after its steps\n");
    ++failures;
  }
  return failures == 0 ? 0 : 1;
}
`

const keyRevealSteps = `  for (const char* step : {"keep", "delete"}) {
    Holder slowDisk(disk.held);
    const std::string what = step;
    if (!Answers(what == "keep" ? "the key sheet's keep" : "the key sheet's delete",
                 [&] {
                   sheet->StepOffUi(step, [what](urnet::BittensorLocalKeyFlow& flow) {
                     if (what == "keep") flow.confirmKeep();
                     else flow.confirmDelete();
                   });
                   return true;
                 },
                 "while the key store's read is held", [&] { slowDisk.Release(); })) {
      ++failures;
    }
  }
`

func TestBittensorKeyStoreReadsAreOffTheUiThread(t *testing.T) {
	t.Parallel()
	sheets := stripComments(readAppSource(t, "BittensorKeySheets.cpp"))
	header := stripComments(readAppSource(t, "BittensorKeySheets.h"))
	reveal := definitionBody(t, "BittensorKeySheets.cpp", sheets, "winrt::fire_and_forget BittensorKeySheet::TapToReveal(")
	parts := map[string]string{"/*declarations*/": "", "/*definitions*/": reveal, "/*steps*/": "", "/*want*/": `"reveal"`}
	step := regexp.MustCompile(`void StepOffUi\([^;{]*;`).FindString(header)
	if step != "" {
		parts["/*declarations*/"] = "  " + step
		parts["/*definitions*/"] = reveal + "\n" + definitionBody(t, "BittensorKeySheets.cpp", sheets, "void BittensorKeySheet::StepOffUi(")
		parts["/*steps*/"] = keyRevealSteps
		parts["/*want*/"] = `"reveal", "keep", "delete"`
	}
	output, err := runUiWaitFixture(t, "key-reveal", fillFixture(keyRevealFixture, parts))
	if err != nil {
		t.Fatalf("the key sheet's store reads: %v\n%s", err, output)
	}
	t.Logf("%s", output)
	if step == "" {
		t.Fatal("BittensorKeySheets.h declares no StepOffUi")
	}

	// the keep's and the delete's buttons take their steps that way too, and
	// nothing on the sheet calls the flow's store reads itself
	main := definitionBody(t, "BittensorKeySheets.cpp", sheets, "void BittensorKeySheet::BuildMain(")
	provideRequire(t, "BittensorKeySheet::BuildMain", main,
		`self->StepOffUi("keep", [](urnet::BittensorLocalKeyFlow& flow) { flow.confirmKeep(); });`)
	explained := definitionBody(t, "BittensorKeySheets.cpp", sheets, "void BittensorKeySheet::BuildDeleteExplained(")
	provideRequire(t, "BittensorKeySheet::BuildDeleteExplained", explained,
		`self->StepOffUi("delete", [](urnet::BittensorLocalKeyFlow& flow) { flow.confirmDelete(); });`)
	for _, read := range []string{"flow_->reveal(", "flow_->confirmKeep(", "flow_->confirmDelete("} {
		if strings.Contains(sheets, read) {
			t.Errorf("BittensorKeySheets.cpp calls %s on the UI thread: the sdk reads the stored phrase there", read)
		}
	}

	// the control: the reveal on the ui thread again, as it was, is caught
	// waiting on the store's read
	inline := strings.Replace(reveal,
		`StepOffUi("reveal", [authenticated](urnet::BittensorLocalKeyFlow& flow) { flow.reveal(authenticated); });`,
		"flow_->reveal(authenticated);\n  Refresh();", 1)
	if inline == reveal {
		t.Fatal("TapToReveal no longer hands its reveal to StepOffUi: update this control")
	}
	parts["/*definitions*/"] = inline + "\n" + definitionBody(t, "BittensorKeySheets.cpp", sheets, "void BittensorKeySheet::StepOffUi(")
	output, err = runUiWaitFixture(t, "key-reveal", fillFixture(keyRevealFixture, parts))
	if err == nil || !strings.Contains(output, "BittensorKeySheet::TapToReveal: waits on the disk while the key store's read is held") {
		t.Errorf("a reveal on the ui thread was not caught: %v\n%s", err, output)
	}
}

// ---- where the stored settings are read, and the file worker's work ---------

// Each of the app's own writes of the saved settings reads them again after
// its write, on the write worker (the exit location preferences on the file
// worker); a sign-out's wipe the same; Initialize and ApplyNetworkServer
// publish them with the stored sign-in, before any page asks; the readers and
// the file worker stop before mutex_; the pages that show the favorites and
// the excluded places redraw when a read changes them; and the balance store
// hands its plan response to the re-engagement's file off the UI thread.
func TestUiThreadFileWorkWiring(t *testing.T) {
	t.Parallel()
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	body := func(signature string) string { return definitionBody(t, "SdkHost.cpp", host, signature) }
	quote := regexp.QuoteMeta
	for _, write := range []struct{ signature, written string }{
		{"void SdkHost::SetKillSwitch(", "if (localState_) localState_->setRouteLocal(!on);"},
		{"void SdkHost::SetProvideControlMode(", "if (localState_) localState_->setProvideControlMode(mode);"},
		{"void SdkHost::SetAppMode(", "controller->setAppMode(imagePath, mode);"},
	} {
		quitRequireSequence(t, write.signature, body(write.signature),
			quote("PostWrite("), quote(write.written), quote("ReadStoredSettings();"))
	}
	// the performance profile's write is the sdk's build of it (the Advanced
	// settings it carries), from the settings and again when those change
	quitRequireSequence(t, "SdkHost::SetPerformanceSettings", body("void SdkHost::SetPerformanceSettings("),
		quote("PostWrite("), quote("WritePerformanceProfileLocked(settings);"))
	quitRequireSequence(t, "SdkHost::WritePerformanceProfileLocked",
		body("void SdkHost::WritePerformanceProfileLocked(const PerformanceSettings& settings) {"),
		quote("localState_->buildPerformanceProfile("),
		quote("localState_->setPerformanceProfile(profile);"), quote("ReadStoredSettings();"))
	quitRequireSequence(t, "SdkHost::SignOutTailLocked", body("void SdkHost::SignOutTailLocked() {"),
		quote("if (localState_) localState_->logout();"), quote("ReadStoredSettings();"), quote("SetAuthState(AuthState::LoggedOut);"))
	for _, signature := range []string{"bool SdkHost::Initialize() {", "bool SdkHost::ApplyNetworkServer("} {
		quitRequireSequence(t, signature, body(signature),
			quote("PublishLocalStateReadLocked();"),
			quote("const std::uint64_t settingsRevision = BeginStoredSettingsRead();"),
			quote("PublishStoredSettings(settingsRevision, ReadStoredSettingsFrom(*localState_));"),
			quote("SetAuthState("))
	}
	for _, getter := range storedSettingsGetters {
		read := body(getter.definition)
		quitRequireSequence(t, getter.definition, read,
			quote("storedSettingsReader_.Request();"), quote("std::scoped_lock lock(storedSettingsMutex_);"))
		quitForbid(t, getter.definition, read, "the sdk reads the saved settings from their files",
			"localState_", "LocalStateForRead", "localState->")
	}
	header := stripComments(readAppSource(t, "SdkHost.h"))
	provideRequire(t, "SdkHost.h", header,
		"CoalescedWorker storedSettingsReader_{[this] { ReadStoredSettings(); }};", "OrderedWorker fileWorker_;")
	// the file worker before the write worker: an excluded place's change,
	// posted from a file job, still reaches the connection
	for _, signature := range []string{"SdkHost::~SdkHost() {", "void SdkHost::QuitInOrder("} {
		quitRequireSequence(t, signature, body(signature),
			quote("storedSettingsReader_.Stop();"), quote("fileWorker_.Stop();"), quote("writer_.Stop();"),
			quote("std::scoped_lock lock(mutex_);"))
	}
	provideRequire(t, "SdkHost::PostFileWork", body("void SdkHost::PostFileWork("), "fileWorker_.Post(std::move(job))")

	for _, write := range []struct{ signature, written string }{
		{"void SdkHost::SetFavoriteLocation(", "localState->addFavoriteLocation(location);"},
		{"void SdkHost::SetExcludedExitLocation(", "localState->addExcludedExitLocation(location);"},
	} {
		quitRequireSequence(t, write.signature, body(write.signature),
			quote("LocalStateForRead();"), quote("PostFileWork("), quote(write.written),
			quote("ReadStoredSettings();"), quote("if (done) done();"))
	}
	quitRequireSequence(t, "SdkHost::SetExcludedExitLocation", body("void SdkHost::SetExcludedExitLocation("),
		quote("if (done) done();"), quote(`PostWrite("excluded exit locations changed", [this] {`),
		quote("std::scoped_lock lock(mutex_);"), quote("connectVc_->excludedExitLocationsChanged();"))
	quitRequireSequence(t, "SdkHost::PublishStoredSettings", body("void SdkHost::PublishStoredSettings("),
		quote("std::function<void()> changed;"), quote("changed = onExitLocationPreferences_;"),
		quote("std::swap(storedSettings_, read);"), `\}\s*if \(changed\) changed\(\);`)
	connect := stripComments(readAppSource(t, "ConnectPage.cpp"))
	feeds := definitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::WireDrawerFeeds() {")
	quitRequireSequence(t, "ConnectPage::WireDrawerFeeds's SetExitLocationPreferencesHandler",
		handlerSource(t, "ConnectPage::WireDrawerFeeds", feeds, "sdk.SetExitLocationPreferencesHandler([queue, weak] {"),
		quote("queue.TryEnqueue([weak] {"), quote("page.ApplyFavoriteStar();"),
		quote("page.locationSheet_->Update(page.locationsSnapshot_, page.peers_);"))
	toggle := definitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::ToggleFavorite() {")
	provideRequire(t, "ConnectPage::ToggleFavorite", toggle,
		"Sdk().SetFavoriteLocation(*starLocation_, !favoriteShown_, nullptr);")
	quitForbid(t, "ConnectPage::ToggleFavorite", toggle, "the star follows the read after the write", "ApplyFavoriteStar")
	sheets := stripComments(readAppSource(t, "SettingsSheets.cpp"))
	quitRequireSequence(t, "ExcludedExitLocationsSheet::SetExcluded",
		definitionBody(t, "SettingsSheets.cpp", sheets, "void ExcludedExitLocationsSheet::SetExcluded("),
		quote("sdk_.SetExcludedExitLocation(location, excluded, [queue, weak] {"), quote("queue.TryEnqueue([weak] {"),
		quote("self->RenderExcluded();"), quote("self->RenderResults();"))
	// nothing else reads or writes them through a LocalState
	app := stripComments(strings.Join(appSourceFilesList(t), "\n"))
	for _, call := range []string{"getFavoriteLocations(", "getExcludedExitLocations(", "addFavoriteLocation(",
		"removeFavoriteLocation(", "addExcludedExitLocation(", "removeExcludedExitLocation("} {
		if count := strings.Count(app, call); count != 1 {
			t.Errorf("the app calls the sdk's %s %d times; SdkHost's read off the UI thread or its file job alone does",
				call, count)
		}
	}

	balance := stripComments(readAppSource(t, "SubscriptionBalance.cpp"))
	apply := definitionBody(t, "SubscriptionBalance.cpp", balance,
		"void SubscriptionBalanceStore::Apply(urnet::SubscriptionBalanceResult const& result) {")
	quitRequireSequence(t, "SubscriptionBalanceStore::Apply", apply,
		quote(`sdk_.PostFileWork("the re-engagement plan", [reengage = std::move(reengage), result] {`),
		quote("reengage->SetPlan(result);"))
	if count := strings.Count(stripComments(strings.Join(appSourceFilesList(t), "\n")), "->SetPlan("); count != 1 {
		t.Errorf("the app hands a plan response to the re-engagement %d times; the balance store's file job alone does", count)
	}
}

// every app source, comments kept (the caller strips them)
func appSourceFilesList(t *testing.T) []string {
	t.Helper()
	sources := []string{}
	for _, source := range appSourceFiles(t, ".cpp", ".h") {
		sources = append(sources, source)
	}
	return sources
}
