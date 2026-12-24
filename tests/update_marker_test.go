// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The marker that refuses launches while the in-app updater's installer runs
// (Common/UpdateMarker.h) as a C++ spec, with negative controls that put each
// defect back into a copy of the header.

// Compile the update marker spec (app/tools/update-marker-tests.cpp) against
// Common/UpdateMarker.h. `mutate`, when set, rewrites a copy of the header for
// a negative control.
func updateMarkerTestProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("update marker tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	fixtureDir := t.TempDir()
	includeDir := filepath.Join(root, "app", "src", "Common")
	if mutate != nil {
		source, err := os.ReadFile(filepath.Join(includeDir, "UpdateMarker.h"))
		if err != nil {
			t.Fatal(err)
		}
		changed := mutate(string(source))
		if changed == string(source) {
			t.Fatal("negative control did not change the production UpdateMarker.h")
		}
		includeDir = fixtureDir
		if err := os.WriteFile(filepath.Join(includeDir, "UpdateMarker.h"), []byte(changed), 0600); err != nil {
			t.Fatal(err)
		}
	}
	program := filepath.Join(fixtureDir, "update-marker-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+includeDir, filepath.Join(root, "app", "tools", "update-marker-tests.cpp"),
		"-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build update marker tests: %v\n%s", err, output)
	}
	return program
}

// Execute the spec: a launch during an update is refused while the installer
// runs; a marker left by an update that is over, failed, crashed or never
// returned refuses nothing for long; and the marker reads back from its file
// as it was written.
func TestUpdateMarker(t *testing.T) {
	t.Parallel()
	if !strings.Contains(readCommonSource(t, "Common.vcxproj"), `<ClInclude Include="UpdateMarker.h" />`) {
		t.Error("Common.vcxproj does not list UpdateMarker.h")
	}
	program := updateMarkerTestProgram(t, nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("update marker: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// Run the spec against a rewritten copy of the header and require that it
// fails, naming want.
func requireUpdateMarkerFailure(t *testing.T, mutate func(string) string, want string) {
	t.Helper()
	program := updateMarkerTestProgram(t, mutate)
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), want) {
		t.Fatalf("negative control was not detected (want %q): %v\n%s", want, err, output)
	}
}

// The source with the one occurrence of old replaced; a control whose text no
// longer matches fails rather than passing vacuously.
func updateMarkerReplace(t *testing.T, source, old, replacement string) string {
	t.Helper()
	if strings.Count(source, old) != 1 {
		t.Fatalf("negative control expects exactly one %q in UpdateMarker.h", old)
	}
	return strings.Replace(source, old, replacement, 1)
}

// The defect: nothing refused a launch during an update. Put that back and
// the spec must fail.
func TestUpdateMarkerRejectsALaunchThatStartsDuringAnUpdate(t *testing.T) {
	t.Parallel()
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"  if (installer == InstallerState::Ended) return Verdict::Stale;\n  return Verdict::Updating;\n",
			"  if (installer == InstallerState::Ended) return Verdict::Stale;\n  return Verdict::None;\n")
	}, "updating: while the updater's installer runs, a launch is refused")
}

// A marker must never refuse launches for good: not once its installer has
// ended, not past its lifetime, not when it says it was written far in the
// future, and not when it does not parse. Remove any of those, and the spec
// must fail.
func TestUpdateMarkerRejectsAMarkerThatOutlivesItsUpdate(t *testing.T) {
	t.Parallel()
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"  if (installer == InstallerState::Ended) return Verdict::Stale;\n", "  (void)installer;\n")
	}, "stale: once the installer has ended")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"  if (age > kUpdateMarkerLifetime.count() || age < -kUpdateMarkerClockSkew.count()) {\n",
			"  if (age < -kUpdateMarkerClockSkew.count()) {\n")
	}, "stale: past its lifetime a marker no longer refuses")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"  if (age > kUpdateMarkerLifetime.count() || age < -kUpdateMarkerClockSkew.count()) {\n",
			"  if (age > kUpdateMarkerLifetime.count()) {\n")
	}, "stale: a marker far in the future cannot refuse launches for good")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"  if (!marker) return Verdict::Stale;\n", "  if (!marker) return Verdict::None;\n")
	}, "stale: a file that does not parse is stale")
}

// A process id is reused once its process ends, so the marker keeps the
// installer's creation time too. Accept a marker without one, and the spec
// must fail.
func TestUpdateMarkerRejectsAMarkerWithoutTheInstallersCreationTime(t *testing.T) {
	t.Parallel()
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"  if (marker.installerProcessId == 0 || marker.installerCreationTime == 0) return std::nullopt;\n",
			"  if (marker.installerProcessId == 0) return std::nullopt;\n")
	}, "file: '4321 0 1900000000' is not a marker")
}

