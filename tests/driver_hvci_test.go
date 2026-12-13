// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"fmt"
	"io/fs"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strconv"
	"strings"
	"testing"
)

// Memory integrity (HVCI) for the split-tunnel driver, checked statically on
// every host test run: the rules of Microsoft's "Driver compatibility with
// memory integrity and VBS" and "Implement memory integrity compatible code"
// applied to the driver's sources and project, the build's image check
// (driver/check-image.ps1) and the Driver Verifier script's agreement with the
// driver (driver/verify-driver.ps1). driver/HVCI.md maps each rule to its check.

type driverHvciCall struct {
	name      string
	arguments string
}

// Every call in code to a function whose name matches names, with the text of
// its arguments up to the matching parenthesis.
func driverHvciCalls(code, names string) []driverHvciCall {
	var calls []driverHvciCall
	pattern := regexp.MustCompile(`\b(` + names + `)\s*\(`)
	for _, match := range pattern.FindAllStringSubmatchIndex(code, -1) {
		open := match[1] - 1
		end := len(code)
		depth := 0
	scan:
		for at := open; at < len(code); at++ {
			switch code[at] {
			case '(':
				depth++
			case ')':
				depth--
				if depth == 0 {
					end = at
					break scan
				}
			}
		}
		calls = append(calls, driverHvciCall{name: code[match[2]:match[3]], arguments: code[open+1 : end]})
	}
	return calls
}

// A source file with its comments and the text of its string literals
// removed, so neither is read as code.
func driverHvciCode(source string) string {
	return regexp.MustCompile(`"(?:[^"\\\n]|\\.)*"`).ReplaceAllString(stripComments(source), `""`)
}

