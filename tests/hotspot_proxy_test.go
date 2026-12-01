// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// Settings > Hotspot proxy (App/HotspotProxyPresentation.h, HotspotProxySheet;
// sdk hotspot_proxy.go): the C++ spec, alone and against the generated sdk
// header, and the wiring of the service, SdkHost, the page, the sheet and the
// installer, read from the sources with comments stripped.

// The installer's firewall extension namespace (Package.wxs xmlns:fw).
const hotspotProxyFirewallNamespace = "http://wixtoolset.org/schemas/v4/wxs/firewall"

// Compile the hotspot proxy spec (app/tools/hotspot-proxy-tests.cpp,
// header-only). extra adds compiler arguments ahead of the source.
func buildHotspotProxyTests(t *testing.T, extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("hotspot proxy tests require a C++20 compiler: ", err)
	}
	root := repositoryRoot(t)
	program := filepath.Join(t.TempDir(), "hotspot-proxy-tests")
	arguments := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I" + filepath.Join(root, "app", "src", "App")}
	arguments = append(arguments, extra...)
	arguments = append(arguments, filepath.Join(root, "app", "tools", "hotspot-proxy-tests.cpp"), "-o", program)
	if output, err := exec.Command(compiler, arguments...).CombinedOutput(); err != nil {
		t.Fatalf("build hotspot proxy tests: %v\n%s", err, output)
	}
	return program
}

