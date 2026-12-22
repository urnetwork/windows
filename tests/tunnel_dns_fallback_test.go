// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The netsh fallback for the tunnel's resolvers (Service/TunnelDnsFallback.h) as a
// C++ spec, with negative controls that rewrite a copy of the header, and the
// service's half of it read from the source.

// Compile the spec (app/tools/tunnel-dns-fallback-tests.cpp) against the header,
// rewritten by `mutate` when it is set, and run it.
func runTunnelDnsFallback(t *testing.T, mutate func(string) string) (string, error) {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("tunnel dns fallback tests require a C++20 compiler: ", err)
	}
	header := ReadServiceSource(t, "TunnelDnsFallback.h")
	if mutate != nil {
		mutated := mutate(header)
		if mutated == header {
			t.Fatal("negative control did not change TunnelDnsFallback.h")
		}
		header = mutated
	}
	directory := t.TempDir()
	if err := os.WriteFile(filepath.Join(directory, "TunnelDnsFallback.h"), []byte(header), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(directory, "tunnel-dns-fallback-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I"+directory,
		filepath.Join(RepositoryRoot(t), "app", "tools", "tunnel-dns-fallback-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build tunnel dns fallback tests: %v\n%s", err, output)
	}
	output, err := exec.Command(program).CombinedOutput()
	return string(output), err
}

func TestTunnelDnsFallback(t *testing.T) {
	t.Parallel()
	if !strings.Contains(ReadServiceSource(t, "Service.vcxproj"), `<ClInclude Include="TunnelDnsFallback.h" />`) {
		t.Error("Service.vcxproj does not list TunnelDnsFallback.h")
	}
	if output, err := runTunnelDnsFallback(t, nil); err != nil {
		t.Fatalf("tunnel dns fallback: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// Each defect of the fallback's first version, put back, fails the spec.
func TestTunnelDnsFallbackSpecCatchesEachDefect(t *testing.T) {
	t.Parallel()
	controls := []struct {
		name, from, to, caught string
	}{
		{"a bare netsh.exe when the system directory is unknown",
			"if (systemDirectory.empty()) return {};", `if (systemDirectory.empty()) return L"netsh.exe";`,
			"no path starts no program"},
		{"a hung netsh left running",
			"if (!exited) process.Kill();", "",
			"the hung run is killed, then closed"},
		{"a budget for each run",
			"const std::chrono::milliseconds left = deadline - process.Now();",
			"const std::chrono::milliseconds left = deadline - deadline + kSetBudget;",
			"the third ends at the budget"},
	}
	for _, control := range controls {
		output, err := runTunnelDnsFallback(t, func(header string) string {
			return strings.Replace(header, control.from, control.to, 1)
		})
		if err == nil || !strings.Contains(output, "FAIL "+control.caught) {
			t.Errorf("%s: the spec did not report %q (err %v)\n%s", control.name, control.caught, err, output)
		}
	}
}

// The service starts netsh only through the header, by the system directory's path,
// and both the write and the clear fall back to it.
func TestTunnelDnsFallsBackToNetsh(t *testing.T) {
	source := StripComments(ReadServiceSource(t, "NetworkConfig.cpp"))
	if count := strings.Count(source, "CreateProcessW("); count != 1 {
		t.Errorf("NetworkConfig.cpp starts processes in %d places; want 1 (NetshProcess::Start)", count)
	}
	if strings.Contains(source, "StringFromGUID2") {
		t.Error("NetworkConfig.cpp pulls COM into the service (StringFromGUID2)")
	}
	path := DefinitionBody(t, "NetworkConfig.cpp", source, "std::wstring NetshPath()")
	ProvideRequire(t, "NetshPath", path,
		"::GetSystemDirectoryW(directory, MAX_PATH);",
		"if (length == 0 || length >= MAX_PATH) return {};",
		"return dnsfallback::NetshPath(directory);")
	set := DefinitionBody(t, "NetworkConfig.cpp", source,
		"bool SetTunDns(NET_LUID tun, bool ipv6, const std::vector<std::string>& servers,")
	ProvideRequire(t, "SetTunDns", set, "if (!SetTunDnsViaNetsh(tun, ipv6, servers)) {")
	clear := DefinitionBody(t, "NetworkConfig.cpp", source, "void NetworkConfig::ClearTunnelDns(NET_LUID tunLuid)")
	ProvideRequire(t, "ClearTunnelDns", clear,
		"clearDeadline = netsh.Now() + dnsfallback::kClearBudget;",
		"if (dnsfallback::ClearServers(netsh, NetshPath(), ipv6, InterfaceAlias(tunLuid), clearDeadline)) {")
}
