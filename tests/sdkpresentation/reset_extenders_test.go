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

// "Reset extenders" on Windows (connect EXTENDER.md E7): the Account page's
// extenders pane resets the app's own network space and hands the reset's id
// to the service (reset_extenders), which resets the space its session's
// device and its provider-only device run in; a service busy with a tunnel
// operation is sent the same reset once more when that operation ends. The
// pure parts run in app/tools/reset-extenders-tests.cpp against the production
// sources; the pane, SdkHost, ServiceClient and the service need Windows (and
// the app WinRT), so what they must keep doing is read off their sources, with
// comments stripped so prose cannot satisfy a contract.

// The sources the harness compiles, by their directory under app/src. They are
// copied into a fixture tree, so `mutate`, keyed by file name, can rewrite one
// for a negative control.
var resetExtendersSourceDirs = map[string]string{
	"Protocol.h":               "Common",
	"ProvideLifecycle.h":       "Common",
	"ExtenderReset.h":          "Common",
	"ExtenderPresentation.h":   "App",
	"ExtenderPresentation.cpp": "App",
	"ExtenderRingGeometry.h":   "App",
}

// Builds the harness against a fixture copy of the sources, `mutate` applied,
// and returns the program's path. `extra` adds compiler flags.
func resetExtendersTestProgram(t *testing.T, mutate map[string]func(string) string,
	extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("reset extenders tests require a C++20 compiler: ", err)
	}
	root := tests.RepositoryRoot(t)
	fixture := t.TempDir()
	for name, dir := range resetExtendersSourceDirs {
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
	program := filepath.Join(fixture, "reset-extenders-tests")
	args := []string{"-std=c++20", "-pthread", "-Wall", "-Wextra", "-Werror",
		"-I" + filepath.Join(fixture, "Common"), "-I" + filepath.Join(fixture, "App")}
	args = append(args, provideJsonFlags(t)...)
	args = append(args, extra...)
	args = append(args, filepath.Join(root, "app", "tools", "reset-extenders-tests.cpp"),
		filepath.Join(fixture, "App", "ExtenderPresentation.cpp"), "-o", program)
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build reset-extenders-tests.cpp: %v\n%s", err, output)
	}
	return program
}

// Execute the spec: the verb, its strict request, the reply and an older
// service's silence, the key from the app's space to the service's lookup, the
// re-send a busy service is owed, the form a reset leaves and when the pane's
// button is live.
func TestResetExtenders(t *testing.T) {
	t.Parallel()
	program := resetExtendersTestProgram(t, nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("reset extenders: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The same spec on the generated header's own urnet::NetworkSpaceKey and
// urnet::ExtenderSettings, with the reset id read through its space values;
// and the header declares every call SdkHost and the service make for the
// reset. The header is git-ignored (fetch-deps unpacks it into
// app/third_party/urnetwork-sdk/<arch>; URNETWORK_SDK_INCLUDE names another
// directory), so a host without one skips this, and so does a copy from
// before the reset.
func TestResetExtendersAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := sdkHeaderDirWith(t, root, "applyExtenderReset(")
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the extender reset (set URNETWORK_SDK_INCLUDE)")
	}
	data, err := os.ReadFile(filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	if err != nil {
		t.Fatal(err)
	}
	header := string(data)
	for _, want := range []string{
		"std::string resetExtenders() const;",
		"bool applyExtenderReset(const std::string& reset_id) const;",
		"std::optional<NetworkSpaceKey> getKey() const;",
		"NetworkSpace getNetworkSpace(const std::optional<NetworkSpaceKey>& key) const;",
		"std::optional<ExtenderSettings> getSettings() const;",
		"std::optional<std::string> extender_reset_id;",
	} {
		if !strings.Contains(header, want) {
			t.Errorf("urnetwork_sdk.hpp: missing %s", want)
		}
	}
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	program := resetExtendersTestProgram(t, nil, "-DURNW_RESET_EXTENDERS_TESTS_SDK", "-isystem", sdkDir)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("reset extenders against the sdk header: %v\n%s", err, output)
	} else {
		t.Logf("against %s\n%s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"), output)
	}
}

// One negative control: a rewrite of the production sources, and the failure
// line the harness must print for it.
type resetExtendersControl struct {
	name   string
	mutate map[string]func(string) string
	want   string
}

// Runs the harness against each control's rewritten sources and reports, by
// name, every control it does not fail on with the wanted line.
func requireResetExtendersFailures(t *testing.T, controls []resetExtendersControl) {
	t.Helper()
	for _, control := range controls {
		program := resetExtendersTestProgram(t, control.mutate)
		output, err := exec.Command(program).CombinedOutput()
		if err == nil || !strings.Contains(string(output), control.want) {
			t.Errorf("negative control %q was not detected (want %q): %v\n%s",
				control.name, control.want, err, output)
		}
	}
}

