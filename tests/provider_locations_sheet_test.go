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

// the provider-locations sheet's calls into SdkHost, which it makes on the ui
// thread: as it opens and on every push (the selection, read back), a row tap
// (select), the globe's wheel (step), a row's remove, the current location
// (Render), and the stay on a provider's row, its location on Stay and the
// current location's pinned extender (connect EXTENDER.md K10). the selection
// calls took mutex_, which a session pass holds
// through a whole bring-up, so the sheet froze the window for that long: a
// remote change or a locations push lands while a reconnect holds it. the
// remove also waited for its rpc to the service on the ui thread
// (DeviceRemote.RemoveConnectedProvider answers once the service does). the
// selection calls reach the view controller through a handle of their own now
// (ProviderLocationsController), and the remove runs on the write worker
type providerSheetCall struct {
	name        string
	declaration *regexp.Regexp
	definition  string
}

var providerSheetCalls = []providerSheetCall{
	{
		name:        "SelectedProviderClientId",
		declaration: regexp.MustCompile(`std::string SelectedProviderClientId\(\)[^;{]*;`),
		definition:  "std::string SdkHost::SelectedProviderClientId(",
	},
	{
		name:        "SetSelectedProviderClientId",
		declaration: regexp.MustCompile(`void SetSelectedProviderClientId\([^;{]*;`),
		definition:  "void SdkHost::SetSelectedProviderClientId(",
	},
	{
		name:        "StepProviderSelection",
		declaration: regexp.MustCompile(`void StepProviderSelection\([^;{]*;`),
		definition:  "void SdkHost::StepProviderSelection(",
	},
	{
		name:        "RemoveConnectedProvider",
		declaration: regexp.MustCompile(`void RemoveConnectedProvider\([^;{]*;`),
		definition:  "void SdkHost::RemoveConnectedProvider(",
	},
	{
		name:        "SelectedLocation",
		declaration: regexp.MustCompile(`std::optional<urnet::ConnectLocation> SelectedLocation\(\)[^;{]*;`),
		definition:  "std::optional<urnet::ConnectLocation> SdkHost::SelectedLocation(",
	},
	{
		name:        "StayOnExitOf",
		declaration: regexp.MustCompile(`struct StayOnExitView \{[^}]*\};\s*StayOnExitView StayOnExitOf\([^;{]*;`),
		definition:  "SdkHost::StayOnExitView SdkHost::StayOnExitOf(",
	},
	{
		name:        "StayOnExitLocation",
		declaration: regexp.MustCompile(`std::optional<urnet::ConnectLocation> StayOnExitLocation\([^;{]*;`),
		definition:  "std::optional<urnet::ConnectLocation> SdkHost::StayOnExitLocation(",
	},
	{
		name:        "StayingExtenderIp",
		declaration: regexp.MustCompile(`std::string StayingExtenderIp\(\)[^;{]*;`),
		definition:  "std::string SdkHost::StayingExtenderIp(",
	},
}

// what the calls use: the write worker's post, and the view controller's
// handle, which the fixture takes when SdkHost.h declares it
var providerSheetPostWrite = providerSheetCall{
	name:        "PostWrite",
	declaration: regexp.MustCompile(`void PostWrite\([^;{]*;`),
	definition:  "void SdkHost::PostWrite(",
}

var providerSheetController = providerSheetCall{
	name:        "ProviderLocationsController",
	declaration: regexp.MustCompile(`std::shared_ptr<urnet::ProviderLocationsViewController> ProviderLocationsController\(\)[^;{]*;`),
	definition:  "std::shared_ptr<urnet::ProviderLocationsViewController> SdkHost::ProviderLocationsController(",
}

// the view controller member as SdkHost.h declares it, whatever holds it
var providerSheetControllerMember = regexp.MustCompile(
	`std::(?:optional|shared_ptr)<urnet::ProviderLocationsViewController> providerLocationsVc_;`)

