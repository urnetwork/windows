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

// the low data warning's decisions for each balance the balance store loads:
// the warning to show and whether the last one is over (sdk low_data_warning.go
// LowDataWarningForBalance, LowDataWarningEndedForBalance). The sdk decides
// and stores them under the LocalState's auth lock (writeSignedIn), which
// every write of the stored sign-in holds through its sync to disk, and the
// balance store asked them in Apply on the ui thread, on every balance poll, so
// each waited out any write's sync there. The store asks SdkHost to decide
// them on a worker of its own now (DecideLowDataWarning) and takes the answer
// on the ui thread later
type lowDataDecisionPart struct {
	name        string
	declaration *regexp.Regexp
	definition  string
}

var lowDataDecisionParts = []lowDataDecisionPart{
	{
		name:        "LocalStateForRead",
		declaration: regexp.MustCompile(`std::shared_ptr<const urnet::LocalState> LocalStateForRead\(\)[^;{]*;`),
		definition:  "std::shared_ptr<const urnet::LocalState> SdkHost::LocalStateForRead(",
	},
	{
		name:        "LowDataWarningForBalance",
		declaration: regexp.MustCompile(`std::optional<urnet::LowDataWarning> LowDataWarningForBalance\([^;{]*;`),
		definition:  "std::optional<urnet::LowDataWarning> SdkHost::LowDataWarningForBalance(",
	},
	{
		name:        "LowDataWarningEndedForBalance",
		declaration: regexp.MustCompile(`bool LowDataWarningEndedForBalance\([^;{]*;`),
		definition:  "bool SdkHost::LowDataWarningEndedForBalance(",
	},
}

// the asynchronous ask, its callback's type and its worker, which the fixture
// takes when SdkHost.h declares the ask
var (
	lowDataDecide = lowDataDecisionPart{
		name:        "DecideLowDataWarning",
		declaration: regexp.MustCompile(`void DecideLowDataWarning\([^;{]*;`),
		definition:  "void SdkHost::DecideLowDataWarning(",
	}
	lowDataDecided = regexp.MustCompile(`using LowDataWarningDecided =[^;]*;`)
	lowDataDecider = regexp.MustCompile(`OrderedWorker lowDataDecider_;`)
)

