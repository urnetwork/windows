// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// The app's own ur (sidecar DESIGN.md 18.4): a plain file beside URnetwork.exe, put there before the installer
// harvests and the signing step signs, for each architecture its own, and never a service, task or Run value.
func TestAppCarriesItsOwnUr(t *testing.T) {
	root := repositoryRoot(t)
	read := func(path string) string {
		t.Helper()
		data, err := os.ReadFile(filepath.Join(root, filepath.FromSlash(path)))
		if err != nil {
			t.Fatal(err)
		}
		return strings.ReplaceAll(string(data), "\r\n", "\n")
	}
	build := read("app/build.ps1")
	at := -1
	for _, step := range []string{
		`foreach ($name in @("ur.exe", "ur-engine.exe")) {
    Remove-Item (Join-Path $bin $name) -Force`,
		`$urNames = if ($platform -eq "ARM64") { @("ur.exe") } else { @("ur.exe", "ur-engine.exe") }`,
		`if (-not (Test-Path $file)) { throw "no $name for $platform at $file" }`,
		`Copy-Item $file $bin -Force`,
		`Get-ChildItem $bin -Include *.exe, *.dll, *.sys -Recurse | ForEach-Object {`,
		`$wixArgs = @("build", "installer\Installer.wixproj"`,
	} {
		index := strings.Index(build, step)
		if index <= at {
			t.Fatalf("app/build.ps1 lacks %q, or has it out of order", step)
		}
		at = index
	}
	var code strings.Builder
	for i, part := range strings.Split(read("app/installer/Package.wxs"), "<!--") {
		if i != 0 {
			_, part, _ = strings.Cut(part, "-->")
		}
		code.WriteString(part)
	}
	if strings.Contains(code.String(), "ur.exe") || strings.Contains(code.String(), "ur-engine") {
		t.Error("Package.wxs names ur.exe: the harvest takes it, and nothing of the package's may start it")
	}
	if verify := read("app/tools/verify-msi-payload.ps1"); !strings.Contains(verify, `if ($RequireUr) { $RequireNames += "ur.exe" }`) {
		t.Error("verify-msi-payload.ps1 cannot ask for ur.exe")
	}
}

// "Keep running in the background" (sidecar DESIGN.md 18.4, owner decision 1098): at a sign-in URnetwork.exe starts ur
// before anything of the app does, with no window, and ends. ur.exe writes the Run value; the uninstall deletes it by the
// name both use, and an upgrade keeps it.
func TestSidecarStartsAtASignInWithoutTheApp(t *testing.T) {
	main := stripComments(readAppSource(t, "main.cpp"))
	_, entry, ok := strings.Cut(main, "int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {")
	if !ok || !strings.HasPrefix(strings.TrimSpace(entry), "if (urnw::LaunchedToStartSidecar()) return urnw::StartSidecar();") {
		t.Error("wWinMain does not begin with the sidecar's start")
	}
	if !strings.Contains(stripComments(readAppSource(t, "SidecarStart.h")), `kStartSidecarArgument = L"--start-sidecar";`) {
		t.Error("SidecarStart.h: ur.exe writes the Run value with --start-sidecar")
	}
	start := stripComments(readAppSource(t, "SidecarStart.cpp"))
	for _, part := range []string{
		"instance::HasArgument(::GetCommandLineW(), kStartSidecarArgument)", "if (UpdateInProgress()) return 0;",
		`folder + L"ur.exe"`, `app-daemon background"`, "CREATE_NO_WINDOW",
	} {
		if !strings.Contains(start, part) {
			t.Errorf("SidecarStart.cpp lacks %q", part)
		}
	}
	if !strings.Contains(stripComments(readCommonSource(t, "Ids.h")), `kSidecarRunValue[] = L"URnetwork sidecar";`) {
		t.Error("Ids.h: ur.exe writes the Run value as \"URnetwork sidecar\"")
	}
	data, err := os.ReadFile(filepath.Join(repositoryRoot(t), "app", "installer", "Package.wxs"))
	if err != nil {
		t.Fatal(err)
	}
	installer := strings.ReplaceAll(string(data), "\r\n", "\n")
	for name, key := range map[string]string{
		"RemoveSidecarRunValue":      `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`,
		"RemoveSidecarApprovedValue": `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run`,
	} {
		if !strings.Contains(installer, `reg.exe&quot; delete &quot;`+key+`&quot; /v &quot;URnetwork sidecar&quot; /f"`) {
			t.Errorf("Package.wxs does not delete the value under %s", key)
		}
		_, sequenced, ok := strings.Cut(installer, `<Custom Action="`+name+`"`)
		if !ok || !strings.HasPrefix(sequenced[strings.Index(sequenced, "Condition="):], `Condition="REMOVE~=&quot;ALL&quot; AND NOT UPGRADINGPRODUCTCODE" />`) {
			t.Errorf("%s does not run at an uninstall alone", name)
		}
	}
}
