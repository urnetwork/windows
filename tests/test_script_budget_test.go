// SPDX-License-Identifier: MPL-2.0

// The real host launcher must give the complete C++ census its declared package
// budget without changing its phases, caller overrides or fail-fast behavior.
package tests

import (
	"bytes"
	"context"
	"errors"
	"os"
	"os/exec"
	"path/filepath"
	"reflect"
	"regexp"
	"runtime"
	"slices"
	"strings"
	"testing"
	"time"
)

// The fixture's GOMAXPROCS, the CPUs it grants the launcher: the C++ census
// gets one compiler slot per CPU granted. Neither the old fixed 2 nor
// RUN-ALL's 3 on its host, so a hard-coded count fails here.
const windowsHostBudgetGomaxprocs = "5"

// Records value-only command arguments; the first test phase delegates to real Go.
type windowsHostBudgetCall struct {
	directory string
	arguments []string
}

// Every path belongs to this fixture. Only the first phase delegates to
// real Go on its local synthetic package with no external modules.
type windowsHostBudgetFixture struct {
	directory   string
	tracePath   string
	goPath      string
	environment []string
}

// Reads the actual adjacent launcher, including private before/after copies.
func newWindowsHostBudgetFixture(t *testing.T, budget string) *windowsHostBudgetFixture {
	t.Helper()
	_, filename, _, ok := runtime.Caller(0)
	if !ok {
		t.Fatal("cannot locate the launcher regression source")
	}
	source, err := os.ReadFile(filepath.Join(filepath.Dir(filename), "..", "test.sh"))
	if err != nil {
		t.Fatal(err)
	}
	realGo, err := exec.LookPath("go")
	if err != nil {
		t.Fatal(err)
	}
	self := &windowsHostBudgetFixture{
		directory: filepath.Join(t.TempDir(), "host fixture with spaces"),
		goPath:    realGo,
	}
	self.tracePath = filepath.Join(self.directory, "commands")
	for _, directory := range []string{"windows/tests", "windows/tests/insufficientbalance", "build/all/windows", "sdk", "tests", "bin", "markers"} {
		if err := os.MkdirAll(filepath.Join(self.directory, directory), 0700); err != nil {
			t.Fatal(err)
		}
	}
	self.write(t, "windows/test.sh", string(source), 0700)
	self.write(t, "windows/go.mod", "module windows-host.example/fixture\n\ngo 1.23.0\n", 0600)
	self.write(t, "tests/network-intensive-suite-lock.sh", `#!/bin/sh
[ "$#" -eq 2 ] && [ "$1" = --verify-held ] && [ "$2" = run-all ] && exit 0
exit 71
`, 0700)
	shim := `#!/bin/sh
printf '%s\000' "$PWD" "$@" "" >>"$WINDOWS_HOST_BUDGET_TRACE"
last=
for argument do last=$argument; done
if [ "$1" = test ] && [ "$PWD" = "$WINDOWS_HOST_BUDGET_ROOT/windows" ] && [ "$last" = ./tests ]; then
  [ "$WINDOWS_HOST_BUDGET_FAIL_FIRST" != 1 ] || exit 23
  if [ -s "$WINDOWS_HOST_BUDGET_ROOT/markers/race-prepared.test" ]; then
    : > "$WINDOWS_HOST_BUDGET_ROOT/markers/race-built-before-delegation"
  fi
  exec "$WINDOWS_HOST_BUDGET_REAL_GO" "$@"
fi
exit 0
`
	// MSYS bash spells $PWD /tmp/...; pwd -W gives the path Go knows.
	if runtime.GOOS == "windows" {
		shim = strings.ReplaceAll(shim, `"$PWD"`, `"$(pwd -W)"`)
	}
	self.write(t, "bin/go", shim, 0700)
	self.write(t, "windows/tests/budget_test.go", `package fixture

import (
	"flag"
	"os"
	"path/filepath"
	"testing"
	"time"
)

func TestActualPackageBudget(t *testing.T) {
	want, err := time.ParseDuration(os.Getenv("WINDOWS_HOST_BUDGET_EXPECTED"))
	if err != nil { t.Fatal(err) }
	got, err := time.ParseDuration(flag.Lookup("test.timeout").Value.String())
	if err != nil || got != want {
		t.Fatalf("actual Go package budget=%v, want=%v, err=%v", got, want, err)
	}
	if _, ok := t.Deadline(); !ok {
		t.Fatal("the explicit finite package alarm was not installed")
	}
	if err := os.WriteFile(filepath.Join(os.Getenv("WINDOWS_HOST_BUDGET_ROOT"), "markers", "budget"), nil, 0600); err != nil { t.Fatal(err) }
}

func TestFullSiblingCensus(t *testing.T) {
	if err := os.WriteFile(filepath.Join(os.Getenv("WINDOWS_HOST_BUDGET_ROOT"), "markers", "sibling"), nil, 0600); err != nil { t.Fatal(err) }
}
`, 0600)
	replaced := map[string]bool{
		"PATH": true, "URNETWORK_ROOT": true, "URNETWORK_NETWORK_TEST_LOCK_HELD": true,
		"URNETWORK_WINDOWS_HOST_OFFLINE_ADMISSION": true,
		"GOTOOLCHAIN": true, "GOPROXY": true, "GOSUMDB": true, "GOWORK": true, "GOMAXPROCS": true,
		"WINDOWS_HOST_BUDGET_ROOT": true, "WINDOWS_HOST_BUDGET_TRACE": true,
		"WINDOWS_HOST_BUDGET_REAL_GO": true, "WINDOWS_HOST_BUDGET_EXPECTED": true,
		"WINDOWS_HOST_BUDGET_FAIL_FIRST": true,
	}
	for _, entry := range os.Environ() {
		name, _, _ := strings.Cut(entry, "=")
		if !replaced[name] {
			self.environment = append(self.environment, entry)
		}
	}
	self.environment = append(self.environment,
		"PATH="+filepath.Join(self.directory, "bin")+string(os.PathListSeparator)+os.Getenv("PATH"),
		"URNETWORK_ROOT="+filepath.ToSlash(self.directory), "URNETWORK_NETWORK_TEST_LOCK_HELD=1",
		"GOTOOLCHAIN=local", "GOPROXY=off", "GOSUMDB=off", "GOWORK=off", "GOMAXPROCS="+windowsHostBudgetGomaxprocs,
		"WINDOWS_HOST_BUDGET_ROOT="+filepath.ToSlash(self.directory), "WINDOWS_HOST_BUDGET_TRACE="+self.tracePath,
		"WINDOWS_HOST_BUDGET_REAL_GO="+realGo, "WINDOWS_HOST_BUDGET_EXPECTED="+budget,
	)
	return self
}