// A host with the real declarations and definitions over a fake sdk whose
// decisions read and store their state under the auth lock, which a write
// holds through its sync (a barrier, not a sleep); the decider is the real
// write worker (OrderedWorker.h). The balance store's ask for a low balance is
// made on a ui thread while a write holds the auth lock: it must answer. Then a
// refilled balance is asked, and the decisions must arrive for both, in the
// order asked: the warning for the low one, its end for the refilled one. The
// time bounds only end a run that does neither
const lowDataDecisionFixture = `#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "OrderedWorker.h"

using urnw::OrderedWorker;

template <typename... Args>
void LogWarn(const char*, Args&&...) {}
template <typename... Args>
void LogInfo(const char*, Args&&...) {}

// the ui thread's waits on the auth lock, told to the test's main thread
struct Watch {
  std::mutex lock;
  std::condition_variable changed;
  std::thread::id ui;
  int authWaiting = 0;
  bool done = false;

  void Count(int delta) {
    {
      std::lock_guard<std::mutex> guard(lock);
      if (ui != std::this_thread::get_id()) return;
      authWaiting += delta;
    }
    changed.notify_all();
  }
};
Watch watch;

namespace urnet {
struct SubscriptionBalanceResult {
  int32_t availablePercent = 100;
  bool newData = false;
};
struct LowDataWarning {
  int32_t AvailablePercent = 0;
};

// the space's state under the sdk's auth lock (local_state.go authStateLock)
struct AuthStore {
  std::mutex authStateLock;
  bool warned = false;  // under authStateLock

  void Lock() {
    if (authStateLock.try_lock()) return;
    watch.Count(1);
    authStateLock.lock();
    watch.Count(-1);
  }
};

class LocalState {
 public:
  explicit LocalState(std::shared_ptr<AuthStore> store) : store_(std::move(store)) {}
  AuthStore& store() const { return *store_; }

 private:
  std::shared_ptr<AuthStore> store_;
};

// the sdk's decisions, under the auth lock: a warning once while little is
// left, over once new data arrived
inline std::optional<LowDataWarning> lowDataWarningForBalance(
    const LocalState& localState, const std::optional<SubscriptionBalanceResult>& result) {
  AuthStore& store = localState.store();
  store.Lock();
  std::optional<LowDataWarning> warning;
  if (result && result->availablePercent <= 10 && !store.warned) {
    store.warned = true;
    warning = LowDataWarning{result->availablePercent};
  }
  store.authStateLock.unlock();
  return warning;
}
inline bool lowDataWarningEndedForBalance(const LocalState& localState,
                                          const std::optional<SubscriptionBalanceResult>& result) {
  AuthStore& store = localState.store();
  store.Lock();
  const bool ended = store.warned && result && result->newData;
  if (ended) store.warned = false;
  store.authStateLock.unlock();
  return ended;
}
}  // namespace urnet

// what reached the balance store, in order
struct Decisions {
  std::mutex lock;
  std::condition_variable changed;
  std::vector<std::string> made;

  void Add(std::optional<urnet::LowDataWarning> warning, bool ended) {
    {
      std::lock_guard<std::mutex> guard(lock);
      made.push_back(warning ? "warning " + std::to_string(warning->AvailablePercent)
                             : std::string(ended ? "ended" : "none"));
    }
    changed.notify_all();
  }
  bool Wait(size_t count) {
    std::unique_lock<std::mutex> guard(lock);
    return changed.wait_for(guard, std::chrono::seconds(30), [&] { return count <= made.size(); });
  }
};

struct SdkHost {
/*declarations*/

  mutable std::mutex localStateReadMutex_;
  std::shared_ptr<const urnet::LocalState> localStateRead_;
/*members*/
};

/*definitions*/

// the balance store's ask for a balance it just loaded (SubscriptionBalanceStore::Apply)
void Ask(SdkHost& host, Decisions& decisions, const urnet::SubscriptionBalanceResult& result) {
/*ask*/
}

int main() {
  auto store = std::make_shared<urnet::AuthStore>();
  Decisions decisions;
  int failures = 0;
  {
    SdkHost host;
    host.localStateRead_ = std::make_shared<const urnet::LocalState>(store);

    // the ask for a low balance on a ui thread while a write holds the auth
    // lock through its sync
    std::promise<void> held;
    std::promise<void> release;
    std::thread write([&] {
      store->authStateLock.lock();
      held.set_value();
      release.get_future().wait();
      store->authStateLock.unlock();
    });
    held.get_future().wait();
    std::promise<std::thread::id> started;
    std::promise<void> go;
    std::thread ui([&] {
      started.set_value(std::this_thread::get_id());
      go.get_future().wait();
      Ask(host, decisions, urnet::SubscriptionBalanceResult{5, false});
      {
        std::lock_guard<std::mutex> guard(watch.lock);
        watch.done = true;
      }
      watch.changed.notify_all();
    });
    {
      const std::thread::id id = started.get_future().get();
      std::lock_guard<std::mutex> guard(watch.lock);
      watch.ui = id;
    }
    go.set_value();
    {
      std::unique_lock<std::mutex> guard(watch.lock);
      const bool settled = watch.changed.wait_for(
          guard, std::chrono::seconds(30), [&] { return watch.done || 0 < watch.authWaiting; });
      if (!settled) {
        std::printf("the low data warning ask: neither answered nor waited in 30 s\n");
        ++failures;
      } else if (!watch.done) {
        std::printf("the low data warning ask: waits on the sdk's auth lock while a write holds it\n");
        ++failures;
      } else {
        std::printf("the low data warning ask: answered while a write holds the sdk's auth lock\n");
      }
    }
    // the write ends; an ask that waited goes on and ends too
    release.set_value();
    write.join();
    ui.join();

    // a refilled balance next, and both decisions arrive, in the order asked
    Ask(host, decisions, urnet::SubscriptionBalanceResult{100, true});
    if (!decisions.Wait(2)) {
      std::printf("the low data warning's decisions never arrived in 30 s\n");
      ++failures;
    }
  }
  const std::vector<std::string> want = {"warning 5", "ended"};
  std::lock_guard<std::mutex> guard(decisions.lock);
  if (decisions.made != want) {
    std::printf("the balance store took the decisions:");
    for (const std::string& made : decisions.made) std::printf(" [%s]", made.c_str());
    std::printf(", not [warning 5] [ended]\n");
    ++failures;
  }
  return failures == 0 ? 0 : 1;
}
`

