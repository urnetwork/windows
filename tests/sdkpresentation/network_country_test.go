// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The network country (open bug P052): the country of the mobile broadband
// network carrying the default route, which the sdk's extender dials fall back
// to while the extender hint cannot be fetched. The pure parts run in
// app/tools/network-country-tests.cpp (the decision and the watch) and
// network-country-protocol-tests.cpp (the wire) against the production
// headers; the reader, SdkHost, ServiceClient and the service need Windows
// (and the app WinRT), so what they must keep doing is read off their sources,
// with comments stripped so prose cannot satisfy a contract.

// The headers the harnesses include, by their directory under app/src. They
// are copied into a fixture tree of the same shape (NetworkCountryWatch.h
// reaches the shared coalescer as ../Service/NetworkChangeNotify.h), so
// `mutate`, keyed by file name, can rewrite one for a negative control.
var networkCountryHeaderDirs = map[string]string{
	"NetworkCountry.h":      "Common",
	"Protocol.h":            "Common",
	"ProvideLifecycle.h":    "Common",
	"DiagnosticLines.h":     "Common",
	"NetworkCountryWatch.h": "App",
	"NetworkChangeNotify.h": "Service",
}

const (
	networkCountryHarness         = "network-country-tests.cpp"
	networkCountryProtocolHarness = "network-country-protocol-tests.cpp"
)

// Builds `harness` against a fixture copy of the headers, `mutate` applied, and
// returns the program's path.
func networkCountryTestProgram(t *testing.T, harness string, mutate map[string]func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("network country tests require a C++20 compiler: ", err)
	}
	root := tests.RepositoryRoot(t)
	fixture := t.TempDir()
	for name, dir := range networkCountryHeaderDirs {
		source, err := os.ReadFile(filepath.Join(root, "app", "src", dir, name))
		if err != nil {
			t.Fatal(err)
		}
		content := string(source)
		if change := mutate[name]; change != nil {
			content = change(content)
			if content == string(source) {
				t.Fatalf("negative control did not change the production %s", name)
			}
		}
		if err := os.MkdirAll(filepath.Join(fixture, dir), 0700); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(filepath.Join(fixture, dir, name), []byte(content), 0600); err != nil {
			t.Fatal(err)
		}
	}
	program := filepath.Join(fixture, strings.TrimSuffix(harness, ".cpp"))
	args := []string{"-std=c++20", "-pthread", "-Wall", "-Wextra", "-Werror",
		"-I" + filepath.Join(fixture, "Common"), "-I" + filepath.Join(fixture, "App")}
	if harness == networkCountryProtocolHarness {
		args = append(args, provideJsonFlags(t)...)
	}
	args = append(args, filepath.Join(root, "app", "tools", harness), "-o", program)
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build %s: %v\n%s", harness, err, output)
	}
	return program
}

// Builds and runs `harness` against the production headers; it must pass.
func runNetworkCountryHarness(t *testing.T, harness string) {
	t.Helper()
	program := networkCountryTestProgram(t, harness, nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("%s: %v\n%s", harness, err, output)
	} else {
		t.Logf("%s", output)
	}
}

// Execute the spec: the table, the provider id, the election, the adapter and
// registration rules, the decision, what the service makes of a payload, and
// the watch's thread.
func TestNetworkCountry(t *testing.T) {
	t.Parallel()
	runNetworkCountryHarness(t, networkCountryHarness)
}

// Execute the wire spec: the verb, the start fields and an older app's
// silence, and the provider-only device kept when only the country moves.
func TestNetworkCountryProtocol(t *testing.T) {
	t.Parallel()
	runNetworkCountryHarness(t, networkCountryProtocolHarness)
}

// One negative control: a rewrite of the production headers, and the failure
// line the harness must print for it.
type networkCountryControl struct {
	name   string
	mutate map[string]func(string) string
	want   string
	// This mutation must leave every independent assertion passing.
	onlyFailure bool
}

// Runs `harness` against each control's rewritten headers and reports, by
// name, every control the harness does not fail on with the wanted line.
func requireNetworkCountryFailures(t *testing.T, harness string, controls []networkCountryControl) {
	t.Helper()
	for _, control := range controls {
		program := networkCountryTestProgram(t, harness, control.mutate)
		output, err := exec.Command(program).CombinedOutput()
		failures := 0
		found := false
		for _, line := range strings.Split(string(output), "\n") {
			failure, ok := strings.CutPrefix(strings.TrimSpace(line), "FAIL ")
			if !ok {
				continue
			}
			failures++
			if failure == control.want || (!control.onlyFailure && strings.HasPrefix(failure, control.want)) {
				found = true
			}
		}
		exited, ok := err.(*exec.ExitError)
		if !ok || exited.ExitCode() != 1 || !found || (control.onlyFailure && failures != 1) {
			t.Errorf("negative control %q (want %q, only failure %t): %v\n%s",
				control.name, control.want, control.onlyFailure, err, output)
		}
	}
}

