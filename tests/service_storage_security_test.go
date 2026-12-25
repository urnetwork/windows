// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"strings"
	"testing"
)

// storageAces reads one of StorageSecurity.h's descriptors: its owner, whether
// its DACL is protected, and its ACEs as trustee -> "flags;rights".
func storageAces(t *testing.T, source, name string) (owner string, protected bool, aces map[string]string) {
	t.Helper()
	match := regexp.MustCompile(name + `\[\] = L"([^"]*)";`).FindStringSubmatch(source)
	if match == nil {
		t.Fatalf("StorageSecurity.h no longer defines %s; update this contract", name)
	}
	sddl := match[1]
	ownerMatch := regexp.MustCompile(`^O:([A-Z]+)D:`).FindStringSubmatch(sddl)
	if ownerMatch == nil {
		t.Fatalf("%s %q names no owner before its DACL", name, sddl)
	}
	if strings.Contains(sddl, "S:") || strings.Contains(sddl, "G:") {
		t.Fatalf("%s %q carries more than an owner and a DACL", name, sddl)
	}
	dacl := sddl[strings.Index(sddl, "D:")+2:]
	aces = map[string]string{}
	for _, ace := range regexp.MustCompile(`\(([^)]*)\)`).FindAllStringSubmatch(dacl, -1) {
		fields := strings.Split(ace[1], ";")
		if len(fields) != 6 || fields[0] != "A" {
			t.Fatalf("%s ACE %q is not a plain allow ACE", name, ace[1])
		}
		aces[fields[5]] = fields[1] + ";" + fields[2]
	}
	return ownerMatch[1], strings.HasPrefix(dacl, "P"), aces
}

// What the service keeps under %ProgramData%\URnetwork (the device's keys,
// the sdk's storage, the kill switch preference, the logs) is SYSTEM's and
// Administrators' alone: owned by Administrators, a protected DACL that
// inherits nothing from %ProgramData% (which lets every user read and create
// files), full control for SYSTEM and Administrators and nothing for anyone
// else (security inbox 122 sweep).
func TestServiceStorageDescriptorsAreAdminOnly(t *testing.T) {
	source := readServiceSource(t, "StorageSecurity.h")
	for _, c := range []struct {
		name  string
		flags string
	}{
		{"kFolderSddl", "OICI"},
		{"kFileSddl", ""},
	} {
		owner, protected, aces := storageAces(t, source, c.name)
		if owner != "BA" {
			t.Errorf("%s is owned by %s; want BA", c.name, owner)
		}
		if !protected {
			t.Errorf("%s does not protect its DACL from what %%ProgramData%% grants", c.name)
		}
		want := map[string]string{"SY": c.flags + ";FA", "BA": c.flags + ";FA"}
		if len(aces) != len(want) {
			t.Errorf("%s grants %v; want exactly SY and BA", c.name, aces)
		}
		for trustee, rights := range want {
			if aces[trustee] != rights {
				t.Errorf("%s grants %s %q; want %q", c.name, trustee, aces[trustee], rights)
			}
		}
	}
}

// The tree is secured before anything under it is opened, the log included,
// by every privileged run, and what was done is logged once the log is open.
func TestServiceStorageIsSecuredBeforeAnyFileIsOpened(t *testing.T) {
	main := stripComments(readServiceSource(t, "main.cpp"))
	body := definitionBody(t, "main.cpp", main, "int wmain(int argc, wchar_t** argv) {")
	provideRequireOrder(t, "wmain", body, "storagesecurity::HardenServiceStorage(ProgramDataDir())",
		"LogDir(")
	provideRequireOrder(t, "wmain", body, "storagesecurity::HardenServiceStorage(ProgramDataDir())",
		"LogInit(")
	provideRequire(t, "wmain", body,
		"if (TokenHas(WinLocalSystemSid) || TokenHas(WinBuiltinAdministratorsSid)) {")
	provideRequireOrder(t, "wmain", body, "LogInit(",
		"for (const std::string& note : storageNotes) LogWarn(\"{}\", note);")
	before := body[:strings.Index(body, "storagesecurity::HardenServiceStorage(")]
	requireNone(t, "wmain before the storage is secured", before,
		"StorageRoot(", "LogDir(", "SdkStorageDir(", "LogInit(")

	paths := stripComments(readCommonSource(t, "Paths.cpp"))
	programData := definitionBody(t, "Paths.cpp", paths, "std::filesystem::path ProgramDataDir()")
	provideRequire(t, "ProgramDataDir", programData, "KnownFolder(FOLDERID_ProgramData)")
	requireNone(t, "ProgramDataDir", programData, "EnsureDir(", "create_directories")

	project := readServiceSource(t, "Service.vcxproj")
	for _, item := range []string{`<ClCompile Include="StorageSecurity.cpp" />`,
		`<ClInclude Include="StorageSecurity.h" />`} {
		if !strings.Contains(project, item) {
			t.Errorf("Service.vcxproj does not list %s", item)
		}
	}
}