// a host with the real declarations and definitions, over a fake sdk: a view
// controller over three providers west to east, which hands the selection of
// a removed provider to the nearest one west of it (else east), and a device
// whose removal is an rpc that waits while the service holds its answer. the
// write worker is the real one (OrderedWorker.h). mutex_ and the service tell
// when the ui thread waits on them. each call is made on a ui thread once
// while a bring-up holds mutex_ (a barrier, not a sleep), and the remove once
// more while the service holds the removal's answer: the call must answer
// rather than wait. then the effects: the view controller took the calls in
// the order the ui made them, the service took the removals in that order,
// and the removed selection was handed on. the time bounds only end a run
// that does neither
const providerSheetFixture = `#include <chrono>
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
#include <type_traits>
#include <utility>
#include <vector>

#include "OrderedWorker.h"

template <typename... Args>
void LogWarn(const char*, Args&&...) {}
template <typename... Args>
void LogInfo(const char*, Args&&...) {}

// what the ui thread waits on, told to the test's main thread: it counts only
// the ui thread's waits, never the write worker's
struct Watch {
  std::mutex lock;
  std::condition_variable changed;
  std::thread::id ui;
  int mutexWaiting = 0;
  int rpcWaiting = 0;
  bool done = false;
  bool answered = false;

  void Reset(std::thread::id thread) {
    std::lock_guard<std::mutex> guard(lock);
    ui = thread;
    mutexWaiting = 0;
    rpcWaiting = 0;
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

namespace urnet {
struct ConnectLocation {
  std::string name;
};

inline constexpr const char* StayOnExitNone = "none";
struct StayOnExit {
  std::string State;
  std::string ExtenderIp;
};

// the service's side of a removal: it takes them in order, and holds its
// answer while held
struct Service {
  std::mutex lock;
  std::condition_variable changed;
  bool held = false;
  std::vector<std::string> removed;

  void Hold() {
    std::lock_guard<std::mutex> guard(lock);
    held = true;
  }
  void Release() {
    {
      std::lock_guard<std::mutex> guard(lock);
      held = false;
    }
    changed.notify_all();
  }
  void Remove(const std::string& clientId) {
    std::unique_lock<std::mutex> guard(lock);
    removed.push_back(clientId);
    if (held) {
      guard.unlock();
      watch.Count(watch.rpcWaiting, 1);
      guard.lock();
      changed.wait(guard, [&] { return !held; });
      guard.unlock();
      watch.Count(watch.rpcWaiting, -1);
      guard.lock();
    }
    changed.notify_all();
  }
  bool WaitRemoved(size_t count) {
    std::unique_lock<std::mutex> guard(lock);
    return changed.wait_for(guard, std::chrono::seconds(30),
                            [&] { return count <= removed.size(); });
  }
};

// DeviceRemote.RemoveConnectedProvider: an rpc to the service
class DeviceRemote {
 public:
  explicit DeviceRemote(std::shared_ptr<Service> service) : service_(std::move(service)) {}
  void removeConnectedProvider(const std::string& clientId) const { service_->Remove(clientId); }

 private:
  std::shared_ptr<Service> service_;
};

// the view controller's window and selection
struct ProviderWindow {
  std::mutex lock;
  std::vector<std::string> wheel;
  std::string selected;
  std::vector<std::string> calls;
};

class ProviderLocationsViewController {
 public:
  ProviderLocationsViewController(std::shared_ptr<ProviderWindow> window,
                                  std::shared_ptr<Service> service)
      : window_(std::move(window)), service_(std::move(service)) {}
  ProviderLocationsViewController(const ProviderLocationsViewController&) = delete;
  ProviderLocationsViewController& operator=(const ProviderLocationsViewController&) = delete;

  std::string getSelectedClientId() const {
    std::lock_guard<std::mutex> guard(window_->lock);
    return window_->selected;
  }
  // the stay on a provider's row, its location and the current location's
  // pin: from state, as the device getters answer
  std::optional<StayOnExit> getStayOnExit(const std::string&) const {
    return StayOnExit{"offer", "192.0.2.10"};
  }
  std::optional<ConnectLocation> getStayOnExitLocation(const std::string& clientId) const {
    return ConnectLocation{"stay " + clientId};
  }
  std::string getStayingExtenderIp() const { return "192.0.2.10"; }
  void setSelectedClientId(const std::string& clientId) const {
    std::lock_guard<std::mutex> guard(window_->lock);
    window_->calls.push_back("select " + clientId);
    window_->selected = clientId;
  }
  void stepSelection(int64_t steps) const {
    std::lock_guard<std::mutex> guard(window_->lock);
    window_->calls.push_back("step " + std::to_string(steps));
    const int64_t count = static_cast<int64_t>(window_->wheel.size());
    for (int64_t index = 0; index < count; ++index) {
      if (window_->wheel[index] != window_->selected) continue;
      int64_t next = index + steps;
      if (next < 0) next = 0;
      if (count <= next) next = count - 1;
      window_->selected = window_->wheel[next];
      return;
    }
  }
  // the selection moves up front, then the device's rpc, then the window
  // drops the provider
  void removeProvider(const std::string& clientId) const {
    {
      std::lock_guard<std::mutex> guard(window_->lock);
      window_->calls.push_back("remove " + clientId);
      if (window_->selected == clientId) {
        std::string next;
        for (size_t index = 0; index < window_->wheel.size(); ++index) {
          if (window_->wheel[index] != clientId) continue;
          if (0 < index) {
            next = window_->wheel[index - 1];
          } else if (index + 1 < window_->wheel.size()) {
            next = window_->wheel[index + 1];
          }
        }
        window_->selected = next;
      }
    }
    service_->Remove(clientId);
    std::lock_guard<std::mutex> guard(window_->lock);
    for (auto it = window_->wheel.begin(); it != window_->wheel.end(); ++it) {
      if (*it == clientId) {
        window_->wheel.erase(it);
        break;
      }
    }
  }

 private:
  std::shared_ptr<ProviderWindow> window_;
  std::shared_ptr<Service> service_;
};
}  // namespace urnet

// mutex_ as a pass holds it: it tells when the ui thread waits on it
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

struct SdkHost {
/*declarations*/

  SessionLock mutex_;
  std::mutex drawerMutex_;
  std::optional<urnet::DeviceRemote> device_;
/*members*/
  std::mutex selectedLocationMutex_;
  std::optional<urnet::ConnectLocation> selectedLocation_;
  urnw::OrderedWorker writer_;
};

/*definitions*/

template <typename T>
struct IsSharedPtr : std::false_type {};
template <typename T>
struct IsSharedPtr<std::shared_ptr<T>> : std::true_type {};

// the controller as the session opens it, into whatever holds it
template <typename Member, typename... Args>
void OpenController(Member& member, Args&&... args) {
  if constexpr (IsSharedPtr<Member>::value) {
    member = std::make_shared<typename Member::element_type>(std::forward<Args>(args)...);
  } else {
    member.emplace(std::forward<Args>(args)...);
  }
}

namespace {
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
      return watch.done || 0 < watch.mutexWaiting || 0 < watch.rpcWaiting;
    });
    if (!settled) {
      std::printf("%s: neither answered nor waited %s in 30 s\n", call.name, whileHeld);
    } else if (!watch.done && 0 < watch.mutexWaiting) {
      std::printf("%s: waits on mutex_ %s\n", call.name, whileHeld);
    } else if (!watch.done) {
      std::printf("%s: waits on the service's answer to its removal %s\n", call.name, whileHeld);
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
}  // namespace

int main() {
  auto service = std::make_shared<urnet::Service>();
  auto window = std::make_shared<urnet::ProviderWindow>();
  window->wheel = {"provider-west", "provider-middle", "provider-east"};
  window->selected = "provider-middle";
  int failures = 0;
  {
    SdkHost host;
    host.device_.emplace(service);
    OpenController(host.providerLocationsVc_, window, service);
    host.selectedLocation_ = urnet::ConnectLocation{"example exit"};

    // the sheet's calls in the order a user makes them: the selection read
    // back, a row tap, a wheel step west, the selected row's remove, the
    // current location, and a row's stay, its location and the current
    // location's pin
    const std::vector<Call> bringUpCalls = {
        {"SelectedProviderClientId",
         [](SdkHost& h) { return h.SelectedProviderClientId() == "provider-middle"; }},
        {"SetSelectedProviderClientId",
         [](SdkHost& h) {
           h.SetSelectedProviderClientId("provider-east");
           return true;
         }},
        {"StepProviderSelection",
         [](SdkHost& h) {
           h.StepProviderSelection(-1);
           return true;
         }},
        {"RemoveConnectedProvider",
         [](SdkHost& h) {
           h.RemoveConnectedProvider("provider-middle");
           return true;
         }},
        {"SelectedLocation",
         [](SdkHost& h) {
           const std::optional<urnet::ConnectLocation> location = h.SelectedLocation();
           return location && location->name == "example exit";
         }},
        {"StayOnExitOf",
         [](SdkHost& h) {
           const SdkHost::StayOnExitView stay = h.StayOnExitOf("provider-west");
           return stay.state == "offer" && stay.extenderIp == "192.0.2.10";
         }},
        {"StayOnExitLocation",
         [](SdkHost& h) {
           const std::optional<urnet::ConnectLocation> location = h.StayOnExitLocation("provider-west");
           return location && location->name == "stay provider-west";
         }},
        {"StayingExtenderIp", [](SdkHost& h) { return h.StayingExtenderIp() == "192.0.2.10"; }},
    };
    for (const Call& call : bringUpCalls) {
      std::promise<void> held;
      std::promise<void> release;
      std::thread bringUp([&] {
        host.mutex_.held.lock();
        held.set_value();
        release.get_future().wait();
        host.mutex_.held.unlock();
      });
      held.get_future().wait();
      if (!Answers(host, call, "while the bring-up holds mutex_", [&] { release.set_value(); })) {
        ++failures;
      }
      bringUp.join();
    }

    // a remove while the service holds the answer to the removal
    service->Hold();
    const Call remove = {"RemoveConnectedProvider", [](SdkHost& h) {
                           h.RemoveConnectedProvider("provider-east");
                           return true;
                         }};
    if (!Answers(host, remove, "while the service holds the removal's answer",
                 [&] { service->Release(); })) {
      ++failures;
    }

    if (!service->WaitRemoved(2)) {
      std::printf("the removals never reached the service\n");
      ++failures;
    }
    // the write worker is joined when the host goes, after its queued jobs
  }

  const std::vector<std::string> wantCalls = {"select provider-east", "step -1",
                                              "remove provider-middle", "remove provider-east"};
  const std::vector<std::string> wantRemoved = {"provider-middle", "provider-east"};
  std::lock_guard<std::mutex> windowGuard(window->lock);
  if (window->calls != wantCalls) {
    std::printf("the view controller took the calls out of the order made:");
    for (const std::string& call : window->calls) std::printf(" [%s]", call.c_str());
    std::printf("\n");
    ++failures;
  }
  std::lock_guard<std::mutex> serviceGuard(service->lock);
  if (service->removed != wantRemoved) {
    std::printf("the service took the removals out of the order made:");
    for (const std::string& clientId : service->removed) std::printf(" [%s]", clientId.c_str());
    std::printf("\n");
    ++failures;
  }
  // the selected provider's remove handed the selection to the one west of it
  if (window->selected != "provider-west") {
    std::printf("the remove of the selected provider left the selection on '%s'\n",
                window->selected.c_str());
    ++failures;
  }
  return failures == 0 ? 0 : 1;
}
`