// The memory integrity findings in one file's code, each with Microsoft's
// name for the issue.
func driverHvciFindings(code string) []string {
	var findings []string
	add := func(format string, arguments ...any) {
		findings = append(findings, fmt.Sprintf(format, arguments...))
	}

	// Executable pool ("Execute Pool Type"): any NonPagedPool type without Nx,
	// and ExAllocatePool2's executable flag.
	for _, match := range regexp.MustCompile(`\bNonPagedPool\w*`).FindAllString(code, -1) {
		if !strings.Contains(match, "Nx") {
			add("%s is executable pool; memory integrity needs NonPagedPoolNx (Execute Pool Type)", match)
		}
	}
	if regexp.MustCompile(`\bPOOL_FLAG_NON_PAGED_EXECUTE\b`).MatchString(code) {
		add("POOL_FLAG_NON_PAGED_EXECUTE allocates executable pool (Execute Pool Type)")
	}
	// The older allocators take a POOL_TYPE first, which must be a no-execute
	// one; a variable cannot show it is.
	for _, call := range driverHvciCalls(code,
		`ExAllocatePool|ExAllocatePoolWithTag|ExAllocatePoolWithQuota|ExAllocatePoolWithQuotaTag|`+
			`ExAllocatePoolWithTagPriority|ExAllocatePoolZero|ExAllocatePoolUninitialized|`+
			`ExAllocatePoolQuotaZero|ExAllocatePoolQuotaUninitialized`) {
		poolType := strings.TrimSpace(strings.SplitN(call.arguments, ",", 2)[0])
		if !strings.Contains(poolType, "Nx") && !regexp.MustCompile(`^PagedPool\b`).MatchString(poolType) {
			add("%s(%s, ...) does not ask for no-execute pool (NonPagedPoolNx)", call.name, poolType)
		}
	}
	for _, call := range driverHvciCalls(code, `ExInitializeNPagedLookasideList|ExInitializeLookasideListEx`) {
		if !strings.Contains(call.arguments, "POOL_NX_ALLOCATION") && !strings.Contains(call.arguments, "NonPagedPoolNx") {
			add("%s without POOL_NX_ALLOCATION or NonPagedPoolNx allocates executable pool (Execute Pool Type)", call.name)
		}
	}
	// MDL mappings ("Execute Page Mapping").
	for _, call := range driverHvciCalls(code, `MmGetSystemAddressForMdlSafe|MmMapLockedPagesSpecifyCache`) {
		if !strings.Contains(call.arguments, "MdlMappingNoExecute") {
			add("%s without MdlMappingNoExecute maps the pages executable (Execute Page Mapping)", call.name)
		}
	}
	for _, call := range driverHvciCalls(code, `MmMapLockedPages|MmGetSystemAddressForMdl|MmMapLockedPagesWithReservedMapping`) {
		add("%s cannot ask for MdlMappingNoExecute; use MmGetSystemAddressForMdlSafe with it (Execute Page Mapping)", call.name)
	}
	// Executable page protections ("Execute Page Protection").
	for _, match := range regexp.MustCompile(`\bPAGE_EXECUTE\w*`).FindAllString(code, -1) {
		add("%s is an executable page protection (Execute Page Protection)", match)
	}
	// The rest of Microsoft's list of DDIs that can allocate or map executable
	// memory, and dynamic code.
	for _, call := range driverHvciCalls(code,
		`ZwAllocateVirtualMemory|NtAllocateVirtualMemory|ZwCreateSection|NtCreateSection|`+
			`ZwMapViewOfSection|NtMapViewOfSection|MmMapIoSpace|MmAllocateContiguousMemory|`+
			`MmAllocateContiguousMemorySpecifyCache|MmAllocateContiguousMemorySpecifyCacheNode|`+
			`MmCopyMemory|MmProtectMdlSystemAddress`) {
		add("%s is on Microsoft's list of DDIs that can allocate or map executable memory; "+
			"use a no-execute form (MmMapIoSpaceEx, MmAllocateContiguousNodeMemory) and record it in HVCI.md", call.name)
	}
	// Sections and linker directives of the source's own: memory integrity
	// needs no writable and executable section ("Execute-Write Section").
	for _, match := range regexp.MustCompile(`#\s*pragma\s+(?:section|code_seg|data_seg|const_seg|bss_seg)\b|`+
		`#\s*pragma\s+comment\s*\(\s*linker|__declspec\s*\(\s*allocate`).FindAllString(code, -1) {
		add("%q places code or data in a section of its own (Execute-Write Section)", match)
	}
	return findings
}

// The driver's sources and headers by slash path under app/driver: every file
// SplitTunnel.vcxproj compiles, and any other source there. The host test
// model (app/driver/tests) is not driver code.
func driverHvciSources(t *testing.T) map[string]string {
	t.Helper()
	root := filepath.Join(repositoryRoot(t), "app", "driver")
	sources := map[string]string{}
	err := filepath.WalkDir(root, func(path string, entry fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if entry.IsDir() {
			if path != root && entry.Name() == "tests" {
				return filepath.SkipDir
			}
			return nil
		}
		switch strings.ToLower(filepath.Ext(path)) {
		case ".c", ".cc", ".cpp", ".h", ".hpp", ".asm", ".inc", ".s":
			data, err := os.ReadFile(path)
			if err != nil {
				return err
			}
			relative, err := filepath.Rel(root, path)
			if err != nil {
				return err
			}
			sources[filepath.ToSlash(relative)] = string(data)
		}
		return nil
	})
	if err != nil {
		t.Fatal(err)
	}
	project := parseXML(t, filepath.Join(root, "SplitTunnel.vcxproj"))
	for _, kind := range []string{"ClCompile", "ClInclude", "MASM"} {
		for _, item := range project.descendants(msbuildNamespace, kind) {
			if include, ok := item.attribute("Include"); ok {
				if _, scanned := sources[filepath.ToSlash(include)]; !scanned {
					t.Errorf("SplitTunnel.vcxproj compiles %s, which the memory integrity guard does not scan", include)
				}
			}
		}
	}
	return sources
}