// The app's note of the VPN for an update (UpdateMarker.h VpnNote, the lead's
// G10 and G10a) starts at the hand-off from the last push, else the service's
// answer, else nothing, and a VPN up at any moment from there counts: a
// teardown does not clear it. Read it once at the hand-off, let a teardown
// clear it, know it only from pushes, let the service's answer beat a push,
// or never leave it unknown, and the spec must fail.
func TestUpdateMarkerRejectsANoteThatForgetsTheVpn(t *testing.T) {
	t.Parallel()
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"    upSinceHandOff = upSinceHandOff || up;\n", "    (void)up;\n")
	}, "note: a VPN that comes up after the hand-off is connected")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"    upSinceHandOff = upSinceHandOff || up;\n", "    upSinceHandOff = up;\n")
	}, "note: a VPN up since the hand-off and then torn down is still connected")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"answered ? VpnSource::Answered : VpnSource::Unknown;", "VpnSource::Unknown;")
	}, "note: with nothing pushed, the service's answer that no VPN is up is not connected")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"const std::optional<bool> state = pushed ? pushed : answered;",
			"const std::optional<bool> state = pushed;")
	}, "note: with nothing pushed, the service's answer that a VPN is up is connected")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"const std::optional<bool> state = pushed ? pushed : answered;",
			"const std::optional<bool> state = answered ? answered : pushed;")
	}, "note: a pushed status wins over the service's answer")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"return source == VpnSource::Unknown ? VpnAtStart::Unknown : VpnAtStart::NotConnected;",
			"return VpnAtStart::NotConnected;")
	}, "note: with nothing pushed or answered, it is not known")
}

// The marker says whether a VPN was connected when the update began, and a
// marker an older build wrote, three numbers, is still one, and does not say.
// Write the VPN without its field, read every VPN as none, refuse an older
// build's marker, take any digit for the VPN, or take a marker with no time
// for one, and the spec must fail.
// And the record this launch took decides the report's line about the VPN
// (the lead's G8a): 1 keeps it, 0 leaves it out, an older build's record and
// another update's keep it, and no record leaves it out, since the record is
// taken once and a launch without one shows the report again. Say the line
// whatever the VPN (the defect), read an older build's record as no VPN, leave
// the line out when the VPN is not known, take another update's record for
// the report's, or say the line when this launch took no record (G8's road
// back to the defect at the second launch), and the spec must fail.
func TestUpdateMarkerRejectsAMarkerThatLosesTheVpn(t *testing.T) {
	t.Parallel()
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"  if (marker.vpn == VpnAtStart::Connected) text += \" 1\";\n", "")
	}, "vpn: an update that began with a VPN connected is written with 1")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"    marker.vpn = *at == '1' ? VpnAtStart::Connected : VpnAtStart::NotConnected;\n",
			"    marker.vpn = VpnAtStart::NotConnected;\n")
	}, "vpn: a connected VPN reads back")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"  if (!field(marker.writtenAt, true)) {\n",
			"  if (field(marker.writtenAt, true)) return std::nullopt;\n  {\n")
	}, "vpn: an older build's marker of three numbers is still a marker")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"(*at != '0' && *at != '1')", "(*at < '0' || *at > '9')")
	}, "vpn: '4321 133000000000000000 1900000000 2' is not a marker")
	requireUpdateMarkerFailure(t, func(source string) string {
		source = updateMarkerReplace(t, source, "  const char* const written = at;\n", "")
		return updateMarkerReplace(t, source,
			"    if (at == written || at == end || *at != ' ') return std::nullopt;\n",
			"    if (at == end || *at != ' ') return std::nullopt;\n")
	}, "vpn: '4321 133000000000000000  1' is not a marker")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"  return vpn.has_value() && *vpn != VpnAtStart::NotConnected;\n", "  (void)vpn;\n  return true;\n")
	}, "report: a record of its update that says no VPN was connected leaves the line out")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"  if (!field(marker.writtenAt, true)) {\n",
			"  marker.vpn = VpnAtStart::NotConnected;\n  if (!field(marker.writtenAt, true)) {\n")
	}, "report: an older build's record, read from its file, keeps the line")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"  return vpn.has_value() && *vpn != VpnAtStart::NotConnected;\n",
			"  return vpn == VpnAtStart::Connected;\n")
	}, "report: a record that does not say keeps the line")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"  if (!finished || *finished < record->writtenAt) return VpnAtStart::Unknown;\n",
			"  (void)finished;\n")
	}, "report: a report that finished before the record was written is another update's")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"  if (!record) return std::nullopt;\n", "  if (!record) return VpnAtStart::Unknown;\n")
	}, "report: no record taken by this launch leaves the line out")
	requireUpdateMarkerFailure(t, func(source string) string {
		return updateMarkerReplace(t, source,
			"  return vpn.has_value() && *vpn != VpnAtStart::NotConnected;\n",
			"  return !vpn.has_value() || *vpn != VpnAtStart::NotConnected;\n")
	}, "report: no record taken by this launch leaves the line out")
}