// builds the fixture over the given declarations, members and definitions and
// runs it; the error is the program's. the context bound only ends a run that
// hangs
func runProviderSheetCalls(t *testing.T, declarations, members, definitions []string) (string, error) {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("provider-locations sheet tests require a C++20 compiler: ", err)
	}
	source := strings.Replace(providerSheetFixture, "/*declarations*/", strings.Join(declarations, "\n"), 1)
	source = strings.Replace(source, "/*members*/", strings.Join(members, "\n"), 1)
	source = strings.Replace(source, "/*definitions*/", strings.Join(definitions, "\n"), 1)
	dir := t.TempDir()
	cpp := filepath.Join(dir, "provider-sheet-calls.cpp")
	program := filepath.Join(dir, "provider-sheet-calls")
	if err := os.WriteFile(cpp, []byte(source), 0600); err != nil {
		t.Fatal(err)
	}
	include := filepath.Join(RepositoryRoot(t), "app", "src", "App")
	if output, err := exec.Command(compiler, "-std=c++20", "-pthread", "-Wall", "-Wextra", "-Werror",
		"-I", include, cpp, "-o", program).CombinedOutput(); err != nil {
		t.Fatalf("build the provider-locations sheet calls: %v\n%s", err, output)
	}
	ctx, cancel := context.WithTimeout(context.Background(), 3*time.Minute)
	defer cancel()
	output, err := exec.CommandContext(ctx, program).CombinedOutput()
	return string(output), err
}

