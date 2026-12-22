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
