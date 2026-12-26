// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The user's setting writes off the UI thread (owner report 2026-10-16): the
// ordered write worker (App/OrderedWorker.h) as a C++ spec with negative
// controls that rewrite a copy of the header, and the SdkHost and caller lines
// that use it, read with every comment blanked.

func orderedWorkerProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("ordered worker tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	includeDir := t.TempDir()
	source, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "OrderedWorker.h"))
	if err != nil {
		t.Fatal(err)
	}
	content := string(source)
	if mutate != nil {
		content = mutate(content)
		if content == string(source) {
			t.Fatal("negative control did not change the production OrderedWorker.h")
		}
	}
	if err := os.WriteFile(filepath.Join(includeDir, "OrderedWorker.h"), []byte(content), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(includeDir, "ordered-worker-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I"+includeDir,
		filepath.Join(root, "app", "tools", "ordered-worker-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build ordered worker tests: %v\n%s", err, output)
	}
	return program
}

func TestOrderedWorker(t *testing.T) {
	t.Parallel()
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="OrderedWorker.h" />`) {
		t.Error("App.vcxproj does not list OrderedWorker.h")
	}
	if output, err := exec.Command(orderedWorkerProgram(t, nil)).CombinedOutput(); err != nil {
		t.Fatalf("ordered worker: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

func requireOrderedWorkerFailure(t *testing.T, old, replacement, want string) {
	t.Helper()
	program := orderedWorkerProgram(t, func(source string) string {
		if strings.Count(source, old) != 1 {
			t.Fatalf("OrderedWorker.h no longer has exactly one %q; update this control", old)
		}
		return strings.Replace(source, old, replacement, 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), want) {
		t.Fatalf("negative control was not detected (want %q): %v\n%s", want, err, output)
	}
}

// The defect: a write made on the caller's thread, the UI thread, waits there
// for mutex_ and the device's rpc.
func TestOrderedWorkerRejectsRunningOnTheCallersThread(t *testing.T) {
	t.Parallel()
	requireOrderedWorkerFailure(t,
		"    std::scoped_lock lock(stateLock_);\n    if (stopped_) return false;\n    jobs_.push_back(std::move(job));",
		"    if (job) job();\n    return true;\n    std::scoped_lock lock(stateLock_);\n    if (stopped_) return false;\n    jobs_.push_back(std::move(job));",
		"jobs run off the caller's thread")
}

// Folding writes into the last one would drop a setting's earlier edits and
// reorder two settings' writes.
func TestOrderedWorkerRejectsCoalescing(t *testing.T) {
	t.Parallel()
	requireOrderedWorkerFailure(t, "    jobs_.push_back(std::move(job));",
		"    jobs_.clear();\n    jobs_.push_back(std::move(job));",
		"every job posted runs, in order, none folded into another")
}

// A stop that drops the queued writes loses the user's last edit at a quit.
func TestOrderedWorkerRejectsAStopThatDropsTheQueue(t *testing.T) {
	t.Parallel()
	requireOrderedWorkerFailure(t, "      stopped_ = true;\n    }",
		"      stopped_ = true;\n      jobs_.clear();\n    }",
		"a job queued when the stop came still runs")
}

// A throw that ends the loop leaves every later write queued forever.
func TestOrderedWorkerRejectsAThrowThatEndsTheLoop(t *testing.T) {
	t.Parallel()
	requireOrderedWorkerFailure(t, "      } catch (...) {\n      }",
		"      } catch (...) {\n        return;\n      }",
		"a throwing job does not stop the jobs behind it")
}

// Every drawer mutation hands its write to the worker before it touches
// mutex_ or the device, and the worker stops above the lock with the other
// threads, in the destructor and in the quit.
func TestSettingWritesRunOffTheUiThread(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	posted := regexp.MustCompile(`^\{\s*PostWrite\(`)
	for _, signature := range []string{
		"void SdkHost::SetPerformanceSettings(",
		"void SdkHost::TurnOffPostQuantum(",
		"void SdkHost::SetBlockerEnabled(",
		"void SdkHost::SetKillSwitch(",
		"void SdkHost::SetProvideControlMode(",
		"void SdkHost::SetProvideExtender(",
		"void SdkHost::SetMeasurementsEnabled(",
		"void SdkHost::SetProvideExtenderPortMapping(",
		"void SdkHost::SetProvideShareLimits(",
		"void SdkHost::ApplyDnsSettings(",
		"void SdkHost::ApplyTransportSettings(",
		"void SdkHost::CreateHostRule(",
		"void SdkHost::UpdateHostRule(",
		"void SdkHost::RemoveSplitRule(",
		"void SdkHost::UndoSplitRule(",
		"void SdkHost::SetAppMode(",
	} {
		body := functionBody(host, signature)
		if body == "" {
			t.Errorf("%s is missing", signature)
			continue
		}
		if !posted.MatchString(body) {
			t.Errorf("%s does not hand its write to the write worker first", signature)
		}
	}
	// The split rules controller's quick action: the click returns at once with
	// a handle the write fills, and reads nothing locked on the caller's
	// thread.
	quick := functionBody(host, "std::shared_ptr<std::string> SdkHost::RunQuickAction(")
	quitRequireSequence(t, "RunQuickAction", quick, `PostWrite\("split quick action",`,
		`controller->runQuickAction\(`, `return created;`)
	if at := strings.Index(quick, "PostWrite("); at >= 0 &&
		(strings.Contains(quick[:at], "mutex_") || strings.Contains(quick[:at], "device_")) {
		t.Error("RunQuickAction reads mutex_ or the device on the caller's thread")
	}
	kill := functionBody(host, "void SdkHost::SetKillSwitch(")
	quitRequireSequence(t, "SdkHost::SetKillSwitch", kill,
		`localState_->setRouteLocal\(!on\)`, `device_->setRouteLocal\(!on\)`, `service_\.SetKillSwitch\(on\)`,
		`actual = CurrentKillSwitch\(\);`, `if \(done\) done\(applied, actual\);`)
	post := functionBody(host, "void SdkHost::PostWrite(")
	quitRequireSequence(t, "SdkHost::PostWrite", post, `writer_\.Post\(std::move\(job\)\)`)

	destructor := DefinitionBody(t, "SdkHost.cpp", host, "SdkHost::~SdkHost()")
	quitRequireSequence(t, "SdkHost's destructor", destructor, `writer_\.Stop\(\);`, `std::scoped_lock lock\(mutex_\);`)
	quit := functionBody(host, "void SdkHost::QuitInOrder(")
	quitRequireSequence(t, "SdkHost::QuitInOrder", quit,
		`statsPublisher_\.Stop\(\);`, `writer_\.Stop\(\);`, `std::scoped_lock lock\(mutex_\);`)
}

// The settings page shows the kill switch the last write left, as that write's
// answer, marshalled back to its thread, even when it applied (a load while the
// write was queued showed the value from before it); it reads nothing on the
// UI thread.
func TestKillSwitchToggleReadsBackOffTheUiThread(t *testing.T) {
	page := StripComments(ReadAppSource(t, "SettingsPage.cpp"))
	toggled := functionBody(page, "void SettingsPage::OnKillSwitchToggled(")
	quitRequireSequence(t, "SettingsPage::OnKillSwitchToggled", toggled,
		`const uint64_t write = \+\+killSwitchWrites_;`, `Sdk\(\)\.SetKillSwitch\(wanted, \[`,
		`queue\.TryEnqueue\(`, `if \(write != page\.killSwitchWrites_\) return;`,
		`page\.killSwitch_\.IsOn\(actual\);`, `if \(applied && actual == wanted\) return;`,
		`page\.snackbar_\.Show\(`)
	quitForbid(t, "SettingsPage::OnKillSwitchToggled", toggled,
		"the read-back is the write's answer, taken on the write worker", "CurrentKillSwitch(")
}