// Securing the tree never follows a link: every object is opened as itself
// (FILE_FLAG_OPEN_REPARSE_POINT) and changed through that handle, a link or a
// hard-linked file is removed by its name in the tree and nothing it names is
// touched, and the walk descends only into folders it has just secured. No
// path-based call that resolves or propagates through links is used.
func TestServiceStorageNeverFollowsALink(t *testing.T) {
	source := stripComments(readServiceSource(t, "StorageSecurity.cpp"))
	requireNone(t, "StorageSecurity.cpp", source, "SetNamedSecurityInfo", "TreeSetNamedSecurityInfo",
		"TreeResetNamedSecurityInfo", "SetFileSecurity", "std::filesystem::permissions",
		"recursive_directory_iterator")

	apply := definitionBody(t, "StorageSecurity.cpp", source,
		"Applied Apply(const std::filesystem::path& path, const Descriptor& descriptor,")
	provideRequire(t, "Apply", apply,
		"FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT",
		"IsLink(info.dwFileAttributes)",
		"info.nNumberOfLinks > 1",
		"OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION")
	provideRequireOrder(t, "Apply", apply, "IsLink(info.dwFileAttributes)", "::SetSecurityInfo(")
	provideRequireOrder(t, "Apply", apply, "info.nNumberOfLinks > 1", "::SetSecurityInfo(")

	walk := definitionBody(t, "StorageSecurity.cpp", source, "void Walk(const std::filesystem::path& folder,")
	provideRequireOrder(t, "Walk", walk, "if (IsLink(entry.dwFileAttributes)) {", "Apply(path,")
	secured := sourceBetween(t, "Walk", walk, "case Applied::Secured:", "case Applied::Link:")
	provideRequire(t, "Walk's secured case", secured, "if (isFolder) folders.push_back(path);")
	if strings.Count(walk, "folders.push_back(") != 1 {
		t.Errorf("Walk descends into a folder it has not secured")
	}
	provideRequire(t, "Walk's link case", sourceBetween(t, "Walk", walk, "case Applied::Link:",
		"case Applied::Failed:"), "RemoveLink(")

	remove := definitionBody(t, "StorageSecurity.cpp", source,
		"void RemoveLink(const std::filesystem::path& path, DWORD attributes,")
	provideRequire(t, "RemoveLink", remove, "::RemoveDirectoryW(path.c_str())", "::DeleteFileW(path.c_str())")

	prepare := definitionBody(t, "StorageSecurity.cpp", source,
		"bool PrepareFolder(const std::filesystem::path& folder, const Descriptor& descriptor,")
	provideRequireOrder(t, "PrepareFolder", prepare, "RemoveLink(folder, attributes, notes);",
		"::CreateDirectoryW(folder.c_str(), &security)")
	provideRequire(t, "PrepareFolder", prepare, "security.lpSecurityDescriptor = descriptor.sd;")

	harden := definitionBody(t, "StorageSecurity.cpp", source,
		"std::vector<std::string> HardenServiceStorage(const std::filesystem::path& programData)")
	provideRequireOrder(t, "HardenServiceStorage", harden, "const Privileges privileges;",
		"PrepareFolder(root,")
	provideRequireOrder(t, "HardenServiceStorage", harden, "PrepareFolder(root,",
		"PrepareFolder(root / L\"service\",")
	provideRequireOrder(t, "HardenServiceStorage", harden, "PrepareFolder(root / L\"service\",",
		"Walk(root,")
}
