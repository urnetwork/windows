// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"strings"
	"testing"
)

// Earnings › Top 200 › Sign fleet binding (support inbox 7934; factury
// support/plans/top200-in-app-signing.md). A provider could not produce the
// device signature the ur.io Top 200 page asks for: the SDK's
// SignSnFleetBinding had no caller in the app. The decisions are
// App/Top200Binding.h, run as a C++ spec (app/tools/top200-sign-tests.cpp)
// against sn's fleet_sign_test.go vector; the sheet, the card's button and the
// urnetwork://top200/sign link cannot be built off Windows, so what they must
// keep doing is checked on their source. It builds with the committed
// nlohmann/json, as the other readers of JSON do.

// The button, the link and the sheet, on their source.
func TestTop200SignWiring(t *testing.T) {
	// the button sits in the Top 200 card, which shows for a network projected
	// inside the top 200 and a claimed one alike. Owner decision 2026-10-29
	// (LEADERTOP Q16): it shows in both while fleet binding is open and stays
	// hidden while it is closed, so ApplyTop200 writes it from the tile, and
	// the tile (ProtocolBoardPresentation.h TileFor, run by
	// tools/protocol-board-tests.cpp) sets it only with binding open
	xaml := ReadAppSource(t, "MainWindow.xaml")
	card := xaml[strings.Index(xaml, `x:Name="Top200Card"`):]
	card = card[:strings.Index(card, `x:Name="UpgradeButton"`)]
	if !regexp.MustCompile(`<Button x:Name="Top200SignButton"[^>]*Click="OnSignTop200"`).MatchString(card) {
		t.Error("the Top 200 card has no Top200SignButton wired to OnSignTop200")
	}
	wallet := stripLineComments(ReadAppSource(t, "WalletPage.cpp"))
	if !strings.Contains(DefinitionBody(t, "WalletPage.cpp", wallet, "void WalletPage::ApplyTop200("),
		"w_.Top200SignButton().Visibility(tile.signButton ? Visibility::Visible : Visibility::Collapsed);") {
		t.Error("ApplyTop200 does not show the sign button from the tile: it shows in the claimable tile and the claimed card alike while binding is open")
	}
	tile := DefinitionBody(t, "ProtocolBoardPresentation.h",
		stripLineComments(ReadAppSource(t, "ProtocolBoardPresentation.h")), "inline Tile TileFor(")
	// the sdk's action says binding is open: the claim flow, or a claimed
	// fleet's Sign fleet binding (SnTopTileActionClaim, SnTopTileActionSign)
	openAt, signAt := strings.Index(tile, "if (sdk.action == TileAction::Claim) {"), strings.Index(tile, "tile.signButton = true;")
	if openAt < 0 || signAt < openAt || !strings.Contains(tile, "tile.signButton = sdk.action == TileAction::Sign;") {
		t.Error("TileFor offers Sign fleet binding outside the binding-open branch: nothing invites registering early")
	}
	if !strings.Contains(wallet, `w_.Top200SignButton().Content(LocBox("top200_sign_binding"));`) {
		t.Error("the sign button is not labelled top200_sign_binding")
	}
	show := DefinitionBody(t, "WalletPage.cpp", wallet, "winrt::fire_and_forget WalletPage::ShowTop200Sign(")
	for _, want := range []string{"top200SignSheet_->Prefill(prefill, linkInvalid);", "w_.sheetOpen()",
		"urnw::Top200SignSheet::Create(", "SetSheetOpen(false);"} {
		if !strings.Contains(show, want) {
			t.Errorf("WalletPage::ShowTop200Sign is missing %s", want)
		}
	}

	// the link: after the window is raised, before the sdk's handler; dropped
	// while signed out; it only pre-fills
	controller := stripLineComments(ReadAppSource(t, "AppController.cpp"))
	handle := DefinitionBody(t, "AppController.cpp", controller, "void AppController::HandleDeepLink(")
	raised := strings.Index(handle, "ShowWindow(nullptr);")
	route := strings.Index(handle, "top200sign::ParseSignLink(url).sign")
	sdk := strings.Index(handle, "sdk_.HandleDeepLink(url)")
	if raised < 0 || route < 0 || sdk < 0 || !(raised < route && route < sdk) {
		t.Error("AppController::HandleDeepLink must route urnetwork://top200/sign after the window is raised and before the sdk's handler")
	}
	if !strings.Contains(handle, "self->HandleTop200SignLink(url);") {
		t.Error("AppController::HandleDeepLink does not hand the sign link to the window")
	}
	window := stripLineComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	link := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::HandleTop200SignLink(")
	if !strings.HasPrefix(strings.TrimSpace(link[strings.Index(link, "{")+1:]), "if (!Sdk().IsLoggedIn()) return;") {
		t.Error("MainWindow::HandleTop200SignLink must drop a link that arrives while signed out, first")
	}
	if !strings.Contains(link, "wallet_->ShowTop200Sign(") {
		t.Error("MainWindow::HandleTop200SignLink does not open the sheet")
	}
	header := ReadAppSource(t, "MainWindow.xaml.h")
	public := header[strings.Index(header, "struct MainWindow : MainWindowT<MainWindow>"):]
	if private := strings.Index(public, "\n private:"); private < 0 ||
		!strings.Contains(public[:private], "void HandleTop200SignLink(std::string const& url);") {
		t.Error("MainWindow::HandleTop200SignLink must be public because AppController invokes it")
	}

	// the sheet: the one place that signs or reads the client key, off the UI
	// thread, through the checked path, with nothing sent and nothing logged
	files := appSourceFiles(t, ".cpp", ".h")
	for _, name := range sortedNames(files) {
		code := stripLineComments(files[name])
		for _, call := range []string{"signSnFleetBinding(", "getSnClientKey("} {
			if strings.Contains(code, call) && name != "Top200SignSheet.cpp" {
				t.Errorf("%s calls %s: only the Top 200 sign sheet signs or reads the client key", name, call)
			}
		}
	}
	sheet := stripLineComments(ReadAppSource(t, "Top200SignSheet.cpp"))
	sign := DefinitionBody(t, "Top200SignSheet.cpp", sheet, "winrt::fire_and_forget Top200SignSheet::Sign() {")
	background := strings.Index(sign, "co_await winrt::resume_background();")
	checked := strings.Index(sign, "top200sign::SignChecked(check,")
	call := strings.Index(sign, "sdk.device().signSnFleetBinding(binding)")
	validated := strings.Index(sign, "if (check.verdict != top200sign::Verdict::Valid) co_return;")
	if validated < 0 || background < 0 || checked < 0 || call < 0 || !(validated < background && background < checked && checked < call) {
		t.Error("Top200SignSheet::Sign must refuse a binding that is not Valid, then sign off the UI thread through top200sign::SignChecked")
	}
	apply := DefinitionBody(t, "Top200SignSheet.cpp", sheet, "void Top200SignSheet::ApplyState() {")
	if !strings.Contains(apply, "hotkeyValue_.Text(H(check.binding->hotkey));") || strings.Contains(apply, "ShowMono(hotkeyValue_") {
		t.Error("the review must show the hotkey in full: the user compares all 64 hex digits with the page")
	}
	load := DefinitionBody(t, "Top200SignSheet.cpp", sheet, "winrt::fire_and_forget Top200SignSheet::LoadDevice() {")
	if b, k := strings.Index(load, "co_await winrt::resume_background();"), strings.Index(load, "getSnClientKey()"); b < 0 || k < 0 || b > k {
		t.Error("Top200SignSheet::LoadDevice must read the client key (an rpc into the service) off the UI thread")
	}
	for _, network := range []string{"Sdk().api()", "sdk.api()", "http", "OpenUrl("} {
		if strings.Contains(sheet, network) {
			t.Errorf("Top200SignSheet.cpp names %s: the sheet sends nothing over the network", network)
		}
	}
	logCall := regexp.MustCompile(`Log(?:Info|Warn|Error)\("[^"]*"([^;]*)\);`)
	for _, match := range logCall.FindAllStringSubmatch(sheet, -1) {
		for _, secret := range []string{"payload", "binding", "Text()", "trimmed", "clientKey", "detail", "text"} {
			if strings.Contains(match[1], secret) {
				t.Errorf("Top200SignSheet.cpp logs %s (%s): never the binding, the payload or the key", secret, match[0])
			}
		}
	}
}