// Only fixture-owned paths are created; names above are fixed synthetic assets.
func (self *windowsHostBudgetFixture) write(t *testing.T, name, source string, mode os.FileMode) {
	t.Helper()
	if err := os.WriteFile(filepath.Join(self.directory, name), []byte(source), mode); err != nil {
		t.Fatal(err)
	}
}

// A short outer guard protects the fixture, not the package-alarm assertion.
func (self *windowsHostBudgetFixture) run(t *testing.T, arguments ...string) ([]byte, []windowsHostBudgetCall, error) {
	t.Helper()
	ctx, cancel := context.WithTimeout(t.Context(), 45*time.Second)
	defer cancel()
	command := exec.CommandContext(ctx, "bash", append([]string{filepath.Join(self.directory, "windows", "test.sh")}, arguments...)...)
	command.Env = self.environment
	command.WaitDelay = time.Second
	started := time.Now()
	output, commandErr := command.CombinedOutput()
	elapsed := time.Since(started)
	commandErr = errors.Join(commandErr, ctx.Err())
	trace, err := os.ReadFile(self.tracePath)
	if err != nil {
		t.Fatal(err)
	}
	var calls []windowsHostBudgetCall
	var fields []string
	for _, field := range bytes.Split(trace, []byte{0}) {
		if len(field) != 0 {
			fields = append(fields, string(field))
		} else if len(fields) != 0 {
			call := windowsHostBudgetCall{directory: filepath.Clean(fields[0]), arguments: append([]string(nil), fields[1:]...)}
			// the shell's spelling of the one path argument; Clean changes nothing on unix
			if len(call.arguments) > 1 && call.arguments[0] == "-C" {
				call.arguments[1] = filepath.Clean(call.arguments[1])
			}
			calls = append(calls, call)
			fields = nil
		}
	}
	if commandErr != nil {
		t.Logf("host launcher stopped after %s with observed commands %+v", elapsed.Round(time.Millisecond), calls)
	}
	return output, calls, commandErr
}

