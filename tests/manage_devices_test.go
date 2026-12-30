// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The device list (App/ManageDevicesSheet.h, ManageDevicesPresentation.h; owner,
// 2026-11-08): the network's devices and hosted proxies, each removable but this
// one, from the client limit notice, Settings, and a sign-in the limit refused.
// The list, its order, the removal and the retry that adds this device again are
// the sdk's (ManageDevicesViewController, tested there); this pins how a snapshot
// reads, and the wiring the spec cannot run, read with every comment blanked.

// Compile and run the spec (app/tools/manage-devices-tests.cpp).
func TestManageDevices(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("manage devices tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "manage-devices-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "manage-devices-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build manage devices tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("manage devices: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
	project := ReadAppSource(t, "App.vcxproj")
	for _, item := range []string{`<ClCompile Include="ManageDevicesSheet.cpp" />`,
		`<ClInclude Include="ManageDevicesSheet.h" />`, `<ClInclude Include="ManageDevicesPresentation.h" />`} {
		if !strings.Contains(project, item) {
			t.Errorf("App.vcxproj does not list %s", item)
		}
	}
}

// SdkHost: the list opens on the writer worker, on the session's device when
// there is one (so a removal ends its hold), else on the Api with the stored
// sign-in token and no retry, and for a refused sign-in on that sign-in's token
// with its registration as the retry. The listener drops an older open's
// snapshots and takes no lock; a session's teardown opens the list again on the
// Api before the device goes; the refused sign-in is kept by a client limit
// refusal and forgotten by a sign-in that goes through and by a sign-out.
func TestManageDevicesHostWiring(t *testing.T) {
	source := SdkHostSource(t)
	open := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::OpenManageDevices(")
	ProvideRequireOrder(t, "OpenManageDevices", open, "manageDevicesGeneration_.fetch_add(1) + 1;",
		`PostWrite("open the device list"`)
	ProvideRequire(t, "OpenManageDevices", open, "std::scoped_lock lock(mutex_);", "OpenManageDevicesLocked(generation);")
	locked := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::OpenManageDevicesLocked(")
	ProvideRequireOrder(t, "OpenManageDevicesLocked", locked,
		"if (generation != manageDevicesGeneration_.load()) return;", "CloseManageDevicesVcLocked();")
	ProvideRequireOrder(t, "OpenManageDevicesLocked", locked,
		"if (!manageDevicesForSignIn_ && device_) {", "manageDevicesVc_ = device_->openManageDevicesViewController();")
	ProvideRequire(t, "OpenManageDevicesLocked", locked,
		"opened = OpenManageDevicesOnApiLocked(manageDevicesForSignIn_);",
		"ManageDevicesUpdate{urnet::ManageDevicesSnapshot{}, false}",
		"StartManageDevicesLocked(generation);")
	onApi := DefinitionBody(t, "SdkHost.cpp", source, "bool SdkHost::OpenManageDevicesOnApiLocked(")
	ProvideRequire(t, "OpenManageDevicesOnApiLocked", onApi,
		"byJwt = refusedSignIn_->byJwt;",
		"retry = [this] { RetryRefusedSignIn(); };",
		"urnet::newSignInManageDevicesViewController(*api_, byJwt, std::move(retry))",
		"api_->openManageDevicesViewController();")
	start := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::StartManageDevicesLocked(")
	listener := clientLimitBlock(t, "StartManageDevicesLocked", start, "addManageDevicesListener(", "manageDevicesVc_.start();")
	ProvideRequire(t, "the device list's listener", listener,
		"if (generation != manageDevicesGeneration_.load()) return;",
		"(*handler)(ManageDevicesUpdate{std::move(*snapshot), canManage});")
	requireNone(t, "the device list's listener", listener, "scoped_lock", "lock_guard", "unique_lock")
	ProvideRequireOrder(t, "StartManageDevicesLocked", start, "addManageDevicesListener(", "manageDevicesVc_.start();")
	closeVc := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::CloseManageDevicesVcLocked() {")
	ProvideRequire(t, "CloseManageDevicesVcLocked", closeVc,
		"manageDevicesSession_ == sessionGeneration_",
		"device_->closeManageDevicesViewController(manageDevicesVc_);",
		"manageDevicesVc_.close();")
	teardown := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::TeardownSessionLocked(")
	ProvideRequireOrder(t, "TeardownSessionLocked", teardown, "ReopenManageDevicesOffDeviceLocked();",
		SessionDeviceCloses)
	closeAll := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::CloseManageDevices() {")
	ProvideRequireOrder(t, "CloseManageDevices", closeAll, "manageDevicesGeneration_.fetch_add(1);",
		"CloseManageDevicesVcLocked();")

	register := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::RegisterNetworkClient(")
	ProvideRequireOrder(t, "RegisterNetworkClient", register,
		"refusedSignIn_ = RefusedSignIn{byJwt, signOutEpoch};", "complete(AuthResult{false, false, *token});")
	ProvideRequireOrder(t, "RegisterNetworkClient", register, "refusedSignIn_.reset();",
		"AuthResult r{true, false, \"\"};")
	retry := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::RetryRefusedSignIn() {")
	ProvideRequire(t, "RetryRefusedSignIn", retry, "RegisterNetworkClient(", "refused->byJwt,", "refused->epoch);")
	logout := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::Logout() {")
	ProvideRequireOrder(t, "Logout", logout, "refusedSignIn_.reset();", "loggedIn_.store(false, std::memory_order_release);")
}

// The window: the notice's Manage devices for a plan only a free slot lifts,
// the Settings row, the sheet in the single-sheet gate with its list closed
// when it closes, a refused sign-in's list (and, with it open, what a retry
// answered), and the sheet's calls into the host.
func TestManageDevicesWindowWiring(t *testing.T) {
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	ProvideRequire(t, "MainWindow's constructor", window,
		"clientLimitManage_.Content(LocBox(\"manage_devices\"));",
		"self->ShowManageDevicesSheet(false);",
		"actions.Children().Append(clientLimitManage_);")
	apply := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::ApplyClientLimitNotice() {")
	ProvideRequire(t, "ApplyClientLimitNotice", apply,
		"clientLimitManage_.Visibility(offersUpgrade ? Visibility::Collapsed : Visibility::Visible);")
	show := DefinitionBody(t, "MainWindow.xaml.cpp", window, "winrt::fire_and_forget MainWindow::ShowManageDevicesSheet(")
	ProvideRequireOrder(t, "ShowManageDevicesSheet", show, "if (sheetOpen_) co_return;", "self->sheetOpen_ = true;")
	ProvideRequireOrder(t, "ShowManageDevicesSheet", show, "urnw::ManageDevicesSheet::Create(", ".ShowAsync();")
	ProvideRequireOrder(t, "ShowManageDevicesSheet", show, ".ShowAsync();", "self->manageDevicesSheet_->Close();")
	ProvideRequireOrder(t, "ShowManageDevicesSheet", show, "self->manageDevicesSheet_->Close();", "self->sheetOpen_ = false;")
	offer := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OfferSignInManageDevices(")
	ProvideRequire(t, "OfferSignInManageDevices", offer,
		"urnw::clientlimit::SignInRefusalMessageKey(error)",
		"manageDevicesSheet_->SetMessage(",
		"if (key && Sdk().HasRefusedSignIn())",
		"ShowManageDevicesSheet(true, hstring{urnw::clientlimit::MessageText(key)});")
	auth := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::ApplyAuthState(")
	ProvideRequireOrder(t, "ApplyAuthState", auth, "login_->ShowErrorOnCurrentStep(error);", "OfferSignInManageDevices(error);")
	ProvideRequire(t, "ApplyAuthState", auth,
		"(manageDevicesSheet_->ForSignIn() ? loggedIn : state == urnw::AuthState::LoggedOut)",
		"manageDevicesSheet_->Dismiss();")

	settings := StripComments(ReadAppSource(t, "SettingsPage.cpp"))
	device := DefinitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::BuildDeviceSection(")
	ProvideRequire(t, "Settings' device section", device, "NavRow(card, Loc(\"manage_devices\"), unused);",
		"w_.ShowManageDevicesSheet(false);")

	sheet := StripComments(ReadAppSource(t, "ManageDevicesSheet.cpp"))
	ProvideRequire(t, "ManageDevicesSheet.cpp", sheet,
		"sdk_.OpenManageDevices(forSignIn_,",
		"self->sdk_.RefreshManageDevices();",
		"sdk_.RemoveManagedDevice(clientId);",
		"sdk_.CloseManageDevices();",
		"managedevices::StatusOf(snapshot_, canManage_)",
		"managedevices::TitleOf(device, text)",
		"managedevices::DetailOf(device, text)",
		"if (managedevices::Removable(device)) {",
		"self->sdk_.SearchManagedDevices(",
		"self->sdk_.FilterManagedDevices(filter);",
		"self->sdk_.LoadManagedDevices(after);",
		"{.key = device.clientId}",
		"Format(managedevices::kRemoveBodyKey, Widen(title))")
	confirm := DefinitionBody(t, "ManageDevicesSheet.cpp", sheet, "void ManageDevicesSheet::ConfirmRemove() {")
	ProvideRequireOrder(t, "ConfirmRemove", confirm, "CancelRemove();", "sdk_.RemoveManagedDevice(clientId);")
	// a removal is asked for first: the row's Remove only asks
	row := DefinitionBody(t, "ManageDevicesSheet.cpp", sheet, "sidecar::kit::Row ManageDevicesSheet::RowAt(size_t index) {")
	ask := clientLimitBlock(t, "RowAt", row, `row.end = sidecar::kit::End::Act({.label = Loc("remove"),`, "});")
	ProvideRequire(t, "the row's Remove", ask, "[weak = weak_from_this(), device]", "self->AskRemove(device);",
		".enabled = managedevices::StatusOf(snapshot_, canManage_).removeEnabled")
	if count := strings.Count(sheet, "RemoveManagedDevice("); count != 1 {
		t.Errorf("ManageDevicesSheet.cpp removes a device in %d places, want ConfirmRemove alone", count)
	}
}

// A network with too many clients to list them all: the sheet copies the sdk's
// NewestDevicesOnly and shows the line above the rows with it.
func TestManageDevicesNewestOnlyIsTheSdks(t *testing.T) {
	sheet := StripComments(ReadAppSource(t, "ManageDevicesSheet.cpp"))
	ProvideRequire(t, "PlainOf", DefinitionBody(t, "ManageDevicesSheet.cpp", sheet, "managedevices::Snapshot PlainOf("),
		"plain.newestDevicesOnly = snapshot.NewestDevicesOnly;")
	ProvideRequireOrder(t, "Build", DefinitionBody(t, "ManageDevicesSheet.cpp", sheet, "void ManageDevicesSheet::Build("),
		"newestOnlyText_ = MakeLine(Loc(managedevices::kNewestOnlyKey),", "rows_ = sidecar::kit::WindowedList::Make(")
	ProvideRequire(t, "Render", DefinitionBody(t, "ManageDevicesSheet.cpp", sheet, "void ManageDevicesSheet::Render() {"),
		"newestOnlyText_.Visibility(status.saysNewestOnly ? Visibility::Visible : Visibility::Collapsed);")
}
