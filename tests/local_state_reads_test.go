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

// the stored account's reads: the jwt and its claims, the low data warning
// and the app rules. the ui thread asks them (the main window's identity and
// first connect, the balance store, the wallet and settings pages, the app
// rules sheet). they took mutex_, which a session pass holds through a whole
// bring-up (the DeviceRemote, its rpc session, the listeners and the view
// controllers), so each froze the window for that long. they read through a
// handle of their own now (LocalStateForRead)
type localStateRead struct {
	name        string
	declaration *regexp.Regexp
	definition  string
}

var localStateReads = []localStateRead{
	{
		name:        "ParsedJwt",
		declaration: regexp.MustCompile(`std::optional<urnet::ByJwt> ParsedJwt\(\)[^;{]*;`),
		definition:  "std::optional<urnet::ByJwt> SdkHost::ParsedJwt(",
	},
	{
		name:        "StoredByJwt",
		declaration: regexp.MustCompile(`std::string StoredByJwt\(\)[^;{]*;`),
		definition:  "std::string SdkHost::StoredByJwt(",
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
	{
		name:        "CurrentAppRules",
		declaration: regexp.MustCompile(`std::vector<AppRule> CurrentAppRules\(\)[^;{]*;`),
		definition:  "std::vector<AppRule> SdkHost::CurrentAppRules(",
	},
}

// the accessor the reads call; the fixture takes it when SdkHost.h declares it
var localStateForRead = localStateRead{
	name:        "LocalStateForRead",
	declaration: regexp.MustCompile(`std::shared_ptr<const urnet::LocalState> LocalStateForRead\(\)[^;{]*;`),
	definition:  "std::shared_ptr<const urnet::LocalState> SdkHost::LocalStateForRead(",
}

// a host with the real declarations and definitions, over a fake sdk whose
// handles on one state read the same values, as the sdk's do. its mutex_ says
// when a read waits on it. each read is asked once with no pass in flight and
// once while another thread holds mutex_, as a bring-up does: the bring-up
// takes it before the read starts (a barrier, not a sleep), and the read must
// answer rather than wait. the time bound only ends a run that does neither
const localStateReadsFixture = `#include <chrono>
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
#include <vector>

template <typename... Args>
void LogWarn(const char*, Args&&...) {}

namespace urnet {
struct ByJwt {
  std::string NetworkName;
  bool GuestMode = false;
};
struct SubscriptionBalanceResult {
  int32_t availablePercent = 100;
  bool newData = false;
};
struct LowDataWarning {
  int32_t AvailablePercent = 0;
};
struct BlockActionOverride {
  struct Route {
    bool Local = false;
  };
  std::optional<std::vector<std::string>> AppIds;
  std::optional<Route> RouteOverride;
};
using BlockActionOverrideList = std::vector<BlockActionOverride>;

// one account's stored state
struct StoredState {
  std::string byJwt;
  std::string networkName;
  BlockActionOverrideList overrides;
};

// a handle on a stored state
class LocalState {
 public:
  explicit LocalState(std::shared_ptr<StoredState> state) : state_(std::move(state)) {}
  std::string getByJwt() const { return state_->byJwt; }
  std::optional<ByJwt> parseByJwt() const {
    if (state_->byJwt.empty()) return std::nullopt;
    return ByJwt{state_->networkName, false};
  }
  std::optional<BlockActionOverrideList> getBlockActionOverrides() const {
    return state_->overrides;
  }
  bool signedIn() const { return !state_->byJwt.empty(); }

 private:
  std::shared_ptr<StoredState> state_;
};

// the sdk's decisions over a sign-in's state: none while signed out
inline std::optional<LowDataWarning> lowDataWarningForBalance(
    const LocalState& localState, const std::optional<SubscriptionBalanceResult>& result) {
  if (!localState.signedIn() || !result || result->availablePercent > 10) return std::nullopt;
  return LowDataWarning{result->availablePercent};
}
inline bool lowDataWarningEndedForBalance(const LocalState& localState,
                                          const std::optional<SubscriptionBalanceResult>& result) {
  return localState.signedIn() && result && result->newData;
}
}  // namespace urnet

struct AppRule {
  std::string imagePath;
  bool includeInTunnel = true;
};

// mutex_ as a pass holds it: it tells when a read waits on it
struct SessionLock {
  std::mutex held;
  std::mutex watch;
  std::condition_variable changed;
  int waiting = 0;  // under watch

  void lock() {
    {
      std::lock_guard<std::mutex> guard(watch);
      ++waiting;
    }
    changed.notify_all();
    held.lock();
    std::lock_guard<std::mutex> guard(watch);
    --waiting;
  }
  void unlock() { held.unlock(); }
};

struct SdkHost {
/*declarations*/

  SessionLock mutex_;
  std::optional<urnet::LocalState> localState_;
  mutable std::mutex localStateReadMutex_;
  std::shared_ptr<const urnet::LocalState> localStateRead_;
};

/*definitions*/

namespace {
struct Read {
  const char* name;
  std::function<bool(SdkHost&)> answers;
};
}  // namespace

int main() {
  SdkHost host;
  // a signed-in account as Initialize leaves it: localState_ and the read
  // handle are two handles on one state
  auto state = std::make_shared<urnet::StoredState>();
  state->byJwt = "example-jwt";
  state->networkName = "example";
  urnet::BlockActionOverride rule;
  rule.AppIds = std::vector<std::string>{"C:\\Example\\example.exe"};
  rule.RouteOverride = urnet::BlockActionOverride::Route{true};
  state->overrides.push_back(rule);
  host.localState_.emplace(state);
  host.localStateRead_ = std::make_shared<const urnet::LocalState>(state);

  const urnet::SubscriptionBalanceResult low{5, false};
  const urnet::SubscriptionBalanceResult refilled{100, true};
  const std::vector<Read> reads = {
      {"ParsedJwt",
       [](SdkHost& h) {
         const std::optional<urnet::ByJwt> jwt = h.ParsedJwt();
         return jwt && jwt->NetworkName == "example";
       }},
      {"StoredByJwt", [](SdkHost& h) { return h.StoredByJwt() == "example-jwt"; }},
      {"LowDataWarningForBalance",
       [&low](SdkHost& h) {
         const std::optional<urnet::LowDataWarning> warning = h.LowDataWarningForBalance(low);
         return warning && warning->AvailablePercent == 5;
       }},
      {"LowDataWarningEndedForBalance",
       [&refilled](SdkHost& h) { return h.LowDataWarningEndedForBalance(refilled); }},
      {"CurrentAppRules",
       [](SdkHost& h) {
         const std::vector<AppRule> rules = h.CurrentAppRules();
         return rules.size() == 1 && rules[0].imagePath == "C:\\Example\\example.exe" &&
                !rules[0].includeInTunnel;
       }},
  };

  int failures = 0;
  for (const Read& read : reads) {
    if (!read.answers(host)) {
      std::printf("%s: wrong answer with no pass in flight\n", read.name);
      ++failures;
    }
  }
  for (const Read& read : reads) {
    std::promise<void> held;
    std::promise<void> release;
    std::thread bringUp([&] {
      host.mutex_.held.lock();
      held.set_value();
      release.get_future().wait();
      host.mutex_.held.unlock();
    });
    held.get_future().wait();
    bool done = false;
    bool answered = false;
    std::thread reader([&] {
      const bool ok = read.answers(host);
      {
        std::lock_guard<std::mutex> guard(host.mutex_.watch);
        answered = ok;
        done = true;
      }
      host.mutex_.changed.notify_all();
    });
    {
      std::unique_lock<std::mutex> guard(host.mutex_.watch);
      const bool settled = host.mutex_.changed.wait_for(guard, std::chrono::seconds(30), [&] {
        return done || host.mutex_.waiting > 0;
      });
      if (!settled) {
        std::printf("%s: neither answered nor waited on mutex_ in 30 s\n", read.name);
        ++failures;
      } else if (!done) {
        std::printf("%s: waits on mutex_, which the bring-up holds\n", read.name);
        ++failures;
      } else if (!answered) {
        std::printf("%s: wrong answer while the bring-up holds mutex_\n", read.name);
        ++failures;
      } else {
        std::printf("%s: answered while the bring-up holds mutex_\n", read.name);
      }
    }
    // the bring-up ends; a read that waited goes on and ends too
    release.set_value();
    bringUp.join();
    reader.join();
  }
  return failures == 0 ? 0 : 1;
}
`

// builds the fixture over the given definitions and runs it; the error is the
// program's. the context bound only ends a run that hangs
func runLocalStateReads(t *testing.T, declarations, definitions []string) (string, error) {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("stored account read tests require a C++20 compiler: ", err)
	}
	source := strings.Replace(localStateReadsFixture, "/*declarations*/", strings.Join(declarations, "\n"), 1)
	source = strings.Replace(source, "/*definitions*/", strings.Join(definitions, "\n"), 1)
	dir := t.TempDir()
	cpp := filepath.Join(dir, "local-state-reads.cpp")
	program := filepath.Join(dir, "local-state-reads")
	if err := os.WriteFile(cpp, []byte(source), 0600); err != nil {
		t.Fatal(err)
	}
	if output, err := exec.Command(compiler, "-std=c++20", "-pthread", "-Wall", "-Wextra", "-Werror",
		cpp, "-o", program).CombinedOutput(); err != nil {
		t.Fatalf("build the stored account reads: %v\n%s", err, output)
	}
	ctx, cancel := context.WithTimeout(context.Background(), 2*time.Minute)
	defer cancel()
	output, err := exec.CommandContext(ctx, program).CombinedOutput()
	return string(output), err
}