// the sheet's calls with their declarations and definitions from SdkHost.h and
// SdkHost.cpp, with what they use; the definitions of the calls are last, in
// providerSheetCalls' order
func providerSheetSources(t *testing.T) (declarations, members, used, calls []string) {
	t.Helper()
	header := StripComments(ReadAppSource(t, "SdkHost.h"))
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	for _, call := range append([]providerSheetCall{providerSheetPostWrite}, providerSheetCalls...) {
		declaration := call.declaration.FindString(header)
		if declaration == "" {
			t.Fatalf("SdkHost.h no longer declares %s", call.name)
		}
		declarations = append(declarations, "  "+declaration)
	}
	used = append(used, DefinitionBody(t, "SdkHost.cpp", host, providerSheetPostWrite.definition))
	if declaration := providerSheetController.declaration.FindString(header); declaration != "" {
		declarations = append(declarations, "  "+declaration)
		used = append(used, DefinitionBody(t, "SdkHost.cpp", host, providerSheetController.definition))
	}
	member := providerSheetControllerMember.FindString(header)
	if member == "" {
		t.Fatal("SdkHost.h no longer declares the provider-locations view controller providerLocationsVc_")
	}
	members = append(members, "  "+member)
	for _, call := range providerSheetCalls {
		calls = append(calls, DefinitionBody(t, "SdkHost.cpp", host, call.definition))
	}
	return declarations, members, used, calls
}

