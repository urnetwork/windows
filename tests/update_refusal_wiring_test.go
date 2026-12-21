// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The call sites of the owner's 2026-10-05 decision that launches during an
// update are refused ("protect the update to not be corrupted where
// possible"). What a marker means is decided by Common/UpdateMarker.h
// (update_marker_test.go) and when a launch asks by instance::Launch
// (instance_handover_test.go); the updater, wWinMain and the Win32 glue need
// Windows, so these read their sources with every comment blanked.

// The handoff keeps the installer's process: the update helper, which runs
// msiexec, is started with its process handle kept, and the app waits on it
// without quitting, so a launch meanwhile reaches the running app. When the
// app begins to exit while the helper still runs (the installer closing it),
// the handle goes into the marker (its process id and creation time) before
// the handle is closed, and so before the process ends: from then until the
// helper ends, a launch is refused.
func TestUpdateRefusalTheHandoffRecordsTheInstaller(t *testing.T) {
	checker := StripComments(ReadAppSource(t, "UpdateChecker.cpp"))
	launch := DefinitionBody(t, "UpdateChecker.cpp", checker,
		"bool LaunchUpdateHelper(fs::path const& helperPath, std::wstring const& tag, HANDLE* helper,")
	signOutRequireInOrder(t, "LaunchUpdateHelper", launch,
		regexp.QuoteMeta("sei.fMask = SEE_MASK_NOASYNC | SEE_MASK_NOCLOSEPROCESS;"),
		regexp.QuoteMeta(`sei.lpVerb = L"runas";`),
		regexp.QuoteMeta("if (!::ShellExecuteExW(&sei)) {"),
		regexp.QuoteMeta("return false;"),
		regexp.QuoteMeta("if (sei.hProcess) {"),
		regexp.QuoteMeta("*helper = sei.hProcess;"),
		regexp.QuoteMeta("return true;"))
	apply := DefinitionBody(t, "UpdateChecker.cpp", checker,
		"void UpdateChecker::RunApply(std::uint64_t generation, bool manual) {")
	signOutRequireInOrder(t, "UpdateChecker::RunApply", apply,
		regexp.QuoteMeta("LaunchUpdateHelper(installFolder_ / kHelperName, offer.tag, &helper, &refusal,"),
		regexp.QuoteMeta("update::AwaitHelper("),
		regexp.QuoteMeta("::WaitForSingleObject(helper, 250)"),
		regexp.QuoteMeta("if (waited == update::HelperWait::AppExiting) {"),
		regexp.QuoteMeta("RecordUpdateInProgress(helper, NoteVpn());"),
		regexp.QuoteMeta("::CloseHandle(helper);"),
		regexp.QuoteMeta("return;"),
		regexp.QuoteMeta("::CloseHandle(helper);"))
	controller := appControllerSource(t)
	shutdown := DefinitionBody(t, "AppController.cpp", controller, "void AppController::Shutdown(lifetime::Ending ending) {")
	signOutRequireInOrder(t, "AppController::Shutdown", shutdown,
		regexp.QuoteMeta("BeginExiting();"),
		regexp.QuoteMeta("updates_.Stop();"))

	glue := StripComments(ReadAppSource(t, "SingleInstance.cpp"))
	record := DefinitionBody(t, "SingleInstance.cpp", glue, "void RecordUpdateInProgress(void* installerProcess, update::VpnAtStart vpn) {")
	signOutRequireInOrder(t, "RecordUpdateInProgress", record,
		regexp.QuoteMeta(".installerProcessId = ::GetProcessId(process),"),
		regexp.QuoteMeta(".installerCreationTime = CreationTime(process),"),
		regexp.QuoteMeta(".writtenAt = NowSeconds(),"),
		regexp.QuoteMeta(".vpn = vpn};"),
		regexp.QuoteMeta("const std::filesystem::path path = UpdateInProgressFile();"),
		regexp.QuoteMeta("std::ofstream file(written, std::ios::binary | std::ios::trunc);"),
		regexp.QuoteMeta("file << update::FormatUpdateMarker(marker);"),
		regexp.QuoteMeta("std::filesystem::rename(written, path, error);"))
	if !regexp.MustCompile(`return StorageRoot\(\s*false\) / L"update_in_progress";`).
		MatchString(StripComments(readCommonSource(t, "Paths.cpp"))) {
		t.Error("Paths.cpp no longer keeps the update marker in the app's own storage root")
	}
}