// A lenient request resets a space it does not name, a reply that loses
// `reset` hides what the service did, and a key or request rule that sends
// what the service must refuse, or names another space, resets the wrong one.
func TestResetExtendersRejectsAWrongWire(t *testing.T) {
	t.Parallel()
	requireResetExtendersFailures(t, []resetExtendersControl{
		{
			name: "an empty field accepted",
			mutate: map[string]func(string) string{"Protocol.h": tests.ReplaceOnce(
				"if (it == j.end() || !it->is_string() || it->get_ref<const std::string&>().empty()) {",
				"if (it == j.end() || !it->is_string()) {")},
			want: "wire: a request with host_name empty is refused",
		},
		{
			name: "a request without its env",
			mutate: map[string]func(string) string{"Protocol.h": tests.ReplaceOnce(
				"       {\"env_name\", v.env_name},\n", "")},
			want: "wire: the request round-trips its key and its reset id",
		},
		{
			name: "the reply's reset not read",
			mutate: map[string]func(string) string{"Protocol.h": tests.ReplaceOnce(
				"  get(\"reset\", v.reset);\n", "")},
			want: "reply: reset round-trips",
		},
		{
			name: "the reply's reset not written",
			mutate: map[string]func(string) string{"Protocol.h": tests.ReplaceOnce(
				"  if (v.reset) j[\"reset\"] = true;\n", "")},
			want: "reply: reset round-trips",
		},
		{
			name: "the reply's busy not read",
			mutate: map[string]func(string) string{"Protocol.h": tests.ReplaceOnce(
				"  get(\"reset_busy\", v.reset_busy);\n", "")},
			want: "reply: reset_busy round-trips",
		},
		{
			name: "a request sent without a reset id",
			mutate: map[string]func(string) string{"Protocol.h": tests.ReplaceOnce(
				"      request.extender_reset_id.empty()) {", "      false) {")},
			want: "keys: no reset id sends nothing",
		},
		{
			name: "the env looked up as the host",
			mutate: map[string]func(string) string{"Protocol.h": tests.ReplaceOnce(
				"  key.env_name = request.env_name;", "  key.env_name = request.host_name;")},
			want: "keys: the host and the env each go to their own field",
		},
	})
}

// A re-send taken during a transition goes while the operation still holds
// the service's lock, one that stays owed goes again at every status, one that
// a newer answered press does not clear resets with an older id, and a
// teardown counted as an end goes before the teardown has ended.
func TestResetExtendersRejectsAWrongResend(t *testing.T) {
	t.Parallel()
	requireResetExtendersFailures(t, []resetExtendersControl{
		{
			name: "due during a transition",
			mutate: map[string]func(string) string{"ExtenderReset.h": tests.ReplaceOnce(
				"    if (!EndsOperation(pushed)) return std::nullopt;\n", "    (void)pushed;\n")},
			want: "owed: a transition's status does not end the operation",
		},
		{
			name: "due more than once",
			mutate: map[string]func(string) string{"ExtenderReset.h": tests.ReplaceOnce(
				"return std::exchange(owed_, std::nullopt);", "return owed_;")},
			want: "owed: due once",
		},
		{
			name: "an answered press leaves the older one owed",
			mutate: map[string]func(string) string{"ExtenderReset.h": tests.ReplaceOnce(
				"    } else {\n      owed_.reset();\n    }\n", "    }\n")},
			want: "owed: a newer press that was answered owes nothing",
		},
		{
			name: "stopping counted as an end",
			mutate: map[string]func(string) string{"ExtenderReset.h": tests.ReplaceOnce(
				"return state != proto::TunnelState::Starting && state != proto::TunnelState::Stopping;",
				"return state != proto::TunnelState::Starting;")},
			want: "owed: stopping does not end the operation",
		},
	})
}

// A button live during a save lets a reset cross it, one live while signed out
// resets an account's pane nobody is in, and a settings reading that drops the
// hosts or a default flag reloads a form the reset did not leave.
func TestResetExtendersRejectsAWrongPane(t *testing.T) {
	t.Parallel()
	requireResetExtendersFailures(t, []resetExtendersControl{
		{
			name: "live during a save",
			mutate: map[string]func(string) string{"ExtenderPresentation.cpp": tests.ReplaceOnce(
				"return signedIn && !writing;", "(void)writing;\n  return signedIn;")},
			want: "button: off while a save or a reset of the pane runs",
		},
		{
			name: "live while signed out",
			mutate: map[string]func(string) string{"ExtenderPresentation.cpp": tests.ReplaceOnce(
				"return signedIn && !writing;", "(void)signedIn;\n  return !writing;")},
			want: "button: off while signed out",
		},
		{
			name: "the hosts not read",
			mutate: map[string]func(string) string{"ExtenderPresentation.h": tests.ReplaceOnce(
				"  if (settings.Hosts) view.hosts = *settings.Hosts;\n", "")},
			want: "settings: the manual hosts are read, in order",
		},
		{
			name: "the dns name's default flag not read",
			mutate: map[string]func(string) string{"ExtenderPresentation.h": tests.ReplaceOnce(
				"  view.dnsNameDefault = settings.DnsNameDefault;\n", "")},
			want: "reset form: the three boxes are empty, which is the default",
		},
	})
}