// the store's ask through DecideLowDataWarning, and, before it, Apply's two
// decisions on the ui thread
const (
	lowDataAskDecide = `  host.DecideLowDataWarning(result, [&decisions](std::optional<urnet::LowDataWarning> warning, bool ended) {
    decisions.Add(warning, ended);
  });`
	lowDataAskInline = `  const std::optional<urnet::LowDataWarning> warning = host.LowDataWarningForBalance(result);
  const bool ended = host.LowDataWarningEndedForBalance(result);
  decisions.Add(warning, ended);`
)

type lowDataDecisionSources struct {
	declarations, members, definitions []string
	decide                             string
}

func readLowDataDecisionSources(t *testing.T) lowDataDecisionSources {
	t.Helper()
	header := StripComments(ReadAppSource(t, "SdkHost.h"))
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	var sources lowDataDecisionSources
	for _, part := range lowDataDecisionParts {
		declaration := part.declaration.FindString(header)
		if declaration == "" {
			t.Fatalf("SdkHost.h no longer declares %s", part.name)
		}
		sources.declarations = append(sources.declarations, "  "+declaration)
		sources.definitions = append(sources.definitions, DefinitionBody(t, "SdkHost.cpp", host, part.definition))
	}
	if declaration := lowDataDecide.declaration.FindString(header); declaration != "" {
		decided := lowDataDecided.FindString(header)
		member := lowDataDecider.FindString(header)
		if decided == "" || member == "" {
			t.Fatal("SdkHost.h declares DecideLowDataWarning without LowDataWarningDecided or lowDataDecider_")
		}
		sources.declarations = append(sources.declarations, "  "+decided, "  "+declaration)
		sources.members = append(sources.members, "  "+member)
		sources.decide = DefinitionBody(t, "SdkHost.cpp", host, lowDataDecide.definition)
	}
	return sources
}

// builds the fixture with the given ask and DecideLowDataWarning definition
// ("" for none) and runs it; the error is the program's. the context bound only
// ends a run that hangs
func runLowDataDecision(t *testing.T, sources lowDataDecisionSources, decide, ask string) (string, error) {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("low data warning decision tests require a C++20 compiler: ", err)
	}
	definitions := append([]string{}, sources.definitions...)
	if decide != "" {
		definitions = append(definitions, decide)
	}
	source := strings.Replace(lowDataDecisionFixture, "/*declarations*/", strings.Join(sources.declarations, "\n"), 1)
	source = strings.Replace(source, "/*members*/", strings.Join(sources.members, "\n"), 1)
	source = strings.Replace(source, "/*definitions*/", strings.Join(definitions, "\n"), 1)
	source = strings.Replace(source, "/*ask*/", ask, 1)
	dir := t.TempDir()
	cpp := filepath.Join(dir, "low-data-decision.cpp")
	program := filepath.Join(dir, "low-data-decision")
	if err := os.WriteFile(cpp, []byte(source), 0600); err != nil {
		t.Fatal(err)
	}
	if output, err := exec.Command(compiler, "-std=c++20", "-pthread", "-Wall", "-Wextra", "-Werror",
		"-I", filepath.Join(RepositoryRoot(t), "app", "src", "App"), cpp, "-o", program).CombinedOutput(); err != nil {
		t.Fatalf("build the low data warning decision: %v\n%s", err, output)
	}
	ctx, cancel := context.WithTimeout(context.Background(), 2*time.Minute)
	defer cancel()
	output, err := exec.CommandContext(ctx, program).CombinedOutput()
	return string(output), err
}

