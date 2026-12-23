// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The tray menu's network rows (App/NetworkMenuPresentation.h; owner,
// 2026-12-01: "can the desktop menu bar apps show the peer clients and active
// listeners on the network in the menu, similar to the tailscale menu bar
// apps?"): this device, the Devices submenu and the Listeners submenu. What is
// listed, its order, what a row copies and when the devices are read are the
// sdk's (NetworkMenuViewController, tested there); this pins how a snapshot
// reads, and the wiring the spec cannot run, read with comments blanked.

// Compile and run the spec (app/tools/network-menu-tests.cpp).
func TestNetworkMenu(t *testing.T) {
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("network menu tests require a C++20 compiler: ", err)
	}
	root := repositoryRoot(t)
	program := filepath.Join(t.TempDir(), "network-menu-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "network-menu-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build network menu tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("network menu: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
	project := readAppSource(t, "App.vcxproj")
	if !strings.Contains(project, `<ClInclude Include="NetworkMenuPresentation.h" />`) {
		t.Error("App.vcxproj does not list NetworkMenuPresentation.h")
	}
}

// The presentation spells the sdk's values itself; they must be the sdk's.
// Skipped with no urnetwork_sdk.hpp that has the network menu around.
func TestNetworkMenuSpellsTheSdksValues(t *testing.T) {
	header := sdkHeaderWith(t, "NetworkMenuViewController")
	presentation := readAppSource(t, "NetworkMenuPresentation.h")
	for _, pair := range [][2]string{
		{"NetworkMenuErrorSignInRequired", "kErrorSignInRequired"},
		{"NetworkMenuListenersUnavailable", "kListenersUnavailable"},
		{"NetworkMenuListenersLoading", "kListenersLoading"},
		{"NetworkMenuListenersReviewInApp", "kListenersReviewInApp"},
		{"NetworkMenuListenersShown", "kListenersShown"},
		{"NetworkMenuListenersFailed", "kListenersFailed"},
		{"NetworkMenuBadgeBlocked", "kBadgeBlocked"},
		{"NetworkMenuBadgeSharedPort", "kBadgeSharedPort"},
		{"NetworkMenuBadgeNotFromHere", "kBadgeNotFromHere"},
		{"NetworkMenuBadgeNoAddress", "kBadgeNoAddress"},
		{"NetworkMenuBadgeWaiting", "kBadgeWaiting"},
		{"NetworkMenuBadgeOffline", "kBadgeOffline"},
	} {
		sdkValue := constantValue(t, "urnetwork_sdk.hpp", header, pair[0])
		appValue := constantValue(t, "NetworkMenuPresentation.h", presentation, pair[1])
		if sdkValue != appValue {
			t.Errorf("NetworkMenuPresentation.h: %s is %q, the sdk's %s is %q", pair[1], appValue, pair[0], sdkValue)
		}
	}
	for _, want := range []string{"NetworkMenuViewController openNetworkMenuViewController() const;",
		"NetworkMenuViewController openNetworkMenuViewControllerWithSidecar(const Sidecar& sidecar_instance) const;",
		"void menuOpened() const;", "void menuClosed() const;",
		"std::optional<NetworkMenuSnapshot> getSnapshot() const;"} {
		if !strings.Contains(header, want) {
			t.Errorf("urnetwork_sdk.hpp: missing %s", want)
		}
	}
}

// The tray: the menu says it opened before it reads the rows and closed after
// it is gone, each network submenu takes the newest rows as it opens, and a
// copy row's click reaches the clipboard. SdkHost: the controller is the
// account api's, under its own lock and never mutex_, which a session pass
// holds through its rpcs while the tray waits on the UI thread; the sign-out
// closes it.
func TestNetworkMenuWiring(t *testing.T) {
	tray := stripComments(readAppSource(t, "TrayIcon.cpp"))
	show := definitionBody(t, "TrayIcon.cpp", tray, "void TrayIcon::ShowContextMenu(")
	provideRequireOrder(t, "ShowContextMenu", show, "cb_.onMenuOpened()", "AppendNetworkRows(menu);")
	provideRequireOrder(t, "ShowContextMenu", show, "::TrackPopupMenu(", "cb_.onMenuClosed()")
	provideRequire(t, "ShowContextMenu", show, "CopyToClipboard(*copyText);",
		"case kMenuOpenApp: if (cb_.onShowWindow) cb_.onShowWindow(); break;")
	provideRequire(t, "the tray's window procedure", tray,
		"case WM_INITMENUPOPUP:", "self->OnInitMenuPopup(reinterpret_cast<HMENU>(wParam));")
	refill := definitionBody(t, "TrayIcon.cpp", tray, "void TrayIcon::OnInitMenuPopup(")
	provideRequireOrder(t, "OnInitMenuPopup", refill, "cb_.networkMenu()", "::DeleteMenu(popup, 0, MF_BYPOSITION);")
	copy := definitionBody(t, "TrayIcon.cpp", tray, "bool TrayIcon::CopyToClipboard(")
	provideRequire(t, "CopyToClipboard", copy, "::OpenClipboard(hwnd_)",
		"::SetClipboardData(CF_UNICODETEXT, memory)", "::GlobalFree(memory);", "::CloseClipboard();")

	source := sdkHostSource(t)
	const openedSignature = "void SdkHost::NetworkMenuOpened(const std::shared_ptr<const urnet::Sidecar>& sidecar) {"
	for _, signature := range []string{openedSignature,
		"void SdkHost::NetworkMenuClosed() {", "void SdkHost::CloseNetworkMenu() {",
		"networkmenu::Snapshot SdkHost::NetworkMenu() {"} {
		body := definitionBody(t, "SdkHost.cpp", source, signature)
		provideRequire(t, signature, body, "std::scoped_lock lock(networkMenuMutex_);")
		requireNone(t, signature, body, "lock(mutex_)", "Locked(")
	}
	opened := definitionBody(t, "SdkHost.cpp", source, openedSignature)
	provideRequireOrder(t, "NetworkMenuOpened", opened, "if (!IsLoggedIn() || !apiReady()) {", "CloseNetworkMenu();")
	// with the app's open sidecar the menu has its listeners too, without one it
	// is what it was, and one that came or went opens the controller again
	provideRequireOrder(t, "NetworkMenuOpened", strings.Join(strings.Fields(opened), " "), "networkMenuSidecar_ != sidecarHandle",
		"networkMenuVc_.emplace(sidecar ? api().openNetworkMenuViewControllerWithSidecar(*sidecar) : api().openNetworkMenuViewController());")
	provideRequireOrder(t, "NetworkMenuOpened", opened, "networkMenuSidecar_ = sidecarHandle;",
		"networkMenuVc_->menuOpened();")
	logout := definitionBody(t, "SdkHost.cpp", source, "void SdkHost::Logout() {")
	provideRequireOrder(t, "Logout", logout, "loggedIn_.store(false, std::memory_order_release);", "CloseNetworkMenu();")

	controller := stripComments(readAppSource(t, "AppController.cpp"))
	provideRequire(t, "AppController", controller,
		"cb.networkMenu = [this] { return networkmenu::MenuOf(sdk_.NetworkMenu(), NetworkMenuText()); };",
		"cb.onMenuOpened = [this] { sdk_.NetworkMenuOpened(CurrentSidecar()); };",
		"cb.onMenuClosed = [this] { sdk_.NetworkMenuClosed(); };")
}
