// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The split-tunnel driver's lifecycle as a C spec (app/driver/tests/
// lifecycle-tests.c): Driver.c compiled on this host against a model of the
// kernel and WFP interfaces it uses, each call checked against the contract
// Microsoft documents for it, driven through the service's connect and
// disconnect, failed loads and allocations, malformed and racing IOCTLs. The
// Windows half, the same paths under Driver Verifier, is driver/HVCI.md.

// Builds the spec against Driver.c, or against a copy rewritten by mutate for
// a negative control. forceIntegrity says whether the image is linked with
// /INTEGRITYCHECK, without which PsSetCreateProcessNotifyRoutineEx refuses the
// driver.
func driverLifecycleProgram(t *testing.T, mutate func(string) string, forceIntegrity bool, extraFlags ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("cc")
	if err != nil {
		t.Fatal("driver lifecycle tests require a C compiler: ", err)
	}
	driverDir := filepath.Join(repositoryRoot(t), "app", "driver")
	testsDir := filepath.Join(driverDir, "tests")
	source := filepath.Join(testsDir, "lifecycle-tests.c")
	if mutate != nil {
		// lifecycle-tests.c includes "../Driver.c", which includes "Ioctl.h":
		// lay the copy out the same way.
		original, err := os.ReadFile(filepath.Join(driverDir, "Driver.c"))
		if err != nil {
			t.Fatal(err)
		}
		changed := mutate(string(original))
		if changed == string(original) {
			t.Fatal("negative control did not change Driver.c")
		}
		copyDriver := filepath.Join(t.TempDir(), "driver")
		if err := os.MkdirAll(filepath.Join(copyDriver, "tests"), 0700); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(filepath.Join(copyDriver, "Driver.c"), []byte(changed), 0600); err != nil {
			t.Fatal(err)
		}
		for _, name := range []string{"Ioctl.h", filepath.Join("tests", "lifecycle-tests.c")} {
			data, err := os.ReadFile(filepath.Join(driverDir, name))
			if err != nil {
				t.Fatal(err)
			}
			if err := os.WriteFile(filepath.Join(copyDriver, name), data, 0600); err != nil {
				t.Fatal(err)
			}
		}
		source = filepath.Join(copyDriver, "tests", "lifecycle-tests.c")
	}
	integrity := "0"
	if forceIntegrity {
		integrity = "1"
	}
	program := filepath.Join(t.TempDir(), "driver-lifecycle-tests")
	arguments := append([]string{"-std=gnu11", "-fshort-wchar", "-Wall", "-Wextra", "-Werror", "-Wno-multichar",
		"-DURST_MODEL_FORCE_INTEGRITY=" + integrity, "-I", filepath.Join(testsDir, "model")}, extraFlags...)
	arguments = append(arguments, source, "-o", program)
	if output, err := exec.Command(compiler, arguments...).CombinedOutput(); err != nil {
		t.Fatalf("build driver lifecycle tests: %v\n%s", err, output)
	}
	return program
}

// Whether SplitTunnel.vcxproj links every configuration with /INTEGRITYCHECK.
func driverLinksWithIntegrityCheck(t *testing.T) bool {
	t.Helper()
	for _, option := range driverHvciLinkOptions(t) {
		if strings.EqualFold(option, "/INTEGRITYCHECK") {
			return true
		}
	}
	return false
}