// All original phases and their exact selectors remain, including license drift.
func (self *windowsHostBudgetFixture) requireCensus(t *testing.T, calls []windowsHostBudgetCall, arguments ...string) {
	t.Helper()
	// -v prints each skip and its reason, which RUN-ALL counts.
	explicitBudget := false
	for _, argument := range arguments {
		if argument == "-timeout" || strings.HasPrefix(argument, "-timeout=") {
			explicitBudget = true
		}
	}
	if explicitBudget {
		// Only the explicit override control accepts an optional default prefix.
		// Copy the observation before normalization; retain all other exact args.
		calls = append([]windowsHostBudgetCall(nil), calls...)
		for index, budget := range map[int]string{0: "30m", 1: "30m", 2: "30m", 5: "35m"} {
			if len(calls) > index && len(calls[index].arguments) >= 3 && calls[index].arguments[0] == "test" &&
				calls[index].arguments[1] == "-timeout" && calls[index].arguments[2] == budget {
				calls[index].arguments = append([]string{"test"}, calls[index].arguments[3:]...)
			}
		}
	}
	// one package command: its budget, its compiler slots, its own flags, the
	// caller's arguments and the package
	census := func(budget string, flags []string, target string) windowsHostBudgetCall {
		command := []string{"test"}
		if !explicitBudget {
			command = append(command, "-timeout", budget)
		}
		command = append(command, "-parallel", windowsHostBudgetGomaxprocs)
		command = append(append(append(command, flags...), arguments...), target)
		return windowsHostBudgetCall{directory: filepath.Join(self.directory, "windows"), arguments: command}
	}
	var want []windowsHostBudgetCall
	for _, skip := range windowsHostPartSkips(t) {
		want = append(want, census("30m", []string{"-skip", skip, "-v"}, "./tests"))
	}
	second := append([]string{"test", "-v"}, arguments...)
	second = append(second, "./tests/insufficientbalance")
	third := append([]string{"test", "-v"}, arguments...)
	third = append(third, "./...")
	want = append(want,
		windowsHostBudgetCall{directory: filepath.Join(self.directory, "windows"), arguments: second},
		windowsHostBudgetCall{directory: filepath.Join(self.directory, "build", "all", "windows"), arguments: third},
		census("35m", []string{"-v"}, "./tests/sdkpresentation"),
		windowsHostBudgetCall{directory: filepath.Join(self.directory, "windows"), arguments: []string{"-C", filepath.Join(self.directory, "sdk"), "run", "./licenses", "-check", "windows"}},
	)
	if !reflect.DeepEqual(calls, want) {
		t.Fatalf("host launcher changed its complete command census: got=%+v want=%+v", calls, want)
	}
	for _, marker := range []string{"budget", "sibling"} {
		if _, err := os.Stat(filepath.Join(self.directory, "markers", marker)); err != nil {
			t.Fatalf("actual Go fixture omitted %s: %v", marker, err)
		}
	}
}

// What each part of ./tests leaves out, as test.sh spells it.
func windowsHostPartSkips(t *testing.T) []string {
	t.Helper()
	source, err := os.ReadFile(filepath.Join(RepositoryRoot(t), "test.sh"))
	if err != nil {
		t.Fatal(err)
	}
	var skips []string
	for _, match := range regexp.MustCompile(`-skip '([^']+)' -v "\$@" \./tests\)`).FindAllStringSubmatch(string(source), -1) {
		skips = append(skips, match[1])
	}
	if len(skips) != 3 {
		t.Fatalf("test.sh runs ./tests in %d parts, want 3: %q", len(skips), skips)
	}
	return skips
}

// Each test this package's binary lists runs in one part of ./tests, and so
// does a name that no test has yet: the last part takes what the others leave.
func TestWindowsHostPartsRunEachTestOnce(t *testing.T) {
	skips := windowsHostPartSkips(t)
	output, err := exec.Command(os.Args[0], "-test.list", ".").Output()
	if err != nil {
		t.Fatalf("list the package's tests: %v", err)
	}
	names := strings.Fields(string(output))
	if !slices.Contains(names, t.Name()) {
		t.Fatalf("the test binary's list of %d tests lacks %s", len(names), t.Name())
	}
	for _, name := range append(names, "Test", "TestS", "TestSi", "TestSj", "TestSDK", "Test9", "Test_name", "TestÄ", "Example", "FuzzName") {
		partCount := 0
		for _, skip := range skips {
			if !regexp.MustCompile(skip).MatchString(name) {
				partCount += 1
			}
		}
		if partCount != 1 {
			t.Errorf("%s runs in %d parts of ./tests, want 1", name, partCount)
		}
	}
}