func TestLowDataWarningIsDecidedOffTheUiThread(t *testing.T) {
	t.Parallel()
	sources := readLowDataDecisionSources(t)
	if sources.decide == "" {
		// before: Apply asked the two decisions on the ui thread
		output, err := runLowDataDecision(t, sources, "", lowDataAskInline)
		t.Fatalf("SdkHost.h declares no DecideLowDataWarning: the balance store decides on the ui thread (%v)\n%s",
			err, output)
	}
	output, err := runLowDataDecision(t, sources, sources.decide, lowDataAskDecide)
	if err != nil {
		t.Fatalf("low data warning decision: %v\n%s", err, output)
	}
	t.Logf("%s", output)

	// the control: an ask that decides on the caller's thread, as Apply did, is
	// caught waiting on the auth lock
	inline := "void SdkHost::DecideLowDataWarning(urnet::SubscriptionBalanceResult result,\n" +
		"                                   LowDataWarningDecided done) {\n" +
		"  const std::optional<urnet::LowDataWarning> warning = LowDataWarningForBalance(result);\n" +
		"  const bool ended = LowDataWarningEndedForBalance(result);\n" +
		"  if (done) done(warning, ended);\n}\n"
	output, err = runLowDataDecision(t, sources, inline, lowDataAskDecide)
	if err == nil {
		t.Fatalf("a decision on the caller's thread passed: the fixture no longer catches the wait\n%s", output)
	}
	if !strings.Contains(output, "the low data warning ask: waits on the sdk's auth lock while a write holds it") {
		t.Errorf("the control did not catch the decision waiting on the auth lock\n%s", output)
	}
}

// The balance store asks the decisions through DecideLowDataWarning and takes
// them on the ui thread, dropping one a sign-out or a new session overtook, as
// it drops a fetch; no app source but SdkHost decides on its own thread; the
// two decisions keep their order for one balance; the decider is stopped
// before anything it reads goes.
func TestLowDataWarningDecisionWiring(t *testing.T) {
	quote := regexp.QuoteMeta
	balance := DefinitionBody(t, "SubscriptionBalance.cpp", StripComments(ReadAppSource(t, "SubscriptionBalance.cpp")),
		"void SubscriptionBalanceStore::Apply(urnet::SubscriptionBalanceResult const& result) {")
	quitRequireSequence(t, "SubscriptionBalanceStore::Apply", balance,
		quote("const uint32_t generation = generation_;"),
		quote("sdk_.DecideLowDataWarning("),
		quote("queue.TryEnqueue("),
		quote("if (generation != generation_) return;"),
		quote("Publish();"))
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		if name == "SdkHost.cpp" || name == "SdkHost.h" {
			continue
		}
		for _, decision := range []string{"LowDataWarningForBalance(", "LowDataWarningEndedForBalance("} {
			if strings.Contains(StripComments(source), decision) {
				t.Errorf("%s calls %s: the sdk decides under its auth lock, so only DecideLowDataWarning's worker asks it", name, decision)
			}
		}
	}
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	quitRequireSequence(t, "SdkHost::DecideLowDataWarning", DefinitionBody(t, "SdkHost.cpp", host, lowDataDecide.definition),
		quote("lowDataDecider_.Post("),
		quote("LowDataWarningForBalance(result);"),
		quote("LowDataWarningEndedForBalance(result);"),
		quote("if (done) done(warning, ended);"))
	for _, signature := range []string{"SdkHost::~SdkHost() {", "void SdkHost::QuitInOrder("} {
		quitRequireSequence(t, signature, DefinitionBody(t, "SdkHost.cpp", host, signature),
			quote("lowDataDecider_.Stop();"), quote("std::scoped_lock lock(mutex_);"))
	}
}
