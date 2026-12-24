// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The app runs its sidecar in its own process (sidecar DESIGN.md 18.4; owner decision, 2026-12-24): it ships no ur, starts
// none, and takes back what an earlier build that did had written.

func appUrFile(t *testing.T, path string) string {
	t.Helper()
	data, err := os.ReadFile(filepath.Join(repositoryRoot(t), filepath.FromSlash(path)))
	if err != nil {
		t.Fatal(err)
	}
	return strings.ReplaceAll(string(data), "\r\n", "\n")
}

var appUrProgram = regexp.MustCompile(`(?i)\bur(-engine)?\.exe\b`)

// The installer harvests the build folder whole, so an earlier build's ur leaves that folder before it is packaged, nothing
// puts one there, and a finished package that holds one is refused.
func TestAppShipsNoUr(t *testing.T) {
	build := appUrFile(t, "app/build.ps1")
	provideRequireOrder(t, "app/build.ps1", build, `foreach ($name in @("ur.exe", "ur-engine.exe")) {
    $left = Join-Path $bin $name
    if (Test-Path $left) { Remove-Item $left -Force }`, `$wixArgs = @("build", "installer\Installer.wixproj"`)
	if count := len(appUrProgram.FindAllString(build, -1)); count != 2 {
		t.Errorf("app/build.ps1 names ur.exe or ur-engine.exe %d times, want the 2 it takes away", count)
	}
	verify := appUrFile(t, "app/tools/verify-msi-payload.ps1")
	provideRequire(t, "verify-msi-payload.ps1", verify, `[string[]]$RefuseNames = @(
    "ur.exe",
    "ur-engine.exe"
  )`, `foreach ($name in $RefuseNames) {
  if ($longNames -contains $name) {
    $failures += `)
	const check = `& (Join-Path $PSScriptRoot "tools\verify-msi-payload.ps1") -MsiPath $msi.FullName`
	provideRequireOrder(t, "app/build.ps1", build, `dotnet @wixArgs`, check)
	provideRequireOrder(t, "app/build.ps1", build, check, `$dest = Join-Path $OutDir`)
	installer := regexp.MustCompile(`(?s)<!--.*?-->`).ReplaceAllString(appUrFile(t, "app/installer/Package.wxs"), "")
	if appUrProgram.MatchString(installer) {
		t.Error("Package.wxs names ur.exe: the app ships none")
	}
}

// No source of the app names a ur program, and the one sign-in to Windows that starts anything starts the app.
func TestAppStartsNoUr(t *testing.T) {
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		code := stripComments(source)
		if appUrProgram.MatchString(code) || strings.Contains(code, "app-daemon") || strings.Contains(code, "--start-sidecar") {
			t.Errorf("%s starts ur: the sdk runs the sidecar in this process", name)
		}
	}
}

// An earlier build's Run value, which started its ur at the sign-in, goes at the app's first start after the update, with
// Task Manager's record of it, and at an uninstall for an app that never ran again. Nothing takes its place.
func TestAppRemovesTheOldStartOfUr(t *testing.T) {
	provideRequire(t, "Ids.h", stripComments(readCommonSource(t, "Ids.h")), `kSidecarRunValue[] = L"URnetwork sidecar";`)
	remove := definitionBody(t, "LaunchAtStartup.cpp", stripComments(readAppSource(t, "LaunchAtStartup.cpp")),
		"void RemoveSidecarStart() {")
	provideRequire(t, "RemoveSidecarStart", remove, "{ids::kStartupRunKey, ids::kStartupApprovedKey}",
		"::RegDeleteKeyValueW(HKEY_CURRENT_USER, key, ids::kSidecarRunValue)")
	if strings.Contains(remove, "RegSetKeyValueW") || strings.Contains(remove, "Apply(") {
		t.Error("RemoveSidecarStart registers something: only the Settings toggle may")
	}
	provideRequire(t, "AppController::Start", definitionBody(t, "AppController.cpp", appControllerSource(t),
		"void AppController::Start() {"), "RemoveSidecarStart();")

	installer := appUrFile(t, "app/installer/Package.wxs")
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