// The project's item definitions that apply to every configuration.
func driverHvciUnconditionedDefinitions(t *testing.T) []*xmlNode {
	t.Helper()
	project := parseXML(t, filepath.Join(repositoryRoot(t), "app", "driver", "SplitTunnel.vcxproj"))
	var groups []*xmlNode
	for _, group := range project.descendants(msbuildNamespace, "ItemDefinitionGroup") {
		if _, conditioned := group.attribute("Condition"); !conditioned {
			groups = append(groups, group)
		}
	}
	return groups
}

// The linker's additional options in every configuration.
func driverHvciLinkOptions(t *testing.T) []string {
	t.Helper()
	var options []string
	for _, group := range driverHvciUnconditionedDefinitions(t) {
		for _, link := range group.descendants(msbuildNamespace, "Link") {
			for _, additional := range link.descendants(msbuildNamespace, "AdditionalOptions") {
				options = append(options, strings.Fields(additional.Text)...)
			}
		}
	}
	return options
}

// Windows PowerShell 5.1 reads a script without a byte order mark in the ANSI
// code page, so the driver's scripts stay ASCII.
func driverHvciRequireAscii(t *testing.T, name, text string) {
	t.Helper()
	for index, line := range strings.Split(text, "\n") {
		for _, character := range line {
			if character > 0x7e || (character < 0x20 && character != '\t' && character != '\r') {
				t.Errorf("%s:%d has a non-ASCII character %q; Windows PowerShell 5.1 would misread it", name, index+1, character)
				break
			}
		}
	}
}

// The driver's code allocates only no-execute memory and maps nothing
// executable: no executable pool, no MDL mapping without MdlMappingNoExecute,
// no executable page protection, no DDI Microsoft lists as executable memory,
// no section of its own.
func TestDriverSourcesUseNoExecuteMemoryOnly(t *testing.T) {
	sources := driverHvciSources(t)
	names := make([]string, 0, len(sources))
	for name := range sources {
		names = append(names, name)
	}
	sort.Strings(names)
	allocations := 0
	for _, name := range names {
		code := driverHvciCode(sources[name])
		for _, finding := range driverHvciFindings(code) {
			t.Errorf("app/driver/%s: %s", name, finding)
		}
		// Every allocation is ExAllocatePool2 nonpaged pool, which is
		// no-execute: the driver touches its pool under a spin lock.
		for _, call := range driverHvciCalls(code, `ExAllocatePool2|ExAllocatePool3`) {
			allocations++
			if !regexp.MustCompile(`\bPOOL_FLAG_NON_PAGED\b`).MatchString(call.arguments) {
				t.Errorf("app/driver/%s: %s(%s) does not allocate nonpaged no-execute pool", name, call.name, call.arguments)
			}
		}
	}
	if allocations == 0 {
		t.Fatal("found no ExAllocatePool2 call: the guard is not reading the driver's sources")
	}
}