// Every launch asks before it does anything else, the first launch included:
// instance::Launch runs for every launch and asks UpdateInProgress at the top
// of each round, and a launch that gets Updating tells the user (an autostart
// leaves without a word) and exits without reaching Application::Start.
func TestUpdateRefusalEveryLaunchAsksFirst(t *testing.T) {
	main := appMainSource(t)
	entry := DefinitionBody(t, "main.cpp", main, "int __stdcall wWinMain(")
	signOutRequireInOrder(t, "wWinMain", entry,
		regexp.QuoteMeta("primary = AppInstance::FindOrRegisterForKey(kInstanceKey);"),
		regexp.QuoteMeta("Launcher launcher(args, primary);"),
		regexp.QuoteMeta("urnw::instance::Launch(launcher);"),
		regexp.QuoteMeta("case urnw::instance::LaunchResult::Updating:"),
		regexp.QuoteMeta("if (!urnw::LaunchedByAutostart()) urnw::ShowUpdatingNotice();"),
		regexp.QuoteMeta("::ExitProcess(0);"),
		regexp.QuoteMeta("Application::Start("))
	// the launch loop runs for the first launch too, not only for a second one
	block := quitSourceFrom(t, "wWinMain", entry, "Launcher launcher(args, primary);", "Application::Start(")
	before := entry[:strings.Index(entry, "Launcher launcher(args, primary);")]
	if strings.HasSuffix(strings.TrimSpace(before), "if (!isPrimary) {") {
		t.Error("wWinMain runs instance::Launch only for a second launch: the first launch would " +
			"start the app during an update")
	}
	if !strings.Contains(block, "urnw::instance::Launch(launcher);") {
		t.Error("wWinMain does not drive the launch through instance::Launch")
	}
	launcher := quitSourceFrom(t, "main.cpp", main, "class Launcher {", "\n};\n")
	ProvideRequire(t, "Launcher", launcher,
		"bool UpdateInProgress() const { return urnw::UpdateInProgress(); }")
}

// The marker clears itself. A launch reads the file, judges it with the pure
// check (the installer looked at by process id and creation time), and deletes
// a stale one, so a crashed, failed or finished update refuses nothing later.
func TestUpdateRefusalAStaleMarkerIsDeleted(t *testing.T) {
	glue := StripComments(ReadAppSource(t, "SingleInstance.cpp"))
	check := DefinitionBody(t, "SingleInstance.cpp", glue, "bool UpdateInProgress() {")
	signOutRequireInOrder(t, "UpdateInProgress", check,
		regexp.QuoteMeta("const std::filesystem::path path = UpdateInProgressFile();"),
		regexp.QuoteMeta("update::Check(text, ProbeInstaller, NowSeconds());"),
		regexp.QuoteMeta("if (verdict == update::Verdict::Stale) {"),
		regexp.QuoteMeta("std::filesystem::remove(path, error);"),
		regexp.QuoteMeta("return verdict == update::Verdict::Updating;"))
	probe := DefinitionBody(t, "SingleInstance.cpp", glue,
		"update::InstallerState ProbeInstaller(const update::UpdateMarker& marker) {")
	signOutRequireInOrder(t, "ProbeInstaller", probe,
		regexp.QuoteMeta("::OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE,"),
		regexp.QuoteMeta("::GetLastError() == ERROR_INVALID_PARAMETER ? update::InstallerState::Ended"),
		regexp.QuoteMeta("if (created != marker.installerCreationTime) {"),
		regexp.QuoteMeta("state = update::InstallerState::Ended;"),
		regexp.QuoteMeta("::WaitForSingleObject(process, 0) == WAIT_OBJECT_0"),
		regexp.QuoteMeta("::CloseHandle(process);"))
}