func runHotspotProxyTests(t *testing.T, program string) {
	t.Helper()
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("hotspot proxy: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The switch, the line for each error id, the addresses and the credentials,
// Copy connection details and its text, and New password, for no session, an
// older service, off, waiting for a hotspot, listening, a failed listen and a
// service out of reach.
func TestHotspotProxyPresentation(t *testing.T) {
	runHotspotProxyTests(t, buildHotspotProxyTests(t))
}

// The same spec on the generated header's urnet::HotspotProxyStatus, parsed
// through its json, with the mirrored error ids held to the header's. The
// header is git-ignored (URNETWORK_SDK_INCLUDE names a directory) and needs
// nlohmann/json, so a host without them skips this, and so does a copy from
// before the hotspot proxy.
func TestHotspotProxyPresentationAgainstSdkHeader(t *testing.T) {
	root := repositoryRoot(t)
	sdkDir := sdkHeaderDirWith(t, root, "struct HotspotProxyStatus {")
	if sdkDir == "" {
		t.Skip("no urnetwork_sdk.hpp with the hotspot proxy (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir, found := jsonIncludeDir(root)
	if !found {
		t.Skip("no nlohmann/json.hpp (set URNETWORK_JSON_INCLUDE)")
	}
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_HOTSPOT_PROXY_TESTS_SDK", "-isystem", sdkDir}
	if jsonDir != "" {
		extra = append(extra, "-isystem", jsonDir)
	}
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	runHotspotProxyTests(t, buildHotspotProxyTests(t, extra...))
}

// Every device that can serve the app's rpc runs a hotspot proxy from the
// moment it is made: a session's new device before its rpc listener, so a
// choice the app queued finds it at the first sync, and the provider-only
// device, which becomes the next session's and keeps its own across the
// handoff. The log upload's device never serves the rpc and runs none.
func TestHotspotProxyServiceWiring(t *testing.T) {
	source := tunnelControllerSource(t)
	start := definitionBody(t, "TunnelController.cpp", source,
		"proto::TunnelStatus TunnelController::StartLocked(")
	quitRequireSequence(t, "StartLocked", start,
		regexp.QuoteMeta("device_ = std::make_unique<urnet::DeviceLocal>(NewDeviceLocked("),
		regexp.QuoteMeta("device_->startHotspotProxy();"),
		regexp.QuoteMeta("device_->setRpcServer("))
	// a second start would replace the proxy a handed-off device brings
	if count := strings.Count(start, "startHotspotProxy()"); count != 1 {
		t.Errorf("StartLocked starts a hotspot proxy %d times, want once, for the device it makes", count)
	}
	provider := definitionBody(t, "TunnelController.cpp", source, "bool TunnelController::StartProvider(")
	// the steps after the device is made; the same-device branch above it
	// applies the policy and the mode to a device that has its proxy already
	quitRequireSequence(t, "StartProvider", provider,
		regexp.QuoteMeta("providerDevice_ = std::make_unique<urnet::DeviceLocal>("),
		regexp.QuoteMeta("providerDevice_->startHotspotProxy();"),
		regexp.QuoteMeta(`step = "provider transport policy";`))
	upload := definitionBody(t, "TunnelController.cpp", source,
		"TunnelController::LogUploadResult TunnelController::UploadLogs(")
	requireNone(t, "UploadLogs", upload, "startHotspotProxy(")
	if count := strings.Count(source, "startHotspotProxy()"); count != 2 {
		t.Errorf("TunnelController.cpp starts a hotspot proxy in %d places, want 2: "+
			"where a session's device and the provider-only device are made", count)
	}
}

// SdkHost cannot be built off Windows: the proxy's status reaches the page
// through the drawer's subscriptions, read through the device on each signal
// of its listener and once as the drawer subscribes, one read and its push at
// a time, and never after the drawer is cleared, which comes before the
// session's device is dropped; the switch and New password write on the write
// worker.
func TestHotspotProxySdkHostWiring(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	subscribe := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::SubscribeDrawer() {")
	quitRequireSequence(t, "SdkHost::SubscribeDrawer", subscribe,
		regexp.QuoteMeta("hotspotProxyFeedOpen_ = true;"),
		regexp.QuoteMeta("presentationSubs_.push_back(device_->addHotspotProxyStatusChangeListener("),
		regexp.QuoteMeta("[this] { PublishHotspotProxyStatus(); }"),
		`PublishHotspotProxyStatus\(\);\s*\}$`)

	publish := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::PublishHotspotProxyStatus() {")
	quitRequireSequence(t, "SdkHost::PublishHotspotProxyStatus", publish,
		regexp.QuoteMeta("std::scoped_lock lock(hotspotProxyMutex_);"),
		regexp.QuoteMeta("if (!hotspotProxyFeedOpen_ || !device_ || !onHotspotProxyStatus_) return;"),
		regexp.QuoteMeta(`ReadSdkList(loggedHotspotProxyStatus, "getHotspotProxyStatus",`),
		regexp.QuoteMeta("device_->getHotspotProxyStatus()"))
	// a queued choice fires the listener on the write worker, which holds mutex_
	quitForbid(t, "SdkHost::PublishHotspotProxyStatus", publish,
		"the write worker runs it holding mutex_, which is not recursive", "lock(mutex_)")

	clearDrawer := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::ClearDrawer(bool sessionEnding) {")
	quitRequireSequence(t, "SdkHost::ClearDrawer", clearDrawer,
		regexp.QuoteMeta("std::scoped_lock lock(hotspotProxyMutex_);"),
		regexp.QuoteMeta("hotspotProxyFeedOpen_ = false;"),
		regexp.QuoteMeta("if (sessionEnding && onHotspotProxyStatus_) onHotspotProxyStatus_(std::nullopt);"))
	closePresentation := definitionBody(t, "SdkHost.cpp", host,
		"void SdkHost::ClosePresentationLocked(bool sessionEnding) {")
	provideRequire(t, "SdkHost::ClosePresentationLocked", closePresentation, "ClearDrawer(sessionEnding);")
	teardown := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::TeardownSessionLocked(bool stopTunnel) {")
	quitRequireSequence(t, "SdkHost::TeardownSessionLocked", teardown,
		`ClosePresentationLocked\(\s*true\);`, regexp.QuoteMeta("device_.reset();"))

	posted := regexp.MustCompile(`^\{\s*PostWrite\(`)
	for signature, write := range map[string]string{
		"void SdkHost::SetHotspotProxyEnabled(":            "device_->setHotspotProxyEnabled(enabled);",
		"void SdkHost::RegenerateHotspotProxyCredentials(": "device_->regenerateHotspotProxyCredentials();",
	} {
		body := functionBody(host, signature)
		if body == "" {
			t.Errorf("%s is missing", signature)
			continue
		}
		if !posted.MatchString(body) {
			t.Errorf("%s does not hand its write to the write worker first", signature)
		}
		quitRequireSequence(t, signature, body,
			regexp.QuoteMeta("std::scoped_lock lock(mutex_);"), regexp.QuoteMeta("if (!device_) return;"),
			regexp.QuoteMeta(write))
	}

	header := stripComments(readAppSource(t, "SdkHost.h"))
	provideRequire(t, "SdkHost.h", header,
		"std::function<void(std::optional<urnet::HotspotProxyStatus>)>;",
		"void SetHotspotProxyStatusHandler(HotspotProxyStatusHandler h) {",
		"HotspotProxyStatusHandler onHotspotProxyStatus_;",
		"std::mutex hotspotProxyMutex_;",
		"bool hotspotProxyFeedOpen_ = false;",
		"void SetHotspotProxyEnabled(bool enabled);",
		"void RegenerateHotspotProxyCredentials();",
		"void PublishHotspotProxyStatus();")
}

// The page keeps the last status for the sheet that opens on it and hands each
// push to the sheet that shows; the row sits above the cloud proxies, as on
// android; the sheet draws the view and writes only through SdkHost, and its
// copies stay out of Clipboard History. Every string it shows is the store's,
// in the computer's wording.
func TestHotspotProxySettingsWiring(t *testing.T) {
	root := repositoryRoot(t)

	page := stripComments(readAppSource(t, "SettingsPage.cpp"))
	constructor := definitionBody(t, "SettingsPage.cpp", page, "SettingsPage::SettingsPage(")
	quitRequireSequence(t, "the hotspot proxy's push", constructor,
		regexp.QuoteMeta("Sdk().SetHotspotProxyStatusHandler("),
		regexp.QuoteMeta("queue.TryEnqueue("),
		regexp.QuoteMeta("self->settings().ApplyHotspotProxyStatus(status);"))
	connections := definitionBody(t, "SettingsPage.cpp", page,
		"void SettingsPage::BuildConnectionsSection(")
	quitRequireSequence(t, "SettingsPage::BuildConnectionsSection", connections,
		regexp.QuoteMeta(`kit::MakePaneTwoLineRowButton(Loc("hotspot_proxy"), Loc("hotspot_proxy_row_note"));`),
		regexp.QuoteMeta("ShowHotspotProxySheet();"),
		regexp.QuoteMeta(`Loc("use_wireguard_socks_https_proxy")`))
	show := definitionBody(t, "SettingsPage.cpp", page,
		"winrt::fire_and_forget SettingsPage::ShowHotspotProxySheet() {")
	quitRequireSequence(t, "SettingsPage::ShowHotspotProxySheet", show,
		regexp.QuoteMeta("if (w_.sheetOpen()) co_return;"),
		regexp.QuoteMeta("urnw::HotspotProxySheet::Create(self->Content().XamlRoot(), Sdk(), hotspotProxyStatus_);"),
		regexp.QuoteMeta("hotspotProxySheet_.reset();"))
	apply := definitionBody(t, "SettingsPage.cpp", page, "void SettingsPage::ApplyHotspotProxyStatus(")
	quitRequireSequence(t, "SettingsPage::ApplyHotspotProxyStatus", apply,
		regexp.QuoteMeta("hotspotProxyStatus_ = status;"),
		regexp.QuoteMeta("if (hotspotProxySheet_) hotspotProxySheet_->Apply(hotspotProxyStatus_);"))
	reset := definitionBody(t, "SettingsPage.cpp", page, "void SettingsPage::ResetForSignOut() {")
	provideRequire(t, "SettingsPage::ResetForSignOut", reset, "ApplyHotspotProxyStatus(std::nullopt);")

	sheet := stripComments(readAppSource(t, "HotspotProxySheet.cpp"))
	draw := definitionBody(t, "HotspotProxySheet.cpp", sheet, "void HotspotProxySheet::Apply(")
	quitRequireSequence(t, "HotspotProxySheet::Apply", draw,
		regexp.QuoteMeta("view_ = hotspotproxy::ViewFor(status);"),
		regexp.QuoteMeta("applying_ = true;"),
		regexp.QuoteMeta("shareToggle_.IsOn(view_.switchOn);"),
		regexp.QuoteMeta("applying_ = false;"),
		regexp.QuoteMeta("shareToggle_.IsEnabled(view_.switchEnabled);"),
		regexp.QuoteMeta("hotspotproxy::LineKey(view_.line)"),
		regexp.QuoteMeta("hotspotproxy::LineIsError(view_.line)"),
		regexp.QuoteMeta("detailsPanel_.Visibility(Shown(view_.detailsShown));"),
		regexp.QuoteMeta(`AddAddressRow(Loc("hotspot_proxy_http"), endpoint.http);`),
		regexp.QuoteMeta(`AddAddressRow(Loc("hotspot_proxy_socks"), endpoint.socks);`),
		regexp.QuoteMeta("credentialsPanel_.Visibility(Shown(view_.credentialsShown));"),
		regexp.QuoteMeta("copyDetailsButton_.Visibility(Shown(view_.copyDetailsShown));"),
		regexp.QuoteMeta("newPasswordButton_.IsEnabled(view_.newPasswordEnabled);"))
	requireNone(t, "HotspotProxySheet::Apply", draw, "sdk_.", "Sdk()")
	toggled := definitionBody(t, "HotspotProxySheet.cpp", sheet, "void HotspotProxySheet::OnToggled() {")
	quitRequireSequence(t, "HotspotProxySheet::OnToggled", toggled,
		regexp.QuoteMeta("if (applying_) return;"),
		regexp.QuoteMeta("sdk_.SetHotspotProxyEnabled(shareToggle_.IsOn());"))
	newPassword := definitionBody(t, "HotspotProxySheet.cpp", sheet, "void HotspotProxySheet::OnNewPassword() {")
	quitRequireSequence(t, "HotspotProxySheet::OnNewPassword", newPassword,
		regexp.QuoteMeta("if (!view_.newPasswordEnabled) return;"),
		regexp.QuoteMeta("sdk_.RegenerateHotspotProxyCredentials();"))
	copyBody := definitionBody(t, "HotspotProxySheet.cpp", sheet,
		"void HotspotProxySheet::Copy(std::string const& text) {")
	quitRequireSequence(t, "HotspotProxySheet::Copy", copyBody,
		regexp.QuoteMeta("options.IsAllowedInHistory(false);"),
		regexp.QuoteMeta("options.IsRoamable(false);"),
		regexp.QuoteMeta("Clipboard::SetContentWithOptions(package, options)"),
		regexp.QuoteMeta("ShowCopied(true);"))
	quitForbid(t, "HotspotProxySheet::Copy", copyBody,
		"the credentials would enter Clipboard History and the cloud clipboard", "Clipboard::SetContent(")
	provideRequire(t, "HotspotProxySheet.cpp", sheet,
		`MakeSheet(root, Loc("hotspot_proxy"));`,
		`Row(form, Loc("hotspot_proxy_share"), hstring{}, shareToggle_);`,
		`Supporting(form, Loc("hotspot_proxy_description_computer"));`,
		`Loc("hotspot_proxy_username"), Loc("copy")`,
		`Loc("password_label"), Loc("copy")`,
		`Loc("hotspot_proxy_copy_details")`,
		`Loc("hotspot_proxy_new_password")`,
		`Supporting(detailsPanel_, Loc("hotspot_proxy_new_password_note"));`,
		`Loc("copied")`)

	project := readAppSource(t, "App.vcxproj")
	for _, item := range []string{`<ClCompile Include="HotspotProxySheet.cpp" />`,
		`<ClInclude Include="HotspotProxySheet.h" />`, `<ClInclude Include="HotspotProxyPresentation.h" />`} {
		if !strings.Contains(project, item) {
			t.Errorf("App.vcxproj does not list %s", item)
		}
	}

	// the strings, as the store words them for a computer
	for key, want := range map[string]string{
		"hotspot_proxy":                              "Hotspot proxy",
		"hotspot_proxy_row_note":                     "Share URnetwork with the devices on your hotspot.",
		"hotspot_proxy_share":                        "Share with hotspot devices",
		"hotspot_proxy_waiting_for_computer_hotspot": "Turn on a hotspot or Internet sharing on this computer to start sharing.",
		"hotspot_proxy_connect_to_share":             "Connect URnetwork to start sharing.",
		"hotspot_proxy_listen_failed":                "The proxy could not start on your hotspot. Another app may be using its ports.",
		"hotspot_proxy_new_password_note":            "A new password disconnects the devices using the old one.",
	} {
		if got := reswValue(t, root, "en", key); got != want {
			t.Errorf("en resw %s = %q, want %q", key, got, want)
		}
	}
}

// Windows Defender Firewall drops unsolicited inbound connections to the
// service without a rule, so the MSI allows the two proxy ports to
// urnetworkd.exe from the local subnet on every profile, and nothing more: a
// failure to add them never fails the install.
func TestHotspotProxyFirewallRules(t *testing.T) {
	root := repositoryRoot(t)
	packageXML := parseXML(t, filepath.Join(root, "app", "installer", "Package.wxs"))
	serviceExe := findByID(packageXML.descendants(wixNamespace, "Component"), "ServiceExe")
	if serviceExe == nil {
		t.Fatal("Package.wxs has no ServiceExe component")
	}
	exceptions := serviceExe.children(hotspotProxyFirewallNamespace, "FirewallException")
	ports := map[string]bool{}
	for _, exception := range exceptions {
		value := func(name string) string {
			got, _ := exception.attribute(name)
			return got
		}
		port := value("Port")
		ports[port] = true
		for name, want := range map[string]string{
			"File":          "urnetworkdExe",
			"Protocol":      "tcp",
			"Scope":         "localSubnet",
			"Profile":       "all",
			"IgnoreFailure": "yes",
		} {
			if got := value(name); got != want {
				t.Errorf("the firewall exception for port %s has %s=%q, want %q", port, name, got, want)
			}
		}
		if value("Name") == "" {
			t.Errorf("the firewall exception for port %s has no Name", port)
		}
		for _, name := range []string{"Outbound", "Program", "RemoteAddress", "EdgeTraversal"} {
			if _, ok := exception.attribute(name); ok {
				t.Errorf("the firewall exception for port %s sets %s: an inbound allow to the service only", port, name)
			}
		}
	}
	if len(exceptions) != 2 || !ports["8080"] || !ports["1080"] {
		t.Errorf("ServiceExe has firewall exceptions for ports %v, want exactly 8080 and 1080 "+
			"(the sdk's hotspot proxy ports)", ports)
	}
	if all := packageXML.descendants(hotspotProxyFirewallNamespace, "FirewallException"); len(all) != len(exceptions) {
		t.Errorf("Package.wxs has %d firewall exceptions, %d of them outside ServiceExe", len(all), len(all)-len(exceptions))
	}
	project, err := os.ReadFile(filepath.Join(root, "app", "installer", "Installer.wixproj"))
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(string(project), `<PackageReference Include="WixToolset.Firewall.wixext"`) {
		t.Error("Installer.wixproj does not reference the WiX firewall extension the exceptions need")
	}
}