// The driver, loaded and unloaded the way the service does on every connect
// and disconnect, leaves nothing behind and keeps every documented contract.
func TestDriverLifecycle(t *testing.T) {
	program := driverLifecycleProgram(t, nil, driverLinksWithIntegrityCheck(t))
	output, err := exec.Command(program).CombinedOutput()
	if err != nil {
		t.Fatalf("driver lifecycle: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// Each defect the hardening removed, put back into a copy of Driver.c, fails
// the spec with its own message.
func TestDriverLifecycleCatchesEachDefect(t *testing.T) {
	replace := func(text, old, replacement string) string {
		if strings.Count(text, old) != 1 {
			t.Fatalf("negative control: %q is not in Driver.c exactly once", old)
		}
		return strings.Replace(text, old, replacement, 1)
	}
	for _, c := range []struct {
		name           string
		mutate         func(string) string
		forceIntegrity bool
		want           string
	}{
		{
			name: "the WFP session is not dynamic",
			mutate: func(source string) string {
				return replace(source, "  session.flags = FWPM_SESSION_FLAG_DYNAMIC;\n", "")
			},
			forceIntegrity: true,
			want:           "WFP object(s) left in the filter engine after unload",
		},
		{
			name: "the callouts are unregistered before the session closes",
			mutate: func(source string) string {
				closeSession := "  if (g_state.engine) {\n    FwpmEngineClose(g_state.engine);\n    g_state.engine = NULL;\n  }\n"
				source = replace(source, "static VOID UrstTeardownWfp(void) {\n"+closeSession, "static VOID UrstTeardownWfp(void) {\n")
				return replace(source, "  if (g_state.injectHandle) {\n    FwpsRedirectHandleDestroy",
					closeSession+"  if (g_state.injectHandle) {\n    FwpsRedirectHandleDestroy")
			},
			forceIntegrity: true,
			want:           "callout unregistered before the session that added its filter was closed",
		},
		{
			name: "the filters block when their callout is gone",
			mutate: func(source string) string {
				return replace(source, "  filter.flags = FWPM_FILTER_FLAG_PERMIT_IF_CALLOUT_UNREGISTERED;\n", "")
			},
			forceIntegrity: true,
			want:           "bind was blocked by a filter left behind",
		},
		{
			name: "a failed load keeps its callouts",
			mutate: func(source string) string {
				return replace(source, "    UrstTeardownWfp();\n    PsSetCreateProcessNotifyRoutineEx(UrstCreateProcessNotify, TRUE);",
					"    PsSetCreateProcessNotifyRoutineEx(UrstCreateProcessNotify, TRUE);")
			},
			forceIntegrity: true,
			want:           "left registered after",
		},
		{
			name: "a failed filter add is ignored",
			mutate: func(source string) string {
				return replace(source, "    status = UrstAddFilter(&FWPM_LAYER_ALE_BIND_REDIRECT_V6,",
					"    UrstAddFilter(&FWPM_LAYER_ALE_BIND_REDIRECT_V6,")
			},
			forceIntegrity: true,
			want:           "DriverEntry succeeded although FwpmFilterAdd (IPv6) failed",
		},
		{
			name: "paths are compared with RtlEqualUnicodeString under the spin lock",
			mutate: func(source string) string {
				return replace(source, "    if (UrstPathEqual(image, &g_state.paths[i])) return TRUE;",
					"    if (RtlEqualUnicodeString(image, &g_state.paths[i], TRUE)) return TRUE;")
			},
			forceIntegrity: true,
			want:           "RtlEqualUnicodeString called at IRQL 2",
		},
		{
			name: "the image name is read under the spin lock",
			mutate: func(source string) string {
				return replace(source, "    BOOLEAN excluded = (BOOLEAN)(image.Buffer != NULL && UrstImageInSet(&image));",
					"    BOOLEAN excluded = (BOOLEAN)(info->ImageFileName != NULL && UrstImageInSet(info->ImageFileName));")
			},
			forceIntegrity: true,
			want:           "pageable memory touched at DISPATCH_LEVEL",
		},
		{
			name: "an empty path is allocated",
			mutate: func(source string) string {
				return replace(source, "    if (chars == 0 || bytes > URST_MAX_PATH_BYTES) continue;",
					"    if (bytes > URST_MAX_PATH_BYTES) continue;")
			},
			forceIntegrity: true,
			want:           "zero-byte pool allocation",
		},
		{
			name: "a path count larger than the payload is allocated",
			mutate: func(source string) string {
				return replace(source, "  if (count > (len - offset) / sizeof(UINT16)) return STATUS_INVALID_PARAMETER;\n", "")
			},
			forceIntegrity: true,
			want:           "a path count larger than the payload was not refused",
		},
		{
			name: "a path set is installed in two critical sections",
			mutate: func(source string) string {
				return replace(source, "  UrstReplacePaths(paths, stored);\n  return STATUS_SUCCESS;",
					"  UrstClearExcluded();\n  KIRQL irql = ExAcquireSpinLockExclusive(&g_state.lock);\n"+
						"  g_state.paths = paths;\n  g_state.pathCount = stored;\n"+
						"  ExReleaseSpinLockExclusive(&g_state.lock, irql);\n  return STATUS_SUCCESS;")
			},
			forceIntegrity: true,
			want:           "pool allocation(s) left after unload",
		},
		{
			name:           "the image is linked without /INTEGRITYCHECK",
			forceIntegrity: false,
			want:           "STATUS_ACCESS_DENIED unless the image is linked with /INTEGRITYCHECK",
		},
		{
			name: "the device is created with IoCreateDevice's default security",
			mutate: func(source string) string {
				source = replace(source, "FALSE, &SDDL_DEVOBJ_SYS_ALL_ADM_ALL,\n                                         &URST_DEVICE_CLASS, &g_state.device);",
					"FALSE, &g_state.device);")
				return replace(source, "IoCreateDeviceSecure(", "IoCreateDevice(")
			},
			forceIntegrity: true,
			want:           "a standard user opened the split-tunnel device",
		},
		{
			name: "the device has no class GUID of its own",
			mutate: func(source string) string {
				return replace(source, "&URST_DEVICE_CLASS, &g_state.device);", "NULL, &g_state.device);")
			},
			forceIntegrity: true,
			want:           "IoCreateDeviceSecure without a device class GUID",
		},
		{
			name: "the tracker matches the name the image was opened by",
			mutate: func(source string) string {
				return replace(source, "    UrstProcessAppId(process, &image);\n",
					"    if (info->ImageFileName && info->ImageFileName->Buffer && info->ImageFileName->Length) {\n"+
						"      image.Buffer = ExAllocatePool2(POOL_FLAG_NON_PAGED, info->ImageFileName->Length, URST_POOL_TAG);\n"+
						"      if (image.Buffer) {\n"+
						"        RtlCopyMemory(image.Buffer, info->ImageFileName->Buffer, info->ImageFileName->Length);\n"+
						"        image.Length = info->ImageFileName->Length;\n"+
						"        image.MaximumLength = info->ImageFileName->Length;\n"+
						"      }\n"+
						"    }\n")
			},
			forceIntegrity: true,
			want:           "a child of an excluded app was not rebound",
		},
		{
			name: "the image's device path is compared without lowercasing",
			mutate: func(source string) string {
				return replace(source, "appId->Buffer[i] = RtlDowncaseUnicodeChar(name->Buffer[i]);",
					"appId->Buffer[i] = name->Buffer[i];")
			},
			forceIntegrity: true,
			want:           "a child of an excluded app under a non-ASCII path was not rebound",
		},
		{
			name: "entries are stored as the service sent them",
			mutate: func(source string) string {
				return replace(source, "    for (UINT16 c = 0; c < chars; ++c) copy[c] = RtlDowncaseUnicodeChar(copy[c]);\n", "")
			},
			forceIntegrity: true,
			want:           "an entry sent in another case did not match",
		},
	} {
		// A control may leave a helper or a parameter unused; that is not what
		// it tests.
		program := driverLifecycleProgram(t, c.mutate, c.forceIntegrity, "-Wno-unused-function", "-Wno-unused-parameter")
		output, err := exec.Command(program).CombinedOutput()
		if err == nil || !strings.Contains(string(output), c.want) {
			t.Errorf("negative control %q was not detected (want %q): %v\n%s", c.name, c.want, err, output)
		}
	}
}