// The guard finds each kind of memory integrity incompatibility, in code it
// has to read through calls, and passes their compatible forms and mentions
// in comments and strings.
func TestDriverHvciGuardCatchesIncompatibleCode(t *testing.T) {
	for _, c := range []struct{ code, want string }{
		{`p = ExAllocatePoolWithTag(NonPagedPool, 16, 'gaT1');`, "NonPagedPool is executable pool"},
		{`p = ExAllocatePoolWithTag(NonPagedPoolExecute, 16, 'gaT1');`, "NonPagedPoolExecute is executable pool"},
		{`p = ExAllocatePoolWithTag(type, 16, 'gaT1');`, "ExAllocatePoolWithTag(type, ...) does not ask for no-execute pool"},
		{`p = ExAllocatePool2(POOL_FLAG_NON_PAGED_EXECUTE, 16, 'gaT1');`, "POOL_FLAG_NON_PAGED_EXECUTE allocates executable pool"},
		{`ExInitializeNPagedLookasideList(&list, NULL, NULL, 0, 64, 'gaT1', 0);`, "without POOL_NX_ALLOCATION"},
		{`va = MmGetSystemAddressForMdlSafe(mdl, NormalPagePriority);`, "MmGetSystemAddressForMdlSafe without MdlMappingNoExecute"},
		{`va = MmMapLockedPagesSpecifyCache(mdl, KernelMode, MmCached, NULL, FALSE, NormalPagePriority);`,
			"MmMapLockedPagesSpecifyCache without MdlMappingNoExecute"},
		{`va = MmMapLockedPages(mdl, KernelMode);`, "MmMapLockedPages cannot ask for MdlMappingNoExecute"},
		{`status = ZwAllocateVirtualMemory(h, &base, 0, &size, MEM_COMMIT, PAGE_EXECUTE_READWRITE);`,
			"PAGE_EXECUTE_READWRITE is an executable page protection"},
		{`MmProtectMdlSystemAddress(mdl, PAGE_EXECUTE_READ);`, "PAGE_EXECUTE_READ is an executable page protection"},
		{`va = MmMapIoSpace(address, size, MmNonCached);`, "MmMapIoSpace is on Microsoft's list"},
		{"#pragma code_seg(\".urst\")\nvoid f(void) {}", "section of its own"},
		{"#pragma comment(linker, \"/SECTION:.urst,ERW\")", "section of its own"},
		{"__declspec(allocate(\".urst\")) int x;", "section of its own"},
	} {
		findings := strings.Join(driverHvciFindings(driverHvciCode(c.code)), "\n")
		if !strings.Contains(findings, c.want) {
			t.Errorf("the guard missed %q in %q; it found:\n%s", c.want, c.code, findings)
		}
	}
	for _, compatible := range []string{
		`p = ExAllocatePool2(POOL_FLAG_NON_PAGED, 16, 'gaT1');`,
		`p = ExAllocatePoolWithTag(NonPagedPoolNx, 16, 'gaT1');`,
		`va = MmGetSystemAddressForMdlSafe(mdl, NormalPagePriority | MdlMappingNoExecute);`,
		`va = MmMapIoSpaceEx(address, size, PAGE_NOCACHE | PAGE_READWRITE);`,
		"// NonPagedPool and PAGE_EXECUTE in a comment\n/* MmMapLockedPages(mdl, KernelMode); */",
		`name = L"PAGE_EXECUTE NonPagedPool";`,
	} {
		if findings := driverHvciFindings(driverHvciCode(compatible)); len(findings) != 0 {
			t.Errorf("the guard flagged compatible code %q: %v", compatible, findings)
		}
	}
}