func TestProviderLocationsSheetDoesNotWaitOnTheBringUp(t *testing.T) {
	t.Parallel()
	declarations, members, used, calls := providerSheetSources(t)
	output, err := runProviderSheetCalls(t, declarations, members, append(append([]string{}, used...), calls...))
	if err != nil {
		t.Fatalf("provider-locations sheet calls: %v\n%s", err, output)
	}
	t.Logf("%s", output)

	// the control: the same calls, each taking mutex_ first again, are caught
	// waiting on it
	opening := regexp.MustCompile(`\{[ \t]*\n`)
	waiting := append([]string{}, used...)
	for i, definition := range calls {
		at := opening.FindStringIndex(definition)
		if at == nil {
			t.Fatalf("cannot find the body of %s", providerSheetCalls[i].name)
		}
		waiting = append(waiting, definition[:at[1]]+"  std::scoped_lock controlLock(mutex_);\n"+definition[at[1]:])
	}
	output, err = runProviderSheetCalls(t, declarations, members, waiting)
	if err == nil {
		t.Fatalf("calls that take mutex_ passed: the fixture no longer catches the wait\n%s", output)
	}
	for _, call := range providerSheetCalls {
		if !strings.Contains(output, call.name+": waits on mutex_ while the bring-up holds mutex_") {
			t.Errorf("the control did not catch %s waiting on mutex_\n%s", call.name, output)
		}
	}

	// the control: a remove that calls the view controller on the ui thread is
	// caught waiting for the service's answer
	inline := append([]string{}, used...)
	for i, definition := range calls {
		if providerSheetCalls[i].name == "RemoveConnectedProvider" {
			definition = "void SdkHost::RemoveConnectedProvider(const std::string& clientId) {\n" +
				"  if (providerLocationsVc_) providerLocationsVc_->removeProvider(clientId);\n}\n"
		}
		inline = append(inline, definition)
	}
	output, err = runProviderSheetCalls(t, declarations, members, inline)
	if err == nil {
		t.Fatalf("a remove that waits for the service passed: the fixture no longer catches the wait\n%s", output)
	}
	if !strings.Contains(output,
		"RemoveConnectedProvider: waits on the service's answer to its removal while the service holds the removal's answer") {
		t.Errorf("the control did not catch the remove waiting for the service\n%s", output)
	}
}

// the sheet calls SdkHost only through the calls the fixture above makes on a
// ui thread, and Connect, which records the connect for the session worker
// under pendingMutex_ (RequestSession) and returns. a call added to the sheet
// that is not among them is a call nothing shows answers on the ui thread
func TestProviderLocationsSheetCallsOnlyCallsThatAnswer(t *testing.T) {
	sheet := StripComments(ReadAppSource(t, "ProviderLocationsSheet.cpp"))
	answering := map[string]bool{"Connect": true}
	for _, call := range providerSheetCalls {
		answering[call.name] = true
	}
	made := regexp.MustCompile(`\bsdk_\.(\w+)\(`).FindAllStringSubmatch(sheet, -1)
	if len(made) == 0 {
		t.Fatal("ProviderLocationsSheet.cpp makes no sdk_ calls: update this contract")
	}
	for _, call := range made {
		if !answering[call[1]] {
			t.Errorf("ProviderLocationsSheet.cpp calls SdkHost::%s on the ui thread, which no test shows answers while the bring-up holds mutex_", call[1])
		}
	}
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	for _, signature := range []string{
		"void SdkHost::Connect(const urnet::ConnectLocation& location)",
		"void SdkHost::RequestSession(SessionRequest request)",
	} {
		requireNone(t, signature, DefinitionBody(t, "SdkHost.cpp", host, signature), "lock(mutex_)")
	}
}