func TestStoredAccountReadsDoNotWaitOnTheBringUp(t *testing.T) {
	header := stripComments(readAppSource(t, "SdkHost.h"))
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	declarations := []string{}
	definitions := []string{}
	for _, read := range localStateReads {
		declaration := read.declaration.FindString(header)
		if declaration == "" {
			t.Fatalf("SdkHost.h no longer declares %s", read.name)
		}
		declarations = append(declarations, "  "+declaration)
		definitions = append(definitions, definitionBody(t, "SdkHost.cpp", host, read.definition))
	}
	accessor := []string{}
	if declaration := localStateForRead.declaration.FindString(header); declaration != "" {
		declarations = append(declarations, "  "+declaration)
		accessor = append(accessor, definitionBody(t, "SdkHost.cpp", host, localStateForRead.definition))
	}
	output, err := runLocalStateReads(t, declarations, append(accessor, definitions...))
	if err != nil {
		t.Fatalf("stored account reads: %v\n%s", err, output)
	}
	t.Logf("%s", output)

	// the control: the same reads, each taking mutex_ first again, are caught
	// waiting on it
	opening := regexp.MustCompile(`\{[ \t]*\n`)
	waiting := append([]string{}, accessor...)
	for i, definition := range definitions {
		at := opening.FindStringIndex(definition)
		if at == nil {
			t.Fatalf("cannot find the body of %s", localStateReads[i].name)
		}
		waiting = append(waiting, definition[:at[1]]+"  std::scoped_lock controlLock(mutex_);\n"+definition[at[1]:])
	}
	output, err = runLocalStateReads(t, declarations, waiting)
	if err == nil {
		t.Fatalf("reads that take mutex_ passed: the fixture no longer catches the wait\n%s", output)
	}
	for _, read := range localStateReads {
		if !strings.Contains(output, read.name+": waits on mutex_, which the bring-up holds") {
			t.Errorf("the control did not catch %s waiting on mutex_\n%s", read.name, output)
		}
	}
}

