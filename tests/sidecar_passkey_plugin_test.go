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

// Passkeys in Windows: what the app works out for itself
// (App/Sidecar/Areas/Burner/PasskeyPluginRules.h) as a C++ spec, and what only Windows can run:
// a request is Windows' own before anything of it is read, and the package names the class that
// the app serves.

func TestSidecarPasskeyPluginRules(t *testing.T) {
	root := RepositoryRoot(t)
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the passkey plugin spec requires a C++20 compiler: ", err)
	}
	program := filepath.Join(t.TempDir(), "sidecar-passkey-plugin-tests")
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "sidecar-passkey-plugin-tests.cpp"), "-o", program}
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build sidecar-passkey-plugin-tests.cpp: %v\n%s", err, output)
	}
	output, err := exec.Command(program).CombinedOutput()
	if err != nil {
		t.Fatalf("sidecar passkey plugin: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

func TestSidecarPasskeyPluginAsksOnlyForWindows(t *testing.T) {
	plugin := StripComments(ReadAppSource(t, sidecarBurnerDir+"PasskeyPlugin.cpp"))
	ask := DefinitionBody(t, "PasskeyPlugin.cpp", plugin, "HRESULT Ask(")
	ProvideRequireOrder(t, "Ask", ask, "if (!IsWindows(*dll, *request)) {", "return Result(kNotWindows);")
	ProvideRequireOrder(t, "Ask", ask, "return Result(kNotWindows);", "return answer(*dll, *request, question, *response);")
	for _, decode := range []string{"dll.DecodeMakeCredentialRequest(", "dll.DecodeGetAssertionRequest("} {
		if strings.Count(plugin, decode) != 1 || strings.Contains(ask, decode) {
			t.Errorf("a request is read in another place than its answer: %s", decode)
		}
	}
	for _, call := range []string{"return Ask(*state_, request, response, Make);", "return Ask(*state_, request, response, Use);"} {
		if strings.Count(plugin, call) != 1 {
			t.Errorf("a call of Windows' goes past the check: no %s", call)
		}
	}
	verify := DefinitionBody(t, "PasskeyPlugin.cpp", plugin, "bool IsWindows(")
	ProvideRequireOrder(t, "IsWindows", verify, "dll.GetOperationSigningPublicKey(ids::kPasskeyPluginClsid, &size, &key)", "urnet::sidecarWindowsPasskeyVerified(")
	// from Windows' own folder, or a file beside the program would answer for Windows
	if !strings.Contains(plugin, `::LoadLibraryExW(L"webauthn.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)`) {
		t.Error("webauthn.dll is looked for in other folders")
	}
	// Windows knows the app as a passkey manager only once the person pressed it
	turn := DefinitionBody(t, "PasskeyPlugin.cpp", plugin, "bool Turn()")
	if strings.Count(plugin, "dll_->AddAuthenticator(") != 1 || !strings.Contains(turn, "if (turnOn) refused_ = standing == Standing::Off && !known_ && !Add();") {
		t.Error("the app is added to Windows' passkey managers without a press")
	}
	for _, line := range strings.Split(plugin, "\n") {
		if strings.Contains(line, "Log") && regexp.MustCompile(`site|account\(|rpId|user|credentialId|accounts\[`).MatchString(strings.ReplaceAll(line, "for the account", "")) {
			t.Errorf("a log line may name a site or an account: %s", strings.TrimSpace(line))
		}
	}
}

func TestIdentityPackageNamesThePlugin(t *testing.T) {
	root := RepositoryRoot(t)
	read := func(path ...string) string {
		t.Helper()
		text, err := os.ReadFile(filepath.Join(append([]string{root, "app"}, path...)...))
		if err != nil {
			t.Fatal(err)
		}
		return string(text)
	}
	ids := read("src", "Common", "Ids.h")
	class := regexp.MustCompile(`(?s)\{([0-9A-F-]{36})\}\s*inline constexpr GUID kPasskeyPluginClsid = \{\s*0x([0-9a-f]{8}), 0x([0-9a-f]{4}), 0x([0-9a-f]{4}), \{([^}]*)\}\}`).FindStringSubmatch(ids)
	if class == nil {
		t.Fatal("Ids.h has no kPasskeyPluginClsid")
	}
	hex := class[2] + class[3] + class[4] + regexp.MustCompile(`0x|[, ]`).ReplaceAllString(class[5], "")
	if strings.ToLower(strings.ReplaceAll(class[1], "-", "")) != hex {
		t.Errorf("Ids.h names the class %s and has %s", class[1], hex)
	}
	manifest := read("installer", "identity", "AppxManifest.xml")
	if !strings.Contains(manifest, `<com:Class Id="`+strings.ToLower(class[1])+`"`) {
		t.Error("the package's manifest names another class")
	}
	// Windows starts the app for a question: no window comes with it
	if !strings.Contains(manifest, `<com:ExeServer Executable="URnetwork.exe" Arguments="--autostart"`) {
		t.Error("the package starts the app with a window")
	}
	for _, name := range []string{"@PUBLISHER@", "@VERSION@"} {
		if strings.Count(manifest, name) != 1 {
			t.Errorf("the manifest has %s %d times", name, strings.Count(manifest, name))
		}
	}
	// the program's own manifest names the same package, or Windows gives it no identity
	fragment := read("installer", "identity", "identity.manifest")
	for _, attribute := range []string{"packageName", "applicationId"} {
		value := regexp.MustCompile(attribute + `="([^"]+)"`).FindStringSubmatch(fragment)
		if value == nil || !strings.Contains(manifest, `Name="`+value[1]+`"`) && !strings.Contains(manifest, `<Application Id="`+value[1]+`"`) {
			t.Errorf("the program's manifest and the package's differ in %s", attribute)
		}
	}
	if !strings.Contains(fragment, `publisher="@PUBLISHER@"`) {
		t.Error("the program's manifest has a publisher of its own")
	}
}