// The prior launcher implicitly installs 10m; this assertion fails immediately,
// without waiting for a slow child or inferring elapsed-time failure.
func TestWindowsHostScriptDeclaresAggregatePackageBudget(t *testing.T) {
	fixture := newWindowsHostBudgetFixture(t, "30m")
	output, calls, err := fixture.run(t)
	if err != nil {
		t.Fatalf("declared complete-package budget: %v\n%s", err, output)
	}
	fixture.requireCensus(t, calls)
}

// A focused caller retains its deliberately narrower deadline in all Go phases.
func TestWindowsHostScriptPreservesExplicitPackageBudget(t *testing.T) {
	for _, c := range []struct {
		budget    string
		arguments []string
	}{
		{budget: "17s", arguments: []string{"-timeout=17s", "-count=1"}},
		{budget: "19s", arguments: []string{"-timeout", "19s", "-count=1"}},
	} {
		fixture := newWindowsHostBudgetFixture(t, c.budget)
		output, calls, err := fixture.run(t, c.arguments...)
		if err != nil {
			t.Fatalf("explicit caller package budget %q: %v\n%s", c.budget, err, output)
		}
		fixture.requireCensus(t, calls, c.arguments...)
	}
}

// An actual failed first phase still stops the script before unrelated work.
func TestWindowsHostScriptPreservesFirstFailure(t *testing.T) {
	fixture := newWindowsHostBudgetFixture(t, "30m")
	fixture.environment = append(fixture.environment, "WINDOWS_HOST_BUDGET_FAIL_FIRST=1")
	_, calls, err := fixture.run(t)
	var exited *exec.ExitError
	if !errors.As(err, &exited) || exited.ExitCode() != 23 || len(calls) != 1 {
		t.Fatalf("launcher hid or continued beyond first failure: status=%v calls=%+v", err, calls)
	}
}

// The real shell preserves both Go modes and one space-containing selector,
// with exact argument order and the original working directory in every phase.
func TestWindowsHostScriptPreservesCallerModesArgumentsAndDirectories(t *testing.T) {
	selector := "^(TestActualPackageBudget|TestFullSiblingCensus)$|synthetic selector with spaces"
	for _, arguments := range [][]string{
		{"-count=1", "-run", selector},
		{"-race", "-count=1", "-run", selector},
	} {
		fixture := newWindowsHostBudgetFixture(t, "30m")
		raceMode := arguments[0] == "-race"
		if raceMode {
			// Compile the identical fixture before starting the shell guard. A
			// fresh cache needs the separate race-instrumented dependencies.
			deadline := time.Now().Add(5 * time.Minute)
			if packageDeadline, ok := t.Deadline(); ok && packageDeadline.Before(deadline) {
				deadline = packageDeadline
			}
			ctx, cancel := context.WithDeadline(t.Context(), deadline)
			command := exec.CommandContext(ctx, fixture.goPath, "test", "-race", "-c",
				"-o", filepath.Join(fixture.directory, "markers", "race-prepared.test"), "./tests")
			command.Dir = filepath.Join(fixture.directory, "windows")
			command.Env = fixture.environment
			command.WaitDelay = time.Second
			output, err := command.CombinedOutput()
			err = errors.Join(err, ctx.Err())
			cancel()
			if err != nil {
				t.Fatalf("compile race fixture: %v\n%s", err, output)
			}
		}
		output, calls, err := fixture.run(t, arguments...)
		if err != nil {
			t.Fatalf("caller mode and quoted arguments %q: %v\n%s", arguments, err, output)
		}
		fixture.requireCensus(t, calls, arguments...)
		_, err = os.Stat(filepath.Join(fixture.directory, "markers", "race-built-before-delegation"))
		if raceMode && err != nil {
			t.Fatalf("race compiler setup did not finish before guarded delegation: %v", err)
		}
		if !raceMode && !os.IsNotExist(err) {
			t.Fatalf("plain Go fixture unexpectedly recorded race setup: %v", err)
		}
	}
}
