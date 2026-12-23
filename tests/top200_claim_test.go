// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"regexp"
	"strings"
	"testing"
)

// The one-tap Top 200 claim on Windows: the C++ spec of what the screen, the
// Earnings tile and the one notification decide
// (App/Top200ClaimPresentation.h, tools/top200-claim-tests.cpp), with a negative
// control for each decision it pins; and the WinRT and Win32 half read on its
// source, since it cannot be built off Windows: a store that can't be read never
// reads as no key, no failure replaces a key, the sdk's controller is opened
// once for each sign-in, a tap follows only words that were read, and no browser
// opens for a signature its page would refuse.

const top200ClaimHeader = "Top200ClaimPresentation.h"

func TestTop200ClaimPresentation(t *testing.T) {
	t.Parallel()
	runOneTapSpec(t, BuildOneTapTests(t, "top200-claim-tests", top200ClaimHeader, nil))
}

func runOneTapSpec(t *testing.T, program string) {
	t.Helper()
	output, err := exec.Command(program).CombinedOutput()
	if err != nil {
		t.Fatalf("%v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// oneTapControl is a decision put back wrong in a copy of the header: the spec
// fails in the case that names it.
type oneTapControl struct {
	name     string
	old, new string
	want     string
}

func requireOneTapControls(t *testing.T, spec, header string, controls []oneTapControl) {
	t.Helper()
	for _, control := range controls {
		t.Run(control.name, func(t *testing.T) {
			program := BuildOneTapTests(t, spec, header, func(source string) string {
				if strings.Count(source, control.old) != 1 {
					t.Fatalf("%s no longer has exactly one %q; update this control", header, control.old)
				}
				return strings.Replace(source, control.old, control.new, 1)
			})
			output, err := exec.Command(program).CombinedOutput()
			if err == nil || !strings.Contains(string(output), control.want) {
				t.Fatalf("negative control was not detected (want %q): %v\n%s", control.want, err, output)
			}
		})
	}
}

func TestTop200ClaimPresentationCatchesEachRegression(t *testing.T) {
	t.Parallel()
	requireOneTapControls(t, "top200-claim-tests", top200ClaimHeader, []oneTapControl{
		{"a text without its amount is drawn",
			"case Arg::Amount: there = !snapshot.amountText.empty(); break;", "case Arg::Amount: break;",
			"without its value: top200_claim_funds_body"},
		{"a sale leaves out what it pays",
			"there = !snapshot.soldText.empty() && !snapshot.receivedText.empty() && !snapshot.amountText.empty();",
			"there = !snapshot.soldText.empty() && !snapshot.amountText.empty();",
			"a value of the sale is missing"},
		{"an unknown action taps",
			"  if (action == kActionCopyCommand) return Action::CopyCommand;\n  return Action::None;",
			"  if (action == kActionCopyCommand) return Action::CopyCommand;\n  return Action::Tap;",
			"anything else"},
		{"a tap follows a cost nobody read",
			"         drawn.detailId == now.detailId && drawn.warningId == now.warningId &&\n",
			"         drawn.warningId == now.warningId &&\n",
			"the cost changed after it was read"},
		{"a sale grows after it was read",
			"drawn.soldText == now.soldText &&", "true &&",
			"more is sold than was read"},
		{"the screen taps with a text left out",
			"(ActionFor(snapshot.action) != Action::Tap || SaysAll(snapshot));", "true;",
			"a sale without its amounts"},
		{"the tile agrees to sell everything",
			"return snapshot.tileTaps && SaysAll(snapshot);", "return SaysAll(snapshot);",
			"a sale of everything is agreed to on its screen"},
		{"the tile taps with a text left out",
			"return snapshot.tileTaps && SaysAll(snapshot);", "return snapshot.tileTaps;",
			"a text this build can't say"},
		{"a moment reckoned again notifies again",
			"if (kept.posted && moved <= kReminderSameMillis) next.posted = true;", "",
			"reckoned again a minute later"},
		{"the notification beats the sdk's own look",
			"(std::max)(kept.atMillis, openedAtMillis) + kReminderGraceMillis;",
			"(std::max)(kept.atMillis, openedAtMillis);",
			"at the moment, the grace"},
		{"another network's moment notifies",
			" || kept.networkId != networkId) {\n    return std::nullopt;", ") {\n    return std::nullopt;",
			"another network's"},
	})
}

// The store of the spot's key. "" makes a new key, so only a file that is
// certainly missing is ""; every other read that brings no key is unavailable.
// A key is never replaced, and is written and read back before it is used.
func TestTop200SpotKeyStore(t *testing.T) {
	store := bittensorKeySources(t)["BittensorKeyStore.cpp"]
	read := bittensorKeyBody(t, "BittensorKeyStore.cpp", store, "std::string ReadSpot(")
	requireBittensorKey(t, "ReadSpot", read,
		"case Read::Missing:\n      return RootAnswers() ? std::string() : Unavailable();",
		"case Read::Failed:\n      return Unavailable();",
		"if (!protectedSeed) return Unavailable();",
		"Unprotect(*protectedSeed, btkeystore::SpotEntropy(networkId))",
		"if (!seed) return Unavailable();",
		"if (!btkeystore::SeedFits(*seed)) {")
	if strings.Count(read, "std::string()") != 1 {
		t.Error("ReadSpot answers \"no key\" for more than a file that is certainly missing")
	}
	seed := bittensorKeyBody(t, "BittensorKeyStore.cpp", store, "std::string BittensorKeyStore::HotkeySeed(")
	requireBittensorKey(t, "BittensorKeyStore::HotkeySeed", seed, "if (!path) return Unavailable();")
	if strings.Contains(seed, "std::string()") {
		t.Error("HotkeySeed answers \"no key\" by itself")
	}
	requireBittensorKey(t, "HotkeySeedThunk", bittensorKeyBody(t, "BittensorKeyStore.cpp", store, "char* HotkeySeedThunk("),
		"} catch (...) {\n    copy = urnet_copy_string(urnet::BittensorLocalKeyStoreUnavailable);", "Wipe(seed);")
	save := bittensorKeyBody(t, "BittensorKeyStore.cpp", store, "bool BittensorKeyStore::SaveHotkeySeed(")
	requireBittensorKeyOrder(t, "BittensorKeyStore::SaveHotkeySeed", save,
		"std::string held = ReadSpot(*path, networkId);", "if (held.empty()) {",
		"Protect(seedHex, btkeystore::SpotEntropy(networkId), btkeystore::kSpotProtectDescription)",
		"WriteBytes(*path, *bytes, /*replace=*/false)", "return false;",
		"held = ReadSpot(*path, networkId);", "const bool saved = held == seedHex;")
	if strings.Contains(save, StripComments("/*replace=*/true")) {
		t.Error("SaveHotkeySeed can replace a key")
	}
	// it goes with the account, and with nothing else: not with a sign-out
	// (TestBittensorKeyStoreStaysOnThisDevice) and not with the phrase
	if strings.Count(store, "DeleteHotkeySeed(") != 2 {
		t.Error("the spot's key is removed outside ForgetBittensorKey")
	}
	requireBittensorKey(t, "ForgetBittensorKey", bittensorKeyBody(t, "BittensorKeyStore.cpp", store, "bool ForgetBittensorKey("),
		"BittensorKeyStore::Shared().DeleteHotkeySeed(networkId);")
	// a pending conversion that can't be read is not "none": that would let the
	// same amount be sent again
	note := bittensorKeyBody(t, "BittensorKeyStore.cpp", store, "std::string BittensorKeyStore::ReadNote(")
	requireBittensorKey(t, "BittensorKeyStore::ReadNote", note,
		"name == btkeystore::kNotePendingConvert ? Unavailable() : std::string();",
		"return RootAnswers() ? std::string() : unread;", "case Read::Failed:\n      return unread;")
}

// One controller for each sign-in, made in one place, kept while the app runs:
// opened at sign-in, closed at sign-out and at the exit, its device handed to it
// as the session's comes and goes.
func TestTop200ClaimFollowsTheSignIn(t *testing.T) {
	files := appSourceFiles(t, ".cpp", ".h")
	for call, where := range map[string]string{
		"urnet_new_sn_fleet_claim_view_controller":    "BittensorKeyStore.cpp",
		"urnet_new_bittensor_convert_view_controller": "BittensorKeyStore.cpp",
		"NewTop200ClaimController(space)":             "Top200Claim.cpp",
		"NewBittensorConvertController(space)":        "BittensorConvertSheet.cpp",
	} {
		count := 0
		for _, name := range sortedNames(files) {
			found := strings.Count(StripComments(files[name]), call)
			count += found
			if found != 0 && name != where {
				t.Errorf("%s calls %s; %s is the one place", name, call, where)
			}
		}
		if count != 1 {
			t.Errorf("%s is called %d times, want once", call, count)
		}
	}
	for _, name := range sortedNames(files) {
		code := StripComments(files[name])
		for _, forbidden := range []string{"newSnFleetClaim", "newSnFleetDevice", "newBittensorConvertViewController"} {
			if strings.Contains(code, forbidden) {
				t.Errorf("%s calls %s past the store's controllers", name, forbidden)
			}
		}
	}

	app := StripComments(ReadAppSource(t, "AppController.cpp"))
	requireBittensorKeyOrder(t, "AppController::OnAuthState", bittensorKeyBody(t, "AppController.cpp", app, "void AppController::OnAuthState("),
		"if (state == AuthState::LoggedIn) {\n    OpenTop200Claim();", "} else if (state == AuthState::LoggedOut) {\n    CloseTop200Claim();",
		"KeepTop200Reminder(top200claim::Reminder{});")
	requireBittensorKey(t, "AppController::Shutdown", bittensorKeyBody(t, "AppController.cpp", app, "void AppController::Shutdown("),
		"CloseTop200Claim();")
	requireBittensorKey(t, "AppController", app, "if (windowFocused_) Top200Claim::Shared().CheckNow();",
		"if (tag == kBalloonTop200Claim) OpenTop200Screen();")

	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	requireBittensorKeyOrder(t, "SdkHost::BootstrapSession", bittensorKeyBody(t, "SdkHost.cpp", host, "bool SdkHost::BootstrapSession("),
		"hasSession_.store(true, std::memory_order_release);", "Top200Claim::Shared().SetDevice(*device_);")
	requireBittensorKeyOrder(t, "SdkHost::TeardownSessionLocked", bittensorKeyBody(t, "SdkHost.cpp", host, "void SdkHost::TeardownSessionLocked("),
		"Top200Claim::Shared().ClearDevice();", "device_->close()")
}

// The notification goes out at its moment, is kept across a restart, and only
// the sdk's word moves it.
func TestTop200ClaimReminder(t *testing.T) {
	app := StripComments(ReadAppSource(t, "AppController.cpp"))
	requireBittensorKeyOrder(t, "AppController::OnTop200Claim", bittensorKeyBody(t, "AppController.cpp", app, "void AppController::OnTop200Claim("),
		"if (now->remindKnown && !top200NetworkId_.empty()) {",
		"KeepTop200Reminder(top200claim::ReminderAfter(top200Reminder_, top200NetworkId_, now->remindAtMillis));",
		"ArmTop200Reminder();")
	requireBittensorKey(t, "AppController::KeepTop200Reminder", bittensorKeyBody(t, "AppController.cpp", app, "void AppController::KeepTop200Reminder("),
		"if (top200Reminder_.posted && !next.posted) tray_.HideBalloon(kBalloonTop200Claim);",
		"sdk_.PostFileWork(", "SaveAppPref(kTop200ReminderPrefKey,")
	requireBittensorKeyOrder(t, "AppController::PostTop200Reminder", bittensorKeyBody(t, "AppController.cpp", app, "bool AppController::PostTop200Reminder("),
		"tray_.ShowBalloon(Localized(top200claim::kReminderTitleKey),", "if (!posted) return false;", "kept.posted = true;")
	requireBittensorKey(t, "AppController::Start", bittensorKeyBody(t, "AppController.cpp", app, "void AppController::Start("),
		"top200Reminder_ = Top200ReminderFromPrefs(prefs);")
	if strings.Contains(bittensorKeyBody(t, "AppController.cpp", app, "void AppController::CloseTop200Claim("), "KeepTop200Reminder(") {
		t.Error("AppController::CloseTop200Claim drops the notification's moment: the exit calls it too")
	}
}

// A tap costs TAO: the tile's click is one only under the words it drew, the
// screen's only under its own, and what the tap costs is above the button.
func TestTop200ClaimTapsAfterItsWords(t *testing.T) {
	page := StripComments(ReadAppSource(t, "WalletPage.cpp"))
	requireBittensorKeyOrder(t, "WalletPage::OnClaimTop200", bittensorKeyBody(t, "WalletPage.cpp", page, "void WalletPage::OnClaimTop200("),
		"if (w_.sheetOpen()) return;", "if (!CanCallApi()) {",
		"if (top200claim::TileClickTaps(top200Drawn_, claim.Snapshot())) claim.Tap();", "ShowTop200Claim();")
	sheet := StripComments(ReadAppSource(t, "Top200ClaimSheet.cpp"))
	requireBittensorKeyOrder(t, "Top200ClaimSheet::OnAction", bittensorKeyBody(t, "Top200ClaimSheet.cpp", sheet, "void Top200ClaimSheet::OnAction("),
		"!top200claim::SameWords(*snapshot_, *now)", "return;", "Top200Claim::Shared().Tap();")
	requireBittensorKey(t, "Top200ClaimSheet::DrawAction", bittensorKeyBody(t, "Top200ClaimSheet.cpp", sheet, "void Top200ClaimSheet::DrawAction("),
		"top200claim::ActionWorks(*snapshot_)")
	for _, name := range []string{"WalletPage.cpp", "Top200ClaimSheet.cpp"} {
		if strings.Count(StripComments(ReadAppSource(t, name)), ".Tap();") != 1 {
			t.Errorf("%s taps in more than one place", name)
		}
	}
	markup := ReadAppSource(t, "MainWindow.xaml")
	at := 0
	for _, name := range []string{"Top200ClaimBody", "Top200ClaimDetail", "Top200ClaimWarning", "Top200Button", "Top200OpenClaimLink"} {
		found := strings.Index(markup, `x:Name="`+name+`"`)
		if found < at {
			t.Errorf("MainWindow.xaml: %s is missing or out of order: what the tap costs is read above its button", name)
		}
		at = found
	}
	// the board's door opens the screen, which taps nothing by itself
	board := StripComments(ReadAppSource(t, "ProtocolBoard.cpp"))
	if strings.Contains(board, "OnClaimTop200(") {
		t.Error("ProtocolBoard.cpp runs the tile's tap, whose words it doesn't show")
	}
	// Take this device out asks first
	requireBittensorKey(t, "Top200ClaimSheet::ConfirmLeave", bittensorKeyBody(t, "Top200ClaimSheet.cpp", sheet, "void Top200ClaimSheet::ConfirmLeave("),
		"if (!leaving_) return;", "Top200Claim::Shared().Leave();")
	if strings.Count(sheet, "Shared().Leave();") != 1 {
		t.Error("Top200ClaimSheet.cpp takes the device out without asking")
	}
}

// The bridge page signs the fleet purpose, so the wallet's way is on. Switched
// off, no browser opens for it: the screen and the host both say so instead.
func TestTop200ClaimWalletWaitsForThePage(t *testing.T) {
	requireBittensorKey(t, "BittensorWalletFlow.h", StripComments(ReadAppSource(t, "BittensorWalletFlow.h")),
		"inline constexpr bool kBridgeSignsFleet = true;")
	sheet := StripComments(ReadAppSource(t, "Top200ClaimSheet.cpp"))
	requireBittensorKeyOrder(t, "Top200ClaimSheet::OnAction", bittensorKeyBody(t, "Top200ClaimSheet.cpp", sheet, "void Top200ClaimSheet::OnAction("),
		"case top200claim::Action::SignInWallet:", "if (!bittensor::kBridgeSignsFleet) {",
		"Loc(bittensor::kFleetUnavailableKey)", "return;", "GoTo(Next::SignInWallet);")
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	sign := bittensorKeyBody(t, "SdkHost.cpp", host, "void SdkHost::SignFleetAuthorization(")
	requireBittensorKeyOrder(t, "SdkHost::SignFleetAuthorization", sign,
		"if (!bittensor::kBridgeSignsFleet) {", "return;", "BeginBittensorSession(",
		"std::string(bittensor::kPurposeFleet)", "session->setFleetAuthorization(message, coldkeySs58, BittensorNowMillis());",
		"OpenBittensorWallet(serial, session);")
	for _, forbidden := range []string{"setChallenge(", "setNetworkConsentChallenge("} {
		if strings.Contains(sign, forbidden) {
			t.Errorf("SdkHost::SignFleetAuthorization calls %s: the wallet signs the sdk's own message", forbidden)
		}
	}
	if strings.Contains(sign, "what()") {
		t.Error("SdkHost::SignFleetAuthorization passes on what the sdk threw, which can name the address: the code alone")
	}
}

// Nothing of the claim or a conversion reaches the log but the failure of a call.
func TestOneTapLogsNoValue(t *testing.T) {
	logCall := regexp.MustCompile(`Log(?:Info|Warn|Error|Debug)\(([^;]*)\);`)
	for _, name := range []string{"Top200Claim.cpp", "Top200ClaimSheet.cpp", "BittensorConvertSheet.cpp", "SheetParts.cpp"} {
		for _, match := range logCall.FindAllStringSubmatch(StripComments(ReadAppSource(t, name)), -1) {
			if regexp.MustCompile(`,\s*[^,]*\b(?:snapshot|address|message|signature|seed|amount|text|url|command|walletMessage)\w*\b`).MatchString(match[1]) {
				t.Errorf("%s logs a value: %s", name, match[0])
			}
		}
	}
}
