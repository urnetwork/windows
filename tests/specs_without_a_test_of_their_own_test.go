// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"testing"
)

// Three specs of app/tools that were only ever compiled by hand, by the command
// in their head: the provider globe with its places, the address families of a
// place, and what the licenses page shows. They run here as the others do.

// Compile `spec` with these files of the app and run it in app/tools, where
// its head says that it runs.
func requireToolSpecPasses(t *testing.T, spec string, sources ...string) {
	t.Helper()
	app := filepath.Join(RepositoryRoot(t), "app")
	extra := []string{"-I" + filepath.Join(app, "src", "Service"), "-isystem", filepath.Join(app, "third_party", "vendor-include")}
	for _, source := range sources {
		extra = append(extra, filepath.Join(app, "src", "App", source))
	}
	run := exec.Command(apiSpecProgram(t, spec, "", nil, extra...))
	run.Dir = filepath.Join(app, "tools")
	output, err := run.CombinedOutput()
	if err != nil {
		t.Fatalf("%s: %v\n%s", spec, err, output)
	}
	t.Logf("%s", output)
}

func TestProviderGlobeSpec(t *testing.T) {
	requireToolSpecPasses(t, "globe-tests.cpp", "GlobeGeometry.cpp", "WorldTopology.cpp", "ProviderLocations.cpp")
}

func TestPlaceAddressFamiliesSpec(t *testing.T) {
	requireToolSpecPasses(t, "ip-family-tests.cpp", "IpFamilyStatus.cpp", "ProviderLocations.cpp")
}

func TestLicensesPageSpec(t *testing.T) {
	requireToolSpecPasses(t, "license-tests.cpp")
}