// The project links with Control Flow Guard and /INTEGRITYCHECK in every
// configuration, and nothing merges, re-flags or misaligns a section or turns
// a mitigation off.
func TestDriverProjectHardening(t *testing.T) {
	root := filepath.Join(repositoryRoot(t), "app", "driver")
	comment := regexp.MustCompile(`(?s)<!--.*?-->`)
	option := regexp.MustCompile(`(?i)/(?:MERGE|SECTION|ALIGN|NXCOMPAT:NO|DYNAMICBASE:NO|GUARD:NO)\b[^\s<;]*|(?i)/guard:cf-`)
	for _, name := range []string{"SplitTunnel.vcxproj", "Directory.Build.props"} {
		data, err := os.ReadFile(filepath.Join(root, name))
		if err != nil {
			t.Fatal(err)
		}
		for _, found := range option.FindAllString(comment.ReplaceAllString(string(data), ""), -1) {
			t.Errorf("%s passes %s: memory integrity needs page-aligned sections, none writable and executable, "+
				"and the mitigations on", name, found)
		}
		document := parseXML(t, filepath.Join(root, name))
		for _, metadata := range []string{"MergeSections", "SpecifySectionAttributes", "SectionAlignment"} {
			if len(document.descendants(msbuildNamespace, metadata)) != 0 {
				t.Errorf("%s sets %s; the WDK defaults keep sections separate and page aligned", name, metadata)
			}
		}
		for _, guard := range document.descendants(msbuildNamespace, "ControlFlowGuard") {
			if strings.TrimSpace(guard.Text) != "Guard" {
				t.Errorf("%s sets ControlFlowGuard to %q", name, guard.Text)
			}
		}
	}

	guarded := false
	for _, group := range driverHvciUnconditionedDefinitions(t) {
		for _, compile := range group.descendants(msbuildNamespace, "ClCompile") {
			for _, guard := range compile.descendants(msbuildNamespace, "ControlFlowGuard") {
				guarded = guarded || strings.TrimSpace(guard.Text) == "Guard"
			}
		}
	}
	if !guarded {
		t.Error("SplitTunnel.vcxproj must compile every configuration with <ControlFlowGuard>Guard</ControlFlowGuard> (/guard:cf)")
	}
	link := strings.ToUpper(strings.Join(driverHvciLinkOptions(t), " "))
	for _, want := range []string{"/GUARD:CF", "/INTEGRITYCHECK"} {
		if !strings.Contains(" "+link+" ", " "+want+" ") {
			t.Errorf("SplitTunnel.vcxproj must link every configuration with %s", want)
		}
	}

	// IoCreateDeviceSecure is not part of the operating system: it comes from
	// Wdmsec.lib (WdmlibIoCreateDeviceSecure).
	if strings.Contains(driverHvciCode(string(driverHvciRead(t, "Driver.c"))), "IoCreateDeviceSecure(") {
		linked := false
		for _, group := range driverHvciUnconditionedDefinitions(t) {
			for _, dependencies := range group.descendants(msbuildNamespace, "AdditionalDependencies") {
				linked = linked || strings.Contains(strings.ToLower(dependencies.Text), "wdmsec.lib")
			}
		}
		if !linked {
			t.Error("Driver.c calls IoCreateDeviceSecure, so SplitTunnel.vcxproj must link wdmsec.lib in every configuration")
		}
	}
}

// A file under app/driver.
func driverHvciRead(t *testing.T, name string) []byte {
	t.Helper()
	data, err := os.ReadFile(filepath.Join(repositoryRoot(t), "app", "driver", name))
	if err != nil {
		t.Fatal(err)
	}
	return data
}

// The build checks the built image before packaging it, and the check is the
// PE format's.
func TestDriverBuildChecksTheImage(t *testing.T) {
	root := repositoryRoot(t)
	read := func(relative string) string {
		data, err := os.ReadFile(filepath.Join(root, filepath.FromSlash(relative)))
		if err != nil {
			t.Fatal(err)
		}
		return string(data)
	}
	build := read("app/build.ps1")
	includeDriver := strings.Index(build, "if ($IncludeDriver) {")
	produced := strings.Index(build, `if (-not (Test-Path $drvSys)) { throw "driver .sys not produced at $drvSys" }`)
	checked := strings.Index(build, `& "$PSScriptRoot\driver\check-image.ps1" -Path $drvSys`)
	copied := strings.Index(build, `Copy-Item $drvSys $bin -Force`)
	if includeDriver < 0 || produced < includeDriver || checked < produced || copied < checked {
		t.Errorf("app/build.ps1 must check the built SplitTunnel.sys with driver\\check-image.ps1 before copying it "+
			"into the package: IncludeDriver=%d produced=%d checked=%d copied=%d", includeDriver, produced, checked, copied)
	}
	if strings.Count(build, "check-image.ps1") != 1 {
		t.Error("app/build.ps1 must run driver\\check-image.ps1 exactly once, in the driver step")
	}
	analysis := strings.Index(build, "if ($DriverCodeAnalysis) {")
	analyze := strings.Index(build, "/p:SpectreMitigation=false /p:RunCodeAnalysis=true /m /nologo /v:minimal")
	if analysis < copied || analyze < analysis {
		t.Error("app/build.ps1's -DriverCodeAnalysis must build the driver with /p:RunCodeAnalysis=true in the driver step")
	}

	image := read("app/driver/check-image.ps1")
	driverHvciRequireAscii(t, "app/driver/check-image.ps1", image)
	// The PE format's offsets and flags ("PE Format", Microsoft Learn).
	for _, constant := range []string{
		"Read-UInt32 0x3C", "-ne 0x00004550L", "$coffHeader + 2", "$coffHeader + 16", "$coffHeader + 20",
		"-eq 0x20BL", "$optionalHeader + 108", "$optionalHeader + 112", "-eq 0x10BL", "$optionalHeader + 92",
		"$optionalHeader + 96", "$optionalHeader + 32", "$optionalHeader + 70", "$dataDirectories + 12 * 8",
		"$sectionTable + 40 * $index", "$header + 8", "$header + 12", "$header + 16", "$header + 36",
		"$ImageScnMemExecute = 0x20000000L", "$ImageScnMemWrite = 0x80000000L",
		"$DllCharacteristicsForceIntegrity = 0x0080L", "$DllCharacteristicsGuardCf = 0x4000L", "$PageSize = 0x1000L",
	} {
		if !strings.Contains(image, constant) {
			t.Errorf("check-image.ps1 no longer reads the PE format's %q", constant)
		}
	}
	if consecutiveLines(image, "if ($findings.Count -gt 0) {",
		`throw ("{0} breaks the memory integrity (HVCI) image rules (driver\HVCI.md):`+"`n  {1}\" -f") < 0 {
		t.Error("check-image.ps1 must throw on any finding, so the build fails")
	}
}

