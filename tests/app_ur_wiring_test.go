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
	data, err := os.ReadFile(filepath.Join(RepositoryRoot(t), filepath.FromSlash(path)))
	if err != nil {
		t.Fatal(err)
	}
	return strings.ReplaceAll(string(data), "\r\n", "\n")
}

var appUrProgram = regexp.MustCompile(`(?i)\bur(-engine)?\.exe\b`)

// The installer harvests the build folder whole, so an earlier build's ur leaves that folder before it is packaged, and a
// finished package that holds a program it isn't known for is refused. The one that comes with the app's own is the engine of a
// local model, the platform's own from -UrEngine or -UrEngineArm64 (sidecar DESIGN-COMPUTE.md 6.5).
func TestAppShipsNoUr(t *testing.T) {
	build := appUrFile(t, "app/build.ps1")
	const (
		leaves = `foreach ($name in @("ur.exe", "ur-engine.exe", "litert-lm.dll", "webgpu_dawn.dll", "dxcompiler.dll")) {
    $left = Join-Path $bin $name
    if (Test-Path $left) { Remove-Item $left -Force }`
		engine = `$engine = if ($platform -eq "ARM64") { $UrEngineArm64 } else { $UrEngine }
  $hasEngine = [bool]$engine
  $engineLibraries = @()
  if ($hasEngine) {
    Copy-Item $engine (Join-Path $bin "ur-engine.exe") -Force`
		// after the step that signs all of $bin: another signature would take a library off the pin that ur-engine.exe holds
		libraries = `Copy-Item $library.FullName $bin -Force`
		sign      = `Get-ChildItem $bin -Include *.exe, *.dll, *.sys -Recurse`
		wix       = `$wixArgs = @("build", "installer\Installer.wixproj"`
		check     = `& (Join-Path $PSScriptRoot "tools\verify-msi-payload.ps1") -MsiPath $msi.FullName -Engine:$hasEngine -EngineLibraries @($engineLibraries | ForEach-Object { $_.Name }) -GoApps:([bool]$GoApps)`
	)
	for _, order := range [][2]string{{leaves, engine}, {engine, sign}, {sign, libraries}, {libraries, wix}, {`dotnet @wixArgs`, check}, {check, `$dest = Join-Path $OutDir`}} {
		ProvideRequireOrder(t, "app/build.ps1", build, order[0], order[1])
	}
	if count := strings.Count(build, `Join-Path $bin "ur`); count != 1 {
		t.Errorf("app/build.ps1 puts %d ur programs beside the app, want the engine alone", count)
	}
	verify := appUrFile(t, "app/tools/verify-msi-payload.ps1")
	ProvideRequire(t, "verify-msi-payload.ps1", verify, `[string[]]$Programs = @(
    "URnetwork.exe",
    "urnetworkd.exe",
    "URnetworkUpdate.exe",
    "RestartAgent.exe"
  )`, `if ($Engine) {
  $Programs += "ur-engine.exe"
  $RequireNames += "ur-engine.exe"
  if ($EngineLibraries.Count -eq 0) { throw "ur-engine.exe comes with its library: name it in -EngineLibraries" }
  $RequireNames += $EngineLibraries
}`, `foreach ($name in ($longNames | Where-Object { $_ -like "*.exe" -and $Programs -notcontains $_ })) {
  $failures += `)
	installer := regexp.MustCompile(`(?s)<!--.*?-->`).ReplaceAllString(appUrFile(t, "app/installer/Package.wxs"), "")
	if appUrProgram.MatchString(installer) {
		t.Error("Package.wxs names a ur program: the harvest alone takes the engine")
	}
}

// The compiler of Go apps comes with the app as data, which the app runs itself: the files are named one by one, so the native
// compiler that lies beside them stays out.
func TestAppShipsGoAppsAsData(t *testing.T) {
	build := appUrFile(t, "app/build.ps1")
	const (
		leaves = `if (Test-Path $goAppsInBin) { Remove-Item $goAppsInBin -Recurse -Force }`
		copies = `foreach ($name in @("manifest.json", "go-tool.wasm", "LICENSE", "lib")) {
      Copy-Item (Join-Path $GoApps $name) $goAppsInBin -Recurse`
	)
	ProvideRequireOrder(t, "app/build.ps1", build, leaves, copies)
	ProvideRequireOrder(t, "app/build.ps1", build, copies, `$wixArgs = @("build", "installer\Installer.wixproj"`)
	ProvideRequire(t, "verify-msi-payload.ps1", appUrFile(t, "app/tools/verify-msi-payload.ps1"),
		`if ($GoApps) { $RequireNames += @("manifest.json", "go-tool.wasm", "LICENSE", "runtime.a") }`)
}

// No source of the app names a ur program, and the one sign-in to Windows that starts anything starts the app.
func TestAppStartsNoUr(t *testing.T) {
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		code := StripComments(source)
		if appUrProgram.MatchString(code) || strings.Contains(code, "app-daemon") || strings.Contains(code, "--start-sidecar") {
			t.Errorf("%s starts ur: the sdk runs the sidecar in this process", name)
		}
	}
}

// An earlier build's Run value, which started its ur at the sign-in, goes at the app's first start after the update, with
// Task Manager's record of it, and at an uninstall for an app that never ran again. Nothing takes its place.
func TestAppRemovesTheOldStartOfUr(t *testing.T) {
	ProvideRequire(t, "Ids.h", StripComments(readCommonSource(t, "Ids.h")), `kSidecarRunValue[] = L"URnetwork sidecar";`)
	remove := DefinitionBody(t, "LaunchAtStartup.cpp", StripComments(ReadAppSource(t, "LaunchAtStartup.cpp")),
		"void RemoveSidecarStart() {")
	ProvideRequire(t, "RemoveSidecarStart", remove, "{ids::kStartupRunKey, ids::kStartupApprovedKey}",
		"::RegDeleteKeyValueW(HKEY_CURRENT_USER, key, ids::kSidecarRunValue)")
	if strings.Contains(remove, "RegSetKeyValueW") || strings.Contains(remove, "Apply(") {
		t.Error("RemoveSidecarStart registers something: only the Settings toggle may")
	}
	ProvideRequire(t, "AppController::Start", DefinitionBody(t, "AppController.cpp", appControllerSource(t),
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
