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
// sdk hotspot_proxy.go, PROXY-DEVICES.md): the C++ spec, alone and against the
// generated sdk header, and the wiring of the service, SdkHost and its
// ProxyViewController, the page, the sheet with its devices and their pages,
// the join notification and the installer, read from the sources with comments
// stripped.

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
// service out of reach; the device sections (the count and its full form, the
// rows and their rate, how long each has been connected, Data usage, Blocked
// devices, the notify switch, what can act when); a device's pages, where only
// the confirmation disconnects; and the join notification, once per join.
func TestHotspotProxyPresentation(t *testing.T) {
	runHotspotProxyTests(t, buildHotspotProxyTests(t))
}

// The same spec on the generated header's urnet:: structs, parsed through their
// json, with the mirrored ids held to the header's, and the calls SdkHost.cpp
// makes on the sheet's ProxyViewController and the session's device compiled
// against the header (SdkHostCalls; SdkHost cannot be built off Windows). The
// header is git-ignored (URNETWORK_SDK_INCLUDE names a directory) and needs
// nlohmann/json, so a host without them skips this, and so does a copy from
// before the proxy's devices.
func TestHotspotProxyPresentationAgainstSdkHeader(t *testing.T) {
	root := repositoryRoot(t)
	sdkDir := sdkHeaderDirWith(t, root, "class ProxyViewController final")
	if sdkDir == "" {
		t.Skip("no urnetwork_sdk.hpp with the hotspot proxy's devices (set URNETWORK_SDK_INCLUDE)")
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

// SdkHost cannot be built off Windows. The sheet's ProxyViewController is
// opened on the opener's worker under mutex_, only while the sheet shows and
// the window presents with a session, again by SubscribeDrawer for a session
// or a window that comes back under the sheet, and closed by
// ClosePresentationLocked before a teardown drops the device, which tells a
// sheet still showing that there is no session. Its first snapshot is pushed
// at the open and each change after through its listener, one read and push at
// a time, a read of a closed controller dropped; the opener stops with the
// other workers. The device's own status feed is gone: the sheet reads only the
// controller, and every write goes through it on the write worker, never under
// mutex_.
func TestHotspotProxySdkHostWiring(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	// the controller is the sheet's one source and its one writer
	requireNone(t, "SdkHost.cpp", host,
		"addHotspotProxyStatusChangeListener(", "getHotspotProxyStatus(", "setHotspotProxyEnabled(",
		"regenerateHotspotProxyCredentials(", "setHotspotProxyNotifyOnJoin(", "disconnectHotspotProxyDevice(",
		"allowHotspotProxyDevice(", "setHotspotProxyDeviceLabel(", "getHotspotProxyDevices(",
		"PublishHotspotProxyStatus", "hotspotProxyFeedOpen_")

	shown := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::SetProxyDevicesShown(bool shown) {")
	quitRequireSequence(t, "SdkHost::SetProxyDevicesShown", shown,
		regexp.QuoteMeta("proxyDevicesShown_.store(shown);"),
		regexp.QuoteMeta("if (!shown) TakeProxyDevicesLink();"),
		regexp.QuoteMeta("proxyDevicesOpener_.Request();"))
	// a link waits for the controller, which the opener hands it to
	quitRequireSequence(t, "SdkHost::OpenHotspotProxyLink",
		definitionBody(t, "SdkHost.cpp", host, "void SdkHost::OpenHotspotProxyLink(const std::string& link) {"),
		regexp.QuoteMeta("std::scoped_lock lock(proxyDevicesLinkMutex_);"),
		regexp.QuoteMeta("proxyDevicesLink_ = link;"),
		regexp.QuoteMeta("proxyDevicesOpener_.Request();"))
	// Windows' answer for the app's toasts, to the controller, which decides
	quitRequireSequence(t, "SdkHost::ReportHotspotProxyNotificationsAllowed",
		definitionBody(t, "SdkHost.cpp", host, "void SdkHost::ReportHotspotProxyNotificationsAllowed() {"),
		regexp.QuoteMeta("const bool allowed = ReengageNotificationsPermitted();"),
		regexp.QuoteMeta("PostProxyWrite("),
		regexp.QuoteMeta("controller.setSystemNotificationsAllowed(allowed);"))
	quitForbid(t, "SdkHost::SetProxyDevicesShown", shown,
		"the UI thread calls it, and a bring-up holds mutex_ for seconds", "mutex_")

	apply := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::ApplyProxyDevicesShownOnWorker() {")
	quitRequireSequence(t, "SdkHost::ApplyProxyDevicesShownOnWorker", apply,
		regexp.QuoteMeta("std::scoped_lock lock(mutex_);"),
		regexp.QuoteMeta("if (proxyDevicesShown_.load() && presentationActive_ && device_) {"),
		regexp.QuoteMeta("OpenProxyDevicesLocked();"),
		`CloseProxyDevicesLocked\(\s*!device_\);`)

	open := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::OpenProxyDevicesLocked() {")
	quitRequireSequence(t, "SdkHost::OpenProxyDevicesLocked", open,
		regexp.QuoteMeta("if (!device_) return;"),
		regexp.QuoteMeta("const bool notificationsAllowed = ReengageNotificationsPermitted();"),
		regexp.QuoteMeta("const std::string link = TakeProxyDevicesLink();"),
		regexp.QuoteMeta("if (const auto open = ProxyController()) {"),
		regexp.QuoteMeta("open->setSystemNotificationsAllowed(notificationsAllowed);"),
		regexp.QuoteMeta("if (!link.empty()) open->openLink(link);"),
		regexp.QuoteMeta("PublishProxyDevices(*open, proxyDevicesGeneration_.load());"),
		regexp.QuoteMeta("const std::uint64_t generation = proxyDevicesGeneration_.fetch_add(1) + 1;"),
		regexp.QuoteMeta("std::make_shared<urnet::ProxyViewController>(device_->openProxyViewController());"),
		regexp.QuoteMeta("proxyVc_ = controller;"),
		regexp.QuoteMeta("proxyDevicesSub_ = controller->addProxyDevicesListener([this, weak, generation] {"),
		regexp.QuoteMeta("if (auto live = weak.lock()) PublishProxyDevices(*live, generation);"),
		regexp.QuoteMeta("controller->start();"),
		regexp.QuoteMeta("controller->setSystemNotificationsAllowed(notificationsAllowed);"),
		regexp.QuoteMeta("if (!link.empty()) controller->openLink(link);"),
		regexp.QuoteMeta("PublishProxyDevices(*controller, generation);"))

	closeBody := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::CloseProxyDevicesLocked(bool noSession) {")
	quitRequireSequence(t, "SdkHost::CloseProxyDevicesLocked", closeBody,
		regexp.QuoteMeta("proxyDevicesGeneration_.fetch_add(1);"),
		regexp.QuoteMeta("proxyDevicesSub_.reset();"),
		regexp.QuoteMeta("std::scoped_lock lock(drawerMutex_);"),
		regexp.QuoteMeta("proxyVc_.reset();"),
		regexp.QuoteMeta("if (controller && device_ && service_.IsConnected()) {"),
		regexp.QuoteMeta("device_->closeProxyViewController(*controller);"),
		regexp.QuoteMeta("if (!noSession || !proxyDevicesShown_.load()) return;"),
		regexp.QuoteMeta("std::scoped_lock publishLock(proxyDevicesPublishMutex_);"),
		regexp.QuoteMeta("if (onProxyDevices_) onProxyDevices_(std::nullopt);"))

	publish := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::PublishProxyDevices(")
	quitRequireSequence(t, "SdkHost::PublishProxyDevices", publish,
		regexp.QuoteMeta("std::scoped_lock publishLock(proxyDevicesPublishMutex_);"),
		regexp.QuoteMeta("if (generation != proxyDevicesGeneration_.load()) return;"),
		regexp.QuoteMeta("if (auto status = controller.getStatus()) snapshot.status = std::move(*status);"),
		regexp.QuoteMeta("snapshot.devices.connected = controller.getDevices();"),
		regexp.QuoteMeta("snapshot.devices.blocked = controller.getBlockedDevices();"),
		regexp.QuoteMeta("snapshot.devices.total_bytes_up = controller.getTotalBytesUp();"),
		regexp.QuoteMeta("snapshot.devices.total_bytes_down = controller.getTotalBytesDown();"),
		regexp.QuoteMeta("snapshot.devices.max_device_count = controller.getMaxDeviceCount();"),
		regexp.QuoteMeta("snapshot.devices.notify_on_join = controller.getNotifyOnJoin();"),
		regexp.QuoteMeta("snapshot.focusDeviceId = controller.getFocusDeviceId();"),
		regexp.QuoteMeta("snapshot.notificationsBlocked = controller.getNotificationsBlocked();"),
		regexp.QuoteMeta("if (onProxyDevices_) onProxyDevices_(std::move(snapshot));"))
	// read at the start and again after the read: a controller closed meanwhile
	// pushes nothing
	if count := strings.Count(publish, "if (generation != proxyDevicesGeneration_.load()) return;"); count != 2 {
		t.Errorf("SdkHost::PublishProxyDevices checks the generation %d times, want 2: before and after its read", count)
	}
	quitForbid(t, "SdkHost::PublishProxyDevices", publish,
		"it runs on the controller's thread, and from inside an open that holds mutex_", "lock(mutex_)")

	// the drawer reopens it under a sheet that still shows; the presentation's
	// close closes it before a teardown drops the device
	subscribe := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::SubscribeDrawer() {")
	provideRequire(t, "SdkHost::SubscribeDrawer", subscribe,
		"if (proxyDevicesShown_.load()) OpenProxyDevicesLocked();")
	closePresentation := definitionBody(t, "SdkHost.cpp", host,
		"void SdkHost::ClosePresentationLocked(bool sessionEnding) {")
	quitRequireSequence(t, "SdkHost::ClosePresentationLocked", closePresentation,
		regexp.QuoteMeta("CloseDnsLookupsLocked();"),
		`CloseProxyDevicesLocked\(\s*sessionEnding \|\| !device_\);`)
	teardown := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::TeardownSessionLocked(bool stopTunnel) {")
	quitRequireSequence(t, "SdkHost::TeardownSessionLocked", teardown,
		`ClosePresentationLocked\(\s*true\);`, regexp.QuoteMeta("device_.reset();"))
	// stopped above mutex_ with the other workers whose job takes it
	for _, signature := range []string{"SdkHost::~SdkHost() {", "void SdkHost::QuitInOrder("} {
		quitRequireSequence(t, signature, definitionBody(t, "SdkHost.cpp", host, signature),
			regexp.QuoteMeta("proxyDevicesOpener_.Stop();"), regexp.QuoteMeta("writer_.Stop();"))
	}

	// every write: on the write worker, through a reference to the controller,
	// never under mutex_, which a bring-up holds
	write := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::PostProxyWrite(")
	quitRequireSequence(t, "SdkHost::PostProxyWrite", write,
		regexp.QuoteMeta("PostWrite(what, [this, what, write = std::move(write)] {"),
		regexp.QuoteMeta("const auto controller = ProxyController();"),
		regexp.QuoteMeta("if (!controller) {"),
		regexp.QuoteMeta("write(*controller);"))
	quitForbid(t, "SdkHost::PostProxyWrite", write, "a write must not wait on a bring-up", "lock(mutex_)")
	for signature, call := range map[string]string{
		"void SdkHost::SetHotspotProxyEnabled(":            "controller.setEnabled(enabled);",
		"void SdkHost::RegenerateHotspotProxyCredentials(": "controller.regenerateCredentials();",
		"void SdkHost::SetHotspotProxyNotifyOnJoin(":       "controller.setNotifyOnJoin(notifyOnJoin);",
		"void SdkHost::DisconnectHotspotProxyDevice(":      "controller.disconnectDevice(deviceId);",
		"void SdkHost::AllowHotspotProxyDevice(":           "controller.allowDevice(deviceId);",
		"void SdkHost::SetHotspotProxyDeviceLabel(":        "controller.setDeviceLabel(deviceId, label);",
		"void SdkHost::SetHotspotProxyFocusDeviceId(":      "controller.setFocusDeviceId(deviceId);",
	} {
		body := functionBody(host, signature)
		if body == "" {
			t.Errorf("%s is missing", signature)
			continue
		}
		quitRequireSequence(t, signature, body, regexp.QuoteMeta("PostProxyWrite("), regexp.QuoteMeta(call))
		quitForbid(t, signature, body, "a write runs on the write worker", "lock(mutex_)")
	}

	header := stripComments(readAppSource(t, "SdkHost.h"))
	provideRequire(t, "SdkHost.h", header,
		"urnet::HotspotProxyStatus status;",
		"urnet::HotspotProxyDevices devices;",
		"using ProxyDevicesHandler = std::function<void(std::optional<ProxyDevicesSnapshot>)>;",
		"void SetProxyDevicesHandler(ProxyDevicesHandler h) { onProxyDevices_ = std::move(h); }",
		"void SetProxyDevicesShown(bool shown);",
		"std::atomic<bool> proxyDevicesShown_{false};",
		"std::shared_ptr<urnet::ProxyViewController> proxyVc_;",
		"std::mutex proxyDevicesPublishMutex_;",
		"CoalescedWorker proxyDevicesOpener_{[this] { ApplyProxyDevicesShownOnWorker(); }};",
		"void SetHotspotProxyEnabled(bool enabled);",
		"void RegenerateHotspotProxyCredentials();",
		"void SetHotspotProxyNotifyOnJoin(bool notifyOnJoin);",
		"void DisconnectHotspotProxyDevice(const std::string& deviceId);",
		"void AllowHotspotProxyDevice(const std::string& deviceId);",
		"void SetHotspotProxyDeviceLabel(const std::string& deviceId, const std::string& label);",
		"void SetHotspotProxyFocusDeviceId(const std::string& deviceId);",
		"void OpenHotspotProxyLink(const std::string& link);",
		"void ReportHotspotProxyNotificationsAllowed();",
		"std::string focusDeviceId;",
		"bool notificationsBlocked = false;")
	requireNone(t, "SdkHost.h", header, "HotspotProxyStatusHandler", "hotspotProxyFeedOpen_",
		"PublishHotspotProxyStatus")
}

// The join notification (sdk PROXY-DEVICES.md: on Windows the app posts it).
// One listener per session, registered on the session's device with its other
// functional listeners, so it follows joins while the window is hidden; each
// event goes through the session's JoinNotices under a leaf lock, dropped for a
// session that ended or was replaced, so a join is posted once. The app posts a
// tray notification for each, window or not, with the two strings and the
// device's name filtered as external text, and its click opens the window.
func TestHotspotProxyJoinNotificationWiring(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	if count := strings.Count(host, "addHotspotProxyDeviceEventListener("); count != 1 {
		t.Errorf("SdkHost.cpp registers %d hotspot proxy device event listeners, want 1: one per session, "+
			"or a join is posted twice", count)
	}
	bootstrap := definitionBody(t, "SdkHost.cpp", host, "bool SdkHost::BootstrapSession(")
	quitRequireSequence(t, "SdkHost::BootstrapSession", bootstrap,
		regexp.QuoteMeta("BeginProxyDeviceEvents(generation);"),
		regexp.QuoteMeta("subs_.push_back(device_->addHotspotProxyDeviceEventListener("),
		regexp.QuoteMeta("[this, generation](std::optional<urnet::HotspotProxyDeviceEvent> event) {"),
		regexp.QuoteMeta("if (event) NoteProxyDeviceEvent(generation, *event);"))
	requireNone(t, "SdkHost.cpp", host, "presentationSubs_.push_back(device_->addHotspotProxyDeviceEventListener(")

	note := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::NoteProxyDeviceEvent(")
	quitRequireSequence(t, "SdkHost::NoteProxyDeviceEvent", note,
		regexp.QuoteMeta("std::scoped_lock lock(proxyDeviceEventMutex_);"),
		regexp.QuoteMeta("if (generation == 0 || generation != proxyDeviceEventGeneration_) return;"),
		regexp.QuoteMeta("std::optional<hotspotproxy::JoinNotice> notice = proxyDeviceJoins_.Take(event);"),
		regexp.QuoteMeta("if (!notice) return;"),
		regexp.QuoteMeta("if (onProxyDeviceJoined_) onProxyDeviceJoined_(std::move(*notice));"))
	quitForbid(t, "SdkHost::NoteProxyDeviceEvent", note,
		"the listener runs on an sdk thread while a bring-up holds mutex_", "lock(mutex_)")
	begin := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::BeginProxyDeviceEvents(")
	provideRequire(t, "SdkHost::BeginProxyDeviceEvents", begin,
		"proxyDeviceEventGeneration_ = generation;", "proxyDeviceJoins_.Reset();")
	end := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::EndProxyDeviceEvents() {")
	provideRequire(t, "SdkHost::EndProxyDeviceEvents", end,
		"proxyDeviceEventGeneration_ = 0;", "proxyDeviceJoins_.Reset();")
	teardown := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::TeardownSessionLocked(bool stopTunnel) {")
	quitRequireSequence(t, "SdkHost::TeardownSessionLocked", teardown,
		regexp.QuoteMeta("EndProxyDeviceEvents();"), regexp.QuoteMeta("device_.reset();"))

	app := appControllerSource(t)
	start := definitionBody(t, "AppController.cpp", app, "void AppController::Start() {")
	quitRequireSequence(t, "AppController::Start", start,
		regexp.QuoteMeta("sdk_.SetProxyDeviceJoinedHandler([this](hotspotproxy::JoinNotice notice) {"),
		regexp.QuoteMeta("OnUi([this, notice = std::move(notice)] { OnProxyDeviceJoined(notice); });"))
	// one route for the link: a protocol activation's (the router, after the
	// auth gate and before the sdk's hosts) and the notification's click
	provideRequire(t, "AppController::Start", start,
		"OpenHotspotProxyLink(proxyJoinLink_.empty() ? std::string(urnet::HotspotProxyDevicesLink) : proxyJoinLink_);")
	deepLink := definitionBody(t, "AppController.cpp", app, "void AppController::HandleDeepLink(const std::string& url) {")
	quitRequireSequence(t, "AppController::HandleDeepLink", deepLink,
		regexp.QuoteMeta("if (authlink::IsAuthHost(url)) {"),
		regexp.QuoteMeta("ShowWindow(nullptr);"),
		regexp.QuoteMeta("if (OpenHotspotProxyLink(url)) return;"),
		regexp.QuoteMeta("sdk_.HandleDeepLink(url);"))
	quitRequireSequence(t, "AppController::OpenHotspotProxyLink",
		definitionBody(t, "AppController.cpp", app, "bool AppController::OpenHotspotProxyLink(const std::string& link) {"),
		regexp.QuoteMeta("hotspotProxyLink = urnet::parseHotspotProxyDevicesLink(link).has_value();"),
		regexp.QuoteMeta("if (!hotspotProxyLink) return false;"),
		regexp.QuoteMeta("OpenHotspotProxySheet(link);"),
		regexp.QuoteMeta("return true;"))
	if count := strings.Count(app, "OpenHotspotProxyLink("); count != 3 {
		t.Errorf("AppController.cpp names OpenHotspotProxyLink %d times, want 3: the router's call, the click's and the definition", count)
	}
	// the window, on Settings, with the sheet shown once the window's content
	// has a XamlRoot, and the link handed to the sheet's controller
	quitRequireSequence(t, "AppController::OpenHotspotProxySheet",
		definitionBody(t, "AppController.cpp", app, "void AppController::OpenHotspotProxySheet(const std::string& link) {"),
		regexp.QuoteMeta("ShowWindow(nullptr);"),
		regexp.QuoteMeta("self->OpenHotspotProxySheet(link);"))
	window := stripComments(readAppSource(t, "MainWindow.xaml.cpp"))
	openSheet := definitionBody(t, "MainWindow.xaml.cpp", window,
		"void MainWindow::OpenHotspotProxySheet(std::string const& link) {")
	quitRequireSequence(t, "MainWindow::OpenHotspotProxySheet", openSheet,
		regexp.QuoteMeta("if (!Sdk().IsLoggedIn() || previewUi_) return;"),
		regexp.QuoteMeta("HomeNav().SelectedItem(SettingsNavItem());"),
		regexp.QuoteMeta("if (content && !content.XamlRoot()) {"),
		regexp.QuoteMeta("content.Loaded("),
		regexp.QuoteMeta("element.Loaded(*loaded);"),
		regexp.QuoteMeta("self->settings().OpenHotspotProxySheet(link);"),
		`(?m)^\s+settings\(\)\.OpenHotspotProxySheet\(link\);`)
	page := stripComments(readAppSource(t, "SettingsPage.cpp"))
	quitRequireSequence(t, "SettingsPage::OpenHotspotProxySheet",
		definitionBody(t, "SettingsPage.cpp", page, "void SettingsPage::OpenHotspotProxySheet(std::string const& link) {"),
		regexp.QuoteMeta("if (w_.sheetOpen() && !hotspotProxySheet_) return;"),
		regexp.QuoteMeta("Sdk().OpenHotspotProxyLink(link);"),
		regexp.QuoteMeta("if (!hotspotProxySheet_) ShowHotspotProxySheet();"))
	// back at the front, the sheet's controller hears Windows' answer again
	provideRequire(t, "AppController::ShowWindowImpl",
		definitionBody(t, "AppController.cpp", app, "void AppController::ShowWindowImpl("),
		"if (windowFocused_) sdk_.ReportHotspotProxyNotificationsAllowed();")
	// the notification is the sdk's to decide: exactly a join whose notify is
	// true, never from rejoin or the setting here
	for _, name := range []string{"AppController.cpp", "SdkHost.cpp", "HotspotProxyPresentation.h"} {
		requireNone(t, name, stripComments(readAppSource(t, name)), ".rejoin")
	}
	noticeFor := functionBody(stripComments(readAppSource(t, "HotspotProxyPresentation.h")),
		"std::optional<JoinNotice> JoinNoticeFor(const Event& event)")
	provideRequire(t, "hotspotproxy::JoinNoticeFor", noticeFor,
		"event.event_type != kDeviceEventJoined || !event.notify")
	requireNone(t, "hotspotproxy::JoinNoticeFor", noticeFor, "rejoin", "notify_on_join")
	joined := definitionBody(t, "AppController.cpp", app, "void AppController::OnProxyDeviceJoined(")
	quitRequireSequence(t, "AppController::OnProxyDeviceJoined", joined,
		regexp.QuoteMeta(`Format("hotspot_proxy_device_joined_body",`),
		regexp.QuoteMeta("Widen(kit::SanitizeExternalDisplayText(notice.name))"),
		regexp.QuoteMeta("proxyJoinLink_ = notice.link;"),
		regexp.QuoteMeta(`tray_.ShowBalloon(Localized("hotspot_proxy_device_joined_title"), body, kBalloonHotspotProxyDeviceJoined);`))
	// posted whether the window shows or not, as a phone posts it
	requireNone(t, "AppController::OnProxyDeviceJoined", joined, "InBackground()", "windowVisible_")
	// the tray's notifications each open what their own tag names
	tags := map[string]string{}
	for _, match := range regexp.MustCompile(`constexpr int (kBalloon\w+) = (\d+);`).FindAllStringSubmatch(app, -1) {
		if other, ok := tags[match[2]]; ok {
			t.Errorf("%s and %s share the balloon tag %s", other, match[1], match[2])
		}
		tags[match[2]] = match[1]
	}
	if tags["6"] != "kBalloonHotspotProxyDeviceJoined" {
		t.Errorf("the join notification's balloon tag is not its own: %v", tags)
	}
}

// The page hands each of the controller's snapshots to the sheet that shows and
// keeps none: it opens the controller once it holds the sheet, so the first
// snapshot finds it, and closes it as the sheet goes. The row sits above the
// cloud proxies, as on android. The sheet draws the view and the device
// sections and writes only through SdkHost; a row opens its device's page, the
// page's Disconnect asks first, and only the confirmation's answer disconnects;
// the switches write only the owner's own change; the copies stay out of
// Clipboard History. Every string it shows is the store's, in the computer's
// wording.
func TestHotspotProxySettingsWiring(t *testing.T) {
	root := repositoryRoot(t)

	page := stripComments(readAppSource(t, "SettingsPage.cpp"))
	constructor := definitionBody(t, "SettingsPage.cpp", page, "SettingsPage::SettingsPage(")
	quitRequireSequence(t, "the hotspot proxy sheet's push", constructor,
		regexp.QuoteMeta("Sdk().SetProxyDevicesHandler("),
		regexp.QuoteMeta("queue.TryEnqueue("),
		regexp.QuoteMeta("self->settings().ApplyProxyDevices(snapshot);"))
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
		regexp.QuoteMeta("hotspotProxySheet_ = urnw::HotspotProxySheet::Create(self->Content().XamlRoot(), Sdk());"),
		regexp.QuoteMeta("Sdk().SetProxyDevicesShown(true);"),
		regexp.QuoteMeta("co_await hotspotProxySheet_->Dialog().ShowAsync();"),
		regexp.QuoteMeta("Sdk().SetProxyDevicesShown(false);"),
		regexp.QuoteMeta("hotspotProxySheet_.reset();"))
	apply := definitionBody(t, "SettingsPage.cpp", page, "void SettingsPage::ApplyProxyDevices(")
	provideRequire(t, "SettingsPage::ApplyProxyDevices", apply,
		"if (hotspotProxySheet_) hotspotProxySheet_->Apply(snapshot);")
	reset := definitionBody(t, "SettingsPage.cpp", page, "void SettingsPage::ResetForSignOut() {")
	provideRequire(t, "SettingsPage::ResetForSignOut", reset, "ApplyProxyDevices(std::nullopt);")
	requireNone(t, "SettingsPage.cpp", page, "SetHotspotProxyStatusHandler", "ApplyHotspotProxyStatus",
		"hotspotProxyStatus_")

	sheet := stripComments(readAppSource(t, "HotspotProxySheet.cpp"))
	body := func(signature string) string {
		return definitionBody(t, "HotspotProxySheet.cpp", sheet, signature)
	}
	quitRequireSequence(t, "HotspotProxySheet::Apply", body("void HotspotProxySheet::Apply("),
		regexp.QuoteMeta("const bool focusTold = snapshot && !snapshot->focusDeviceId.empty();"),
		regexp.QuoteMeta("focusDeviceId_ = snapshot->focusDeviceId;"),
		regexp.QuoteMeta("flow_ = hotspotproxy::Flow{};"),
		regexp.QuoteMeta("view_ = hotspotproxy::ViewFor(std::optional<urnet::HotspotProxyStatus>(snapshot->status));"),
		regexp.QuoteMeta("devices_ = hotspotproxy::DevicesFor(snapshot->status, snapshot->devices, focusDeviceId_,"),
		regexp.QuoteMeta("snapshot->notificationsBlocked);"),
		regexp.QuoteMeta("view_ = hotspotproxy::ViewFor<urnet::HotspotProxyStatus>(std::nullopt);"),
		regexp.QuoteMeta("devices_ = hotspotproxy::Devices{};"),
		regexp.QuoteMeta("flow_ = hotspotproxy::Follow(flow_, devices_);"),
		regexp.QuoteMeta("Render();"),
		regexp.QuoteMeta("if (focusTold) FocusSeen();"))
	// drawn: the controller's focus is cleared, once
	provideRequire(t, "HotspotProxySheet::FocusSeen", body("void HotspotProxySheet::FocusSeen() {"),
		`sdk_.SetHotspotProxyFocusDeviceId("");`)
	quitRequireSequence(t, "HotspotProxySheet::WriteDeviceRow", body("void HotspotProxySheet::WriteDeviceRow("),
		regexp.QuoteMeta("if (row.focused) {"),
		regexp.QuoteMeta("drawn.button.BorderBrush(colors::AccentBrush());"))
	quitRequireSequence(t, "HotspotProxySheet::Render", body("void HotspotProxySheet::Render() {"),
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
		regexp.QuoteMeta("newPasswordButton_.IsEnabled(view_.newPasswordEnabled);"),
		regexp.QuoteMeta("RenderDevices();"),
		regexp.QuoteMeta("RenderPages();"))
	quitRequireSequence(t, "HotspotProxySheet::RenderDevices", body("void HotspotProxySheet::RenderDevices() {"),
		regexp.QuoteMeta("devicesPanel_.Visibility(Shown(devices_.shown));"),
		regexp.QuoteMeta(`count.full ? hstring{Format("hotspot_proxy_device_count_full", count.count, count.max)}`),
		regexp.QuoteMeta("RenderDeviceRows();"),
		regexp.QuoteMeta("emptyText_.Visibility(Shown(devices_.emptyShown));"),
		regexp.QuoteMeta("FormatByteCountCompact(devices_.totalBytesUp)"),
		regexp.QuoteMeta("FormatByteCountCompact(devices_.totalBytesDown)"),
		regexp.QuoteMeta("blockedPanel_.Visibility(Shown(devices_.blockedShown));"),
		regexp.QuoteMeta("RenderBlockedRows();"),
		regexp.QuoteMeta("applying_ = true;"),
		regexp.QuoteMeta("notifyToggle_.IsOn(devices_.notifyOn);"),
		regexp.QuoteMeta("applying_ = false;"),
		regexp.QuoteMeta("notifyToggle_.IsEnabled(devices_.notifyEnabled);"))
	provideRequire(t, "HotspotProxySheet::WriteDeviceRow", body("void HotspotProxySheet::WriteDeviceRow("),
		"H(Display(row.name))", "DetailText(row, NowUnixMillis())", "RateText(row)",
		"drawn.rate.Visibility(Shown(row.rateShown));", "drawn.button.IsEnabled(devices_.actionsEnabled);")
	provideRequire(t, "HotspotProxySheet::RenderDeviceRows", body("void HotspotProxySheet::RenderDeviceRows() {"),
		"self->OnOpenDevice(deviceId);")
	provideRequire(t, "HotspotProxySheet::RenderBlockedRows", body("void HotspotProxySheet::RenderBlockedRows() {"),
		`Loc("hotspot_proxy_allow")`, "allow.IsEnabled(devices_.actionsEnabled);", "self->OnAllow(deviceId);")
	// the rows' detail: the address, how long, and the usage; the rate apart
	provideRequire(t, "HotspotProxySheet.cpp", sheet,
		"hotspotproxy::ConnectedFor(firstSeenMillis, nowMillis)",
		"hotspotproxy::DurationKey(duration.unit)",
		"FormatByteCountCompact(row.bytesUp), FormatByteCountCompact(row.bytesDown)",
		"FormatByteRate(row.rateUp), FormatByteRate(row.rateDown)")
	// drawing reads and writes nothing of the sdk
	for _, signature := range []string{"void HotspotProxySheet::Apply(", "void HotspotProxySheet::Render() {",
		"void HotspotProxySheet::RenderDevices() {", "void HotspotProxySheet::RenderDeviceRows() {",
		"void HotspotProxySheet::WriteDeviceRow(", "void HotspotProxySheet::RenderBlockedRows() {",
		"void HotspotProxySheet::RenderPages() {"} {
		requireNone(t, signature, body(signature), "sdk_.", "Sdk()")
	}

	// the switches: only the owner's own change is a write
	quitRequireSequence(t, "HotspotProxySheet::OnToggled", body("void HotspotProxySheet::OnToggled() {"),
		regexp.QuoteMeta("if (applying_) return;"),
		regexp.QuoteMeta("sdk_.SetHotspotProxyEnabled(shareToggle_.IsOn());"))
	quitRequireSequence(t, "HotspotProxySheet::OnNotifyToggled", body("void HotspotProxySheet::OnNotifyToggled() {"),
		regexp.QuoteMeta("if (applying_) return;"),
		regexp.QuoteMeta("sdk_.SetHotspotProxyNotifyOnJoin(notifyToggle_.IsOn());"))
	quitRequireSequence(t, "HotspotProxySheet::OnNewPassword", body("void HotspotProxySheet::OnNewPassword() {"),
		regexp.QuoteMeta("if (!view_.newPasswordEnabled) return;"),
		regexp.QuoteMeta("sdk_.RegenerateHotspotProxyCredentials();"))

	// a row opens its page; the page's Disconnect asks; only the confirmation's
	// answer disconnects, the device its page opened on, once
	quitRequireSequence(t, "HotspotProxySheet::OnOpenDevice", body("void HotspotProxySheet::OnOpenDevice("),
		regexp.QuoteMeta("hotspotproxy::RowOf(devices_, deviceId)"),
		regexp.QuoteMeta("flow_ = hotspotproxy::OpenDevice(flow_, *row, devices_.actionsEnabled);"),
		regexp.QuoteMeta("RenderPages();"))
	ask := body("void HotspotProxySheet::OnAskDisconnect() {")
	provideRequire(t, "HotspotProxySheet::OnAskDisconnect", ask, "flow_ = hotspotproxy::AskDisconnect(flow_);")
	requireNone(t, "HotspotProxySheet::OnAskDisconnect", ask, "sdk_.")
	quitRequireSequence(t, "HotspotProxySheet::OnConfirmDisconnect", body("void HotspotProxySheet::OnConfirmDisconnect() {"),
		regexp.QuoteMeta("const hotspotproxy::Answer answer = hotspotproxy::ConfirmDisconnect(flow_);"),
		regexp.QuoteMeta("flow_ = answer.flow;"),
		regexp.QuoteMeta("if (!answer.deviceId.empty()) sdk_.DisconnectHotspotProxyDevice(answer.deviceId);"))
	if count := strings.Count(sheet, "DisconnectHotspotProxyDevice("); count != 1 {
		t.Errorf("HotspotProxySheet.cpp disconnects in %d places, want 1: the confirmation's answer", count)
	}
	back := body("void HotspotProxySheet::OnBack() {")
	provideRequire(t, "HotspotProxySheet::OnBack", back, "flow_ = hotspotproxy::Back(flow_);")
	requireNone(t, "HotspotProxySheet::OnBack", back, "sdk_.")
	quitRequireSequence(t, "HotspotProxySheet::OnRename", body("void HotspotProxySheet::OnRename() {"),
		regexp.QuoteMeta("hotspotproxy::Rename(flow_, Narrow(nameBox_.Text()))"),
		regexp.QuoteMeta("flow_ = answer.flow;"),
		regexp.QuoteMeta("if (!answer.deviceId.empty()) sdk_.SetHotspotProxyDeviceLabel(answer.deviceId, answer.label);"))
	quitRequireSequence(t, "HotspotProxySheet::OnAllow", body("void HotspotProxySheet::OnAllow("),
		regexp.QuoteMeta("if (!devices_.actionsEnabled) return;"),
		regexp.QuoteMeta("sdk_.AllowHotspotProxyDevice(deviceId);"))
	devicePage := body("void HotspotProxySheet::BuildDevicePage(")
	quitRequireSequence(t, "HotspotProxySheet::BuildDevicePage", devicePage,
		regexp.QuoteMeta(`automation::AutomationProperties::SetName(nameBox_, Loc("hotspot_proxy_rename_device"));`),
		regexp.QuoteMeta("winrt::Windows::System::VirtualKey::Enter"),
		regexp.QuoteMeta(`rename.Content(winrt::box_value(Loc("hotspot_proxy_rename_device")));`),
		regexp.QuoteMeta(`disconnect.Content(winrt::box_value(Loc("hotspot_proxy_disconnect")));`),
		regexp.QuoteMeta("self->OnAskDisconnect();"),
		regexp.QuoteMeta(`cancel.Content(winrt::box_value(Loc("cancel")));`),
		regexp.QuoteMeta("self->OnBack();"))
	// Enter in the name field and the Rename button
	if count := strings.Count(devicePage, "self->OnRename();"); count != 2 {
		t.Errorf("HotspotProxySheet::BuildDevicePage renames from %d places, want 2: Enter and Rename", count)
	}
	requireNone(t, "HotspotProxySheet::BuildDevicePage", devicePage, "OnConfirmDisconnect", "sdk_.")
	quitRequireSequence(t, "HotspotProxySheet::BuildConfirmPage", body("void HotspotProxySheet::BuildConfirmPage("),
		regexp.QuoteMeta(`disconnect.Content(winrt::box_value(Loc("hotspot_proxy_disconnect")));`),
		regexp.QuoteMeta("self->OnConfirmDisconnect();"),
		regexp.QuoteMeta(`confirmCancel_.Content(winrt::box_value(Loc("cancel")));`),
		regexp.QuoteMeta("self->OnBack();"))
	quitRequireSequence(t, "HotspotProxySheet::RenderPages", body("void HotspotProxySheet::RenderPages() {"),
		regexp.QuoteMeta("listScroll_.Visibility(Shown(flow_.page == hotspotproxy::Page::List));"),
		regexp.QuoteMeta("devicePage_.Visibility(Shown(flow_.page == hotspotproxy::Page::Device));"),
		regexp.QuoteMeta("confirmPage_.Visibility(Shown(flow_.page == hotspotproxy::Page::Confirm));"),
		regexp.QuoteMeta(`Format("hotspot_proxy_disconnect_confirm", Widen(Display(flow_.name)))`))

	copyBody := body("void HotspotProxySheet::Copy(std::string const& text) {")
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
		`Loc("copied")`,
		`Row(devicesPanel_, Loc("hotspot_proxy_connected_devices"), hstring{}, countText_);`,
		`MakeText(Loc("hotspot_proxy_no_devices"), 14, colors::MutedBrush());`,
		`ValueRow(devicesPanel_, Loc("hotspot_proxy_data_usage"));`,
		`MakeText(Loc("hotspot_proxy_blocked_devices"), 14, colors::TextBrush());`,
		`Supporting(blockedPanel_, Loc("hotspot_proxy_blocked_note"));`,
		`Row(devicesPanel_, Loc("hotspot_proxy_notify_on_join"), hstring{}, notifyToggle_);`,
		`Supporting(devicesPanel_, Loc("hotspot_proxy_notify_on_join_help"));`,
		`MakeText(Loc("hotspot_proxy_notifications_blocked"), 12, colors::MutedBrush());`,
		`notificationSettingsButton_.Content(winrt::box_value(Loc("hotspot_proxy_open_notification_settings")));`,
		"self->OnNotificationSettings();")

	// Windows blocks the app's notifications: the line and Open Settings, from
	// the controller's warning only; the sheet reports Windows' answer again at
	// each tick, and decides nothing of it
	quitRequireSequence(t, "HotspotProxySheet::RenderNotificationsBlocked",
		body("void HotspotProxySheet::RenderNotificationsBlocked() {"),
		regexp.QuoteMeta("const bool shown = devices_.notificationsBlockedShown;"),
		regexp.QuoteMeta("notificationsBlockedText_.Visibility(visibility);"),
		regexp.QuoteMeta("notificationSettingsButton_.Visibility(visibility);"))
	provideRequire(t, "HotspotProxySheet::RenderDevices", body("void HotspotProxySheet::RenderDevices() {"),
		"RenderNotificationsBlocked();")
	quitRequireSequence(t, "the sheet's tick", body("void HotspotProxySheet::Build("),
		regexp.QuoteMeta("durationTimer_.Tick("),
		regexp.QuoteMeta("self->RenderDeviceRows();"),
		regexp.QuoteMeta("self->sdk_.ReportHotspotProxyNotificationsAllowed();"))
	requireNone(t, "HotspotProxySheet.cpp", sheet, "ReengageNotificationsPermitted", "NotificationsBlockedShown(")
	quitRequireSequence(t, "HotspotProxySheet::OnNotificationSettings",
		body("void HotspotProxySheet::OnNotificationSettings() {"),
		regexp.QuoteMeta("winrt::Windows::System::Launcher::LaunchUriAsync("),
		regexp.QuoteMeta(`winrt::Windows::Foundation::Uri(L"ms-settings:notifications")`))

	project := readAppSource(t, "App.vcxproj")
	for _, item := range []string{`<ClCompile Include="HotspotProxySheet.cpp" />`,
		`<ClInclude Include="HotspotProxySheet.h" />`, `<ClInclude Include="HotspotProxyPresentation.h" />`} {
		if !strings.Contains(project, item) {
			t.Errorf("App.vcxproj does not list %s", item)
		}
	}

	// the strings, as the store words them for a computer, and the devices'
	// as the interface words them (sdk PROXY-DEVICES.md)
	for key, want := range map[string]string{
		"hotspot_proxy":                              "Hotspot proxy",
		"hotspot_proxy_row_note":                     "Share URnetwork with the devices on your hotspot.",
		"hotspot_proxy_share":                        "Share with hotspot devices",
		"hotspot_proxy_waiting_for_computer_hotspot": "Turn on a hotspot or Internet sharing on this computer to start sharing.",
		"hotspot_proxy_connect_to_share":             "Connect URnetwork to start sharing.",
		"hotspot_proxy_listen_failed":                "The proxy could not start on your hotspot. Another app may be using its ports.",
		"hotspot_proxy_new_password_note":            "A new password disconnects the devices using the old one.",
		"hotspot_proxy_connected_devices":            "Connected devices",
		"hotspot_proxy_no_devices":                   "No devices connected",
		"hotspot_proxy_device_count_full":            "{0} of {1} devices",
		"hotspot_proxy_data_usage":                   "Data usage",
		"hotspot_proxy_blocked_devices":              "Blocked devices",
		"hotspot_proxy_disconnect":                   "Disconnect",
		"hotspot_proxy_disconnect_confirm":           "Disconnect {}? It can't reconnect until you allow it.",
		"hotspot_proxy_allow":                        "Allow",
		"hotspot_proxy_blocked_note":                 "A blocked device that gets a new address can connect again.",
		"hotspot_proxy_rename_device":                "Rename",
		"hotspot_proxy_notify_on_join":               "Notify when a device joins",
		"hotspot_proxy_notify_on_join_help":          "Get a notification when a device starts using your proxy.",
		"hotspot_proxy_device_joined_title":          "Device joined your proxy",
		"hotspot_proxy_device_joined_body":           "{} is using your hotspot proxy.",
		"hotspot_proxy_notifications_blocked":        "Notifications are off for URnetwork. Turn them on in Settings to be told when a device joins.",
		"hotspot_proxy_open_notification_settings":   "Open Settings",
		"provider_connected_duration_seconds":        "{}s",
		"provider_connected_duration_minutes":        "{}m",
		"provider_connected_duration_hours":          "{0}h {1}m",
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