// The Verifier script drives the driver the driver defines: its IOCTL codes
// are Ioctl.h's, its WFP keys Driver.c's, its names Ids.h's, and its Verifier
// flags the standard checks plus code integrity.
func TestDriverVerifierScriptMatchesTheDriver(t *testing.T) {
	root := repositoryRoot(t)
	read := func(relative string) string {
		data, err := os.ReadFile(filepath.Join(root, filepath.FromSlash(relative)))
		if err != nil {
			t.Fatal(err)
		}
		return string(data)
	}
	script := read("app/driver/verify-driver.ps1")
	driverHvciRequireAscii(t, "app/driver/verify-driver.ps1", script)

	hex := func(text string) uint64 {
		value, err := strconv.ParseUint(strings.TrimPrefix(strings.ToLower(text), "0x"), 16, 64)
		if err != nil {
			t.Fatalf("parse %q: %v", text, err)
		}
		return value
	}
	ioctl := read("app/driver/Ioctl.h")
	if !strings.Contains(ioctl, "CTL_CODE(URST_DEVICE_TYPE, (fn), METHOD_BUFFERED, FILE_WRITE_ACCESS)") {
		t.Fatal("Ioctl.h's URST_IOCTL changed: update verify-driver.ps1's IOCTL codes and this test")
	}
	deviceType := regexp.MustCompile(`#define URST_DEVICE_TYPE (0x[0-9A-Fa-f]+)`).FindStringSubmatch(ioctl)
	if deviceType == nil {
		t.Fatal("Ioctl.h has no URST_DEVICE_TYPE")
	}
	for key, macro := range map[string]string{
		"SetEnabled": "IOCTL_URST_SET_ENABLED", "SetPhysicalAddrs": "IOCTL_URST_SET_PHYSICAL_ADDRS",
		"SetExcludedPaths": "IOCTL_URST_SET_EXCLUDED_PATHS", "Clear": "IOCTL_URST_CLEAR", "SetMode": "IOCTL_URST_SET_MODE",
	} {
		function := regexp.MustCompile(`#define ` + macro + `\s+URST_IOCTL\((0x[0-9A-Fa-f]+)\)`).FindStringSubmatch(ioctl)
		if function == nil {
			t.Errorf("Ioctl.h has no %s", macro)
			continue
		}
		// CTL_CODE: device type << 16 | FILE_WRITE_ACCESS (2) << 14 | function << 2 | METHOD_BUFFERED (0).
		want := hex(deviceType[1])<<16 | 2<<14 | hex(function[1])<<2
		got := regexp.MustCompile(`(?m)^\s*` + key + `\s*=\s*(0x[0-9A-Fa-f]+)L\s*$`).FindStringSubmatch(script)
		if got == nil || hex(got[1]) != want {
			t.Errorf("verify-driver.ps1's %s must be 0x%08XL (%s), got %v", key, want, macro, got)
		}
	}

	var driverKeys []string
	for _, match := range regexp.MustCompile(`DEFINE_GUID\(URST_(?:SUBLAYER|CALLOUT_\w+),([^)]*)\)`).FindAllStringSubmatch(read("app/driver/Driver.c"), -1) {
		var parts []uint64
		for _, field := range strings.Split(match[1], ",") {
			parts = append(parts, hex(strings.TrimSpace(field)))
		}
		if len(parts) != 11 {
			t.Fatalf("unexpected DEFINE_GUID %q", match[0])
		}
		driverKeys = append(driverKeys, fmt.Sprintf("%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
			parts[0], parts[1], parts[2], parts[3], parts[4], parts[5], parts[6], parts[7], parts[8], parts[9], parts[10]))
	}
	keysLine := regexp.MustCompile(`(?m)^\$WfpKeys = @\((.*)\)$`).FindStringSubmatch(script)
	if keysLine == nil {
		t.Fatal("verify-driver.ps1 has no $WfpKeys line")
	}
	scriptKeys := regexp.MustCompile(`'([0-9a-f-]{36})'`).FindAllStringSubmatch(keysLine[1], -1)
	var keys []string
	for _, key := range scriptKeys {
		keys = append(keys, key[1])
	}
	sort.Strings(driverKeys)
	sort.Strings(keys)
	if len(driverKeys) != 3 || strings.Join(keys, " ") != strings.Join(driverKeys, " ") {
		t.Errorf("verify-driver.ps1's $WfpKeys %v must be Driver.c's sublayer and callouts %v", keys, driverKeys)
	}

	ids := read("app/src/Common/Ids.h")
	for variable, constant := range map[string]string{
		"$DevicePath": "kSplitTunnelDevicePath", "$ServiceName": "kSplitTunnelServiceName", "$DriverFileName": "kSplitTunnelSysFileName",
	} {
		value := regexp.MustCompile(constant + `\[\] = L"((?:[^"\\]|\\.)*)"`).FindStringSubmatch(ids)
		if value == nil {
			t.Errorf("Ids.h has no %s", constant)
			continue
		}
		want := variable + " = '" + strings.ReplaceAll(value[1], `\\`, `\`) + "'"
		if !strings.Contains(script, want) {
			t.Errorf("verify-driver.ps1 must set %s (Ids.h %s)", want, constant)
		}
	}

	// verifier /flags: special pool, force IRQL checking, pool tracking, I/O
	// verification, deadlock detection, DMA verification, security checks,
	// miscellaneous checks, DDI compliance checking (the standard set), and
	// code integrity checks (Driver Verifier Command Syntax).
	standard := 0x1 | 0x2 | 0x8 | 0x10 | 0x20 | 0x80 | 0x100 | 0x800 | 0x20000
	for _, want := range []string{
		fmt.Sprintf("$VerifierFlags = 0x%08X", standard|0x2000000),
		"$LowResourcesFlag = 0x4",
		`Invoke-Native 'verifier.exe' @('/flags', $flagsText, '/driver', $DriverFileName)`,
		"& (Join-Path $PSScriptRoot 'check-image.ps1') -Path $copy",
		"'no WFP object left after unload'",
		"ProviderName = 'Microsoft-Windows-WER-SystemErrorReporting'; Id = 1001",
		"ProviderName = 'Microsoft-Windows-Kernel-Power'; Id = 41",
		"$entry.Id -eq 3087",
	} {
		if !strings.Contains(script, want) {
			t.Errorf("verify-driver.ps1 is missing %q", want)
		}
	}
}