// The notice is short and closes itself: this process runs URnetwork.exe from
// the folder the installer is replacing, so it must not stay for long.
func TestUpdateRefusalTheNoticeClosesItself(t *testing.T) {
	glue := StripComments(ReadAppSource(t, "SingleInstance.cpp"))
	notice := DefinitionBody(t, "SingleInstance.cpp", glue, "void ShowUpdatingNotice() {")
	signOutRequireInOrder(t, "ShowUpdatingNotice", notice,
		regexp.QuoteMeta("::WaitForSingleObject(dismissed, kUpdatingNoticeMs) == WAIT_TIMEOUT"),
		regexp.QuoteMeta("::EnumThreadWindows(thread, CloseNoticeBox, 0);"),
		regexp.QuoteMeta(`L"URnetwork is updating.\n\n"`),
		regexp.QuoteMeta("closer.join();"))
	ProvideRequire(t, "CloseNoticeBox",
		DefinitionBody(t, "SingleInstance.cpp", glue, "BOOL CALLBACK CloseNoticeBox(HWND window, LPARAM) {"),
		`std::wstring_view(name) == L"#32770"`, "::PostMessageW(window, WM_CLOSE, 0, 0);")
	if !regexp.MustCompile(`constexpr DWORD kUpdatingNoticeMs = \d{4,5};`).MatchString(glue) {
		t.Error("the updating notice has no bound of a few seconds")
	}
}

// The relaunch after an update is reconciled with the marker. After an update
// the helper ran, the MSI starts the helper unelevated (WixUnelevatedShellExec,
// which takes no arguments), and after one that failed the helper starts
// itself the same way, through the user's shell; the helper starts
// URnetwork.exe with --after-update, and that launch waits for the update to
// end before it asks (update_apply_wiring_test.go pins the wait). The MSI
// never starts URnetwork.exe itself, which the marker would refuse while
// msiexec still runs, and the tray's updater starts nothing after the helper.
func TestUpdateRefusalTheOnlyRelaunchWaitsForTheUpdate(t *testing.T) {
	packagePath := filepath.Join(RepositoryRoot(t), "app", "installer", "Package.wxs")
	data, err := os.ReadFile(packagePath)
	if err != nil {
		t.Fatal(err)
	}
	installer := regexp.MustCompile(`(?s)<!--.*?-->`).ReplaceAllString(string(data), "")
	for _, launch := range []string{"WixShellExec", "LaunchApplication", `FileRef="URnetworkExe"`,
		`FileKey="URnetworkExe"`, "[#URnetworkExe]"} {
		if strings.Contains(installer, launch) {
			t.Errorf("Package.wxs starts the app (%s): a relaunch while msiexec runs is refused by "+
				"the update marker; reconcile it before adding one", launch)
		}
	}
	if strings.Count(installer, `DllEntry="WixUnelevatedShellExec"`) != 1 ||
		!strings.Contains(installer, `<Property Id="WixUnelevatedShellExecTarget" Value="[#UpdaterExe]" />`) {
		t.Error("Package.wxs relaunches other than once, through the update helper")
	}
	helper := StripComments(readUpdaterSource(t, "main.cpp"))
	relaunch := DefinitionBody(t, "Updater/main.cpp", helper, "int RelaunchApp() {")
	signOutRequireInOrder(t, "the helper's RelaunchApp", relaunch,
		regexp.QuoteMeta(`folder / L"URnetwork.exe";`),
		regexp.QuoteMeta(`L"\" --after-update";`))
	entry := DefinitionBody(t, "main.cpp", appMainSource(t), "int __stdcall wWinMain(")
	signOutRequireInOrder(t, "wWinMain", entry,
		regexp.QuoteMeta("if (urnw::LaunchedAfterUpdate()) urnw::AwaitUpdateEnd();"),
		regexp.QuoteMeta("urnw::instance::Launch(launcher);"))
	checker := StripComments(ReadAppSource(t, "UpdateChecker.cpp"))
	apply := DefinitionBody(t, "UpdateChecker.cpp", checker,
		"void UpdateChecker::RunApply(std::uint64_t generation, bool manual) {")
	afterStart := apply[strings.Index(apply, "LaunchUpdateHelper(installFolder_ / kHelperName, offer.tag, &helper, &refusal,"):]
	quitForbid(t, "UpdateChecker::RunApply after the installer starts", afterStart,
		"the updater relaunches nothing while the installer runs", "CreateProcess", "URnetwork.exe")
}