// Each rule of the decision, put back the way that reports a wrong country.
func TestNetworkCountryRejectsDishonestRules(t *testing.T) {
	t.Parallel()
	requireNetworkCountryFailures(t, networkCountryHarness, []networkCountryControl{
		{
			name: "a country for Wi-Fi",
			mutate: map[string]func(string) string{"NetworkCountry.h": tests.ReplaceOnce(
				"if (!facts.mobileBroadband) return none(kSourceNotMobileBroadband);",
				"if (!facts.mobileBroadband) return Reading{.code = \"us\", .source = std::string(kSourceUnknown)};")},
			want: "decision: Wi-Fi or Ethernet, no country (never the locale)",
		},
		{
			name: "a CDMA system id read as an MCC",
			mutate: map[string]func(string) string{"NetworkCountry.h": tests.ReplaceOnce(
				"return (dataClass & kDataClass3gpp) != 0 && (dataClass & kDataClass3gpp2) == 0;",
				"return (dataClass & kDataClass3gpp) != 0;")},
			want: "data class: a mixed 3GPP and CDMA class is not 3GPP",
		},
		{
			name: "a searching modem taken as registered",
			mutate: map[string]func(string) string{"NetworkCountry.h": tests.ReplaceOnce(
				"return registerState == kRegisterStateHome ||",
				"return registerState == 2 || registerState == kRegisterStateHome ||")},
			want: "registration: state 2 is not registered",
		},
		{
			name: "a link that is down elected",
			mutate: map[string]func(string) string{"NetworkCountry.h": tests.ReplaceOnce(
				"if (!route.connected || route.ifIndex == 0) continue;",
				"if (route.ifIndex == 0) continue;")},
			want: "election: a link that is down carries nothing",
		},
		{
			name: "a provider id of any length",
			mutate: map[string]func(string) string{"NetworkCountry.h": tests.ReplaceOnce(
				"if (providerId.size() != 5 && providerId.size() != 6) return {};",
				"if (providerId.size() < 5) return {};")},
			want: "provider id: \"2500123\" is not MCC+MNC",
		},
	})
}

// The wire: a start_tunnel reader that drops the country, and a provider-only
// device rebuilt for a new country instead of taking it in place.
func TestNetworkCountryRejectsWireRegressions(t *testing.T) {
	t.Parallel()
	requireNetworkCountryFailures(t, networkCountryProtocolHarness, []networkCountryControl{
		{
			name: "start_tunnel drops the country",
			mutate: map[string]func(string) string{"Protocol.h": tests.ReplaceOnce(
				"  get(\"network_country_code\", v.network_country_code);\n", "")},
			want: "pipe: start_tunnel carries the network country",
		},
		{
			name: "a new country rebuilds the provider-only device",
			mutate: map[string]func(string) string{"Protocol.h": tests.ReplaceOnce(
				"  return provide::SameIdentity(IdentityOf(a), IdentityOf(b));\n}",
				"  return provide::SameIdentity(IdentityOf(a), IdentityOf(b)) &&\n"+
					"         a.network_country_code == b.network_country_code;\n}")},
			want: "pipe: a new country keeps the running provider-only device",
		},
	})
}

// The watch: a report for every read, a destructor that does not wait for the
// thread, one that waits for a read without a bound, a cancel that does not
// wait out a running report, a read reported after the cancel, and a first
// wait that returns at once.
func TestNetworkCountryRejectsWatchRegressions(t *testing.T) {
	t.Parallel()
	watch := func(old, new string) map[string]func(string) string {
		return map[string]func(string) string{"NetworkCountryWatch.h": tests.ReplaceOnce(old, new)}
	}
	requireNetworkCountryFailures(t, networkCountryHarness, []networkCountryControl{
		{
			name:   "every reading reported",
			mutate: watch("if (!reported || *reported != reading) {", "if (true) {"),
			want:   "burst: an unchanged reading is not reported again",
		},
		{
			name: "destruction does not wait for the thread",
			mutate: watch(
				"return channel_->wake.wait_for(lock, readJoinBudget_, [this] { return channel_->finished; });",
				"return channel_->finished && readJoinBudget_.count() >= 0;"),
			want:        "join: destruction returns only after the read already running has returned",
			onlyFailure: true,
		},
		{
			name: "destruction waits for a read without a bound",
			mutate: watch(
				"return channel_->wake.wait_for(lock, readJoinBudget_, [this] { return channel_->finished; });",
				"channel_->wake.wait(lock, [this] { return channel_->finished; });\n      return readJoinBudget_.count() >= 0;"),
			want: "hung read: destruction returns while a read past the budget is still running",
		},
		{
			name:   "a running report not waited out",
			mutate: watch("    channel_->wake.wait(lock, [this] { return !channel_->reporting; });\n", ""),
			want:   "report: destruction returns only after the report already running has returned",
		},
		{
			name: "a read after the cancel reported",
			mutate: watch(
				"        if (channel->cancelled) return;\n        channel->reporting = true;\n",
				"        channel->reporting = true;\n"),
			want: "cancel: a read that finishes after the cancel is not reported",
		},
		{
			name:   "the first report not waited for",
			mutate: watch("    return channel_->firstReported;\n", "    return true;\n"),
			want:   "blocked: a read that does not answer is not waited out",
		},
	})
}