// the read handle names the state localState_ names: each place that sets
// localState_ publishes it at once, under mutex_, where loggedIn_ is set too
// (Initialize, ApplyNetworkServer). the lock order is mutex_ ->
// localStateReadMutex_: the publish takes no mutex_ (its caller holds it) and
// makes its sdk call before its lock, the accessor holds its lock only for the
// copy, and the reads take nothing else
func TestLocalStateReadHandleIsSetWithLocalState(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	assignments := regexp.MustCompile(`\blocalState_ = `).FindAllStringIndex(host, -1)
	published := regexp.MustCompile(
		`\blocalState_ = asyncLocalState_->getLocalState\(\);\s*PublishLocalStateReadLocked\(\);`).FindAllStringIndex(host, -1)
	if len(assignments) == 0 || len(published) != len(assignments) {
		t.Errorf("SdkHost.cpp sets localState_ %d times and publishes the read handle after %d of them",
			len(assignments), len(published))
	}
	for _, signature := range []string{"bool SdkHost::Initialize(", "bool SdkHost::ApplyNetworkServer("} {
		quitRequireSequence(t, signature, definitionBody(t, "SdkHost.cpp", host, signature),
			regexp.QuoteMeta("std::scoped_lock lock(mutex_);"),
			regexp.QuoteMeta("PublishLocalStateReadLocked();"),
			regexp.QuoteMeta("loggedIn_.store("))
	}

	publish := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::PublishLocalStateReadLocked(")
	quitRequireSequence(t, "SdkHost::PublishLocalStateReadLocked", publish,
		regexp.QuoteMeta("asyncLocalState_->getLocalState()"),
		regexp.QuoteMeta("std::scoped_lock lock(localStateReadMutex_);"),
		regexp.QuoteMeta("localStateRead_.swap(read);"))
	requireNone(t, "SdkHost::PublishLocalStateReadLocked", publish, "mutex_)")

	accessor := definitionBody(t, "SdkHost.cpp", host, localStateForRead.definition)
	quitRequireSequence(t, "SdkHost::LocalStateForRead", accessor,
		regexp.QuoteMeta("std::scoped_lock lock(localStateReadMutex_);"),
		regexp.QuoteMeta("return localStateRead_;"))
	if strings.Count(accessor, ";") != 2 {
		t.Error("SdkHost::LocalStateForRead must do nothing under its lock but copy the handle")
	}

	for _, read := range localStateReads {
		body := definitionBody(t, "SdkHost.cpp", host, read.definition)
		provideRequire(t, "SdkHost::"+read.name, body, "LocalStateForRead();")
		quitForbid(t, "SdkHost::"+read.name, body, "a pass holds mutex_ through a whole bring-up", "mutex_", "localState_")
	}

	header := stripComments(readAppSource(t, "SdkHost.h"))
	provideRequire(t, "SdkHost.h", header,
		"mutable std::mutex localStateReadMutex_;",
		"std::shared_ptr<const urnet::LocalState> localStateRead_;",
		"void PublishLocalStateReadLocked();")
}
