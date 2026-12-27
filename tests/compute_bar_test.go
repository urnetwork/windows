// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The compute balance's bar stands under every transfer balance's bar, and opens the
// compute balance's page (T7), which comes back to the same place. What it draws of a
// snapshot is Core/ComputeBarLook.h, run by sidecar-core-tests.cpp; this is where it
// stands and what a press does.

// Everything that draws the transfer balance's split, by file: what it makes and, after
// it, the compute balance's bar. A new one is added here with a bar of its own.
var transferBarUsers = map[string]struct{ transfer, compute, placed string }{
	"MainWindow.xaml.cpp": {"accountUsageBar_ = std::make_unique<urnw::UsageBar>(AccountUsageBarHost(),",
		"accountComputeBar_ = urnw::sidecar::compute::ComputeBar::Make(",
		"AccountComputeBarRow().Child(accountComputeBar_->root());"},
	"Onboarding.cpp": {"usageBar_ = std::make_unique<UsageBar>(barHost, legend);",
		"computeBar_ = sidecar::compute::ComputeBar::Make(", "page.Children().Append(computeBar_->root());"},
	// "About your data": the split as rows, in the bar's names and colors
	"BalanceSheets.cpp": {`content.Children().Append(MakeDataInfoRow(Loc("available_data_key"),`,
		"computeBar_ = sidecar::compute::ComputeBar::Make(", "content.Children().Append(computeBar_->root());"},
}

func TestComputeBarStandsUnderEveryTransferBar(t *testing.T) {
	makesBar := regexp.MustCompile(`(?:make_unique|make_shared)<(?:urnw::)?UsageBar>|\bUsageBar\s+\w+\s*[({]|\bnew (?:urnw::)?UsageBar\b`)
	// the balance's parts, which only what shows them reads
	readsSplit := regexp.MustCompile(`\bpendingByteCount\b`)
	// they carry the balance and draw none of it
	carries := map[string]bool{"AppController.cpp": true, "SubscriptionBalance.cpp": true, "SubscriptionBalance.h": true,
		"DataInfo.h": true, "UsageBar.h": true, "UsageBar.cpp": true, "MainWindow.xaml.h": true}
	found := map[string]bool{}
	for path, source := range appSourceFiles(t, ".cpp", ".h") {
		name := filepath.Base(path)
		source = StripComments(source)
		if carries[name] || !makesBar.MatchString(source) && !readsSplit.MatchString(source) {
			continue
		}
		found[name] = true
		user, known := transferBarUsers[name]
		if !known {
			t.Errorf("%s shows the transfer balance with no compute balance's bar under it (Sidecar/Areas/Compute/ComputeBar.h)", name)
			continue
		}
		if bars, computeBars := len(makesBar.FindAllString(source, -1)), strings.Count(source, "ComputeBar::Make("); computeBars < bars {
			t.Errorf("%s has %d transfer bars and %d compute bars", name, bars, computeBars)
		}
		ProvideRequireOrder(t, name, source, user.transfer, user.compute)
		ProvideRequireOrder(t, name, source, user.compute, user.placed)
	}
	for name := range transferBarUsers {
		if !found[name] {
			t.Errorf("%s shows the transfer balance no more: take it from transferBarUsers", name)
		}
	}
	// the hosts in the markup too: one of them is one bar
	markup := stripXamlComments(ReadAppSource(t, "MainWindow.xaml"))
	hosts := regexp.MustCompile(`x:Name="(\w*UsageBar\w*)"`).FindAllStringSubmatch(markup, -1)
	if len(hosts) != 1 || hosts[0][1] != "AccountUsageBarHost" {
		t.Errorf("the hosts of the transfer balance's bar are %v, expected AccountUsageBarHost alone", hosts)
	}
	ProvideRequireOrder(t, "MainWindow.xaml", markup, `x:Name="AccountUsageLegend"`, `x:Name="AccountComputeBarRow"`)
	ProvideRequireOrder(t, "MainWindow.xaml", markup, `x:Name="AccountComputeBarRow"`, `x:Name="AccountUpgradeButton"`)
}

// Where the sdk shows none there is neither the bar nor a row for it, and until the
// amount comes only the amount is missing, so nothing on the page moves.
func TestComputeBarKeepsItsRoomOnlyWhileShown(t *testing.T) {
	markup := stripXamlComments(ReadAppSource(t, "MainWindow.xaml"))
	row := regexp.MustCompile(`<Border x:Name="AccountComputeBarRow"[^>]*>`).FindString(markup)
	ProvideRequire(t, "AccountComputeBarRow", row, `Visibility="Collapsed"`)
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	ProvideRequire(t, "MainWindow.xaml.cpp", window, "[row = AccountComputeBarRow()](bool shown) {",
		"row.Visibility(shown ? Visibility::Visible : Visibility::Collapsed);")

	bar := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/ComputeBar.cpp"))
	draw := DefinitionBody(t, "ComputeBar.cpp", bar, "void ComputeBar::Draw() {")
	ProvideRequire(t, "ComputeBar::Draw", draw, "if (onShown_) onShown_(look.shown);",
		"root_.Visibility(look.shown ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);")
	ProvideRequireOrder(t, "ComputeBar::Draw", draw, "if (!look.shown) return;", "parts_->Draw(look);")
	// an app that has none reads nothing of the kit
	ProvideRequire(t, "ComputeBar::Draw", draw, "if (look.shown && !amount_) Build();")
	if strings.Count(bar, "kit::Load();") != 1 ||
		!strings.Contains(DefinitionBody(t, "ComputeBar.cpp", bar, "void ComputeBar::Build() {"), "kit::Load();") {
		t.Error("the bar reads the kit's styles before it shows")
	}
	words := DefinitionBody(t, "ComputeBar.cpp", bar, "void ComputeBar::DrawWords(const ComputeBarLook& look) {")
	parts := DefinitionBody(t, "ComputeBar.cpp", bar, "void ComputeParts::Draw(const ComputeBarLook& look) {")
	// but for the storage's key: a plan has it or has not
	parts = strings.Replace(parts, "storageKey_.Visibility(look.storageShown ?", "", 1)
	for name, body := range map[string]string{"ComputeParts::Draw": parts, "ComputeBar::DrawWords": words} {
		if strings.Contains(body, "Visibility(") {
			t.Errorf("%s hides a part of the bar, and the page moves when it comes back", name)
		}
	}
	// one button with one name; every word in it is hidden from a screen reader
	ProvideRequire(t, "ComputeBar::DrawWords", words, "SetName(root_, ComputeParts::Spoken(look));", `Loc("loading")`)
	spoken := DefinitionBody(t, "ComputeBar.cpp", bar, "hstring ComputeParts::Spoken(const ComputeBarLook& look) {")
	ProvideRequireOrder(t, "ComputeParts::Spoken", spoken, `if (!look.storageShown) return Say("compute_bar_label", used, setAside, available);`,
		`Say("compute_bar_label_storage", SizeInSentence(look.storageUsedByteCount),`)
	// but for the words over T7's own bar, which is no button
	made, hidden := strings.Count(bar, "kit::MakeText("), strings.Count(bar, "HideFromReader(block);")
	if speaks := strings.Count(bar, "spoken_ = kit::MakeText("); made-speaks != 1 || speaks != 1 || hidden != 1 {
		t.Errorf("the bar makes text in %d places and hides it in %d", made, hidden)
	}
	if strings.Contains(DefinitionBody(t, "ComputeBar.cpp", bar, "void ComputeBar::Build() {"), ".speaks") {
		t.Error("the button's bar speaks beside the button's own name")
	}
	if count := strings.Count(bar, "controls::Button"); count != 0 {
		t.Errorf("the bar makes %d more buttons than itself", count)
	}
	// the app has no clock of its own for it, nor a sum
	store := StripComments(ReadAppSource(t, "Sidecar/Host/ComputeBalance.cpp"))
	for name, source := range map[string]string{"ComputeBar.cpp": bar, "ComputeBalance.cpp": store} {
		if strings.Contains(source, "Timer") {
			t.Errorf("%s has a timer: the sdk says when it reads", name)
		}
	}
}

// One controller for the app, on the member's Api, which lets go of the sidecar before
// that one closes and never outlives the sign-in.
func TestComputeBarHasOneController(t *testing.T) {
	count := 0
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		if found := strings.Count(StripComments(source), ".openSidecarComputeBarViewController()"); 0 < found {
			count += found
			if filepath.Base(name) != "ComputeBalance.cpp" {
				t.Errorf("%s opens a controller of its own for the compute balance's bar", name)
			}
		}
	}
	if count != 1 {
		t.Errorf("the compute balance's bar has %d controllers, expected one", count)
	}
	host := StripComments(ReadAppSource(t, "Sidecar/Host/SidecarHost.cpp"))
	signIn := DefinitionBody(t, "SidecarHost.cpp", host, "void SidecarHost::SetSignIn(std::optional<uint64_t> signIn) {")
	ProvideRequireOrder(t, "SidecarHost::SetSignIn", signIn, "compute_.Close();", "gate_.SetSignIn(signIn);")
	ProvideRequireOrder(t, "SidecarHost::SetSignIn", signIn, "gate_.SetSignIn(signIn);", "compute_.Open(ApiOpener());")
	ProvideRequireOrder(t, "SidecarHost::BeginEnd", DefinitionBody(t, "SidecarHost.cpp", host,
		"void SidecarHost::BeginEnd(std::chrono::milliseconds budget) {"), "compute_.Close();", "gate_.SetSignIn(std::nullopt);")
	// on the gate's strand: what it is asked first is done first
	ProvideRequire(t, "SidecarHost::SidecarHost", host, "compute_(loops_) {}", "compute_.Attach(attached ?")
	ProvideRequireOrder(t, "SidecarHost.h", ReadAppSource(t, "Sidecar/Host/SidecarHost.h"), " gate_;", "ComputeBalance compute_;")
	// it reads only while the window is in front, as the transfer balance does
	ProvideRequire(t, "ReconcileWindowPresentation", DefinitionBody(t, "AppController.cpp",
		StripComments(ReadAppSource(t, "AppController.cpp")), "void AppController::ReconcileWindowPresentation() {"),
		"balance_.SetVisible(active);", "sidecar_.compute().SetShown(active);")
}

// The compute balance shows only while the gate is open, which is while Burner and Bot are:
// one place says so to the controller, at each change, and without it nothing is read, no
// bar is drawn and nothing leads to the page. When it is said is the gate's spec
// (sidecar-core-tests.cpp GateCases).
func TestComputeBalanceOnlyWhileTheGateIsOpen(t *testing.T) {
	calls := map[string]int{}
	for path, source := range appSourceFiles(t, ".cpp", ".h") {
		source = StripComments(source)
		if n := strings.Count(source, ".setOn("); 0 < n {
			calls[filepath.Base(path)+" setOn"] = n
		}
		if n := len(regexp.MustCompile(`\bcompute(?:_|\(\))\.SetOn\(`).FindAllString(source, -1)); 0 < n {
			calls[filepath.Base(path)+" SetOn"] = n
		}
	}
	if len(calls) != 2 || calls["ComputeBalance.cpp setOn"] != 1 || calls["SidecarHost.cpp SetOn"] != 1 {
		t.Errorf("the bar's switch is told from %v, expected the host's one place", calls)
	}
	host := StripComments(ReadAppSource(t, "Sidecar/Host/SidecarHost.cpp"))
	ProvideRequireOrder(t, "SidecarHost::OnChanged", DefinitionBody(t, "SidecarHost.cpp", host, "void SidecarHost::OnChanged() {"),
		"compute_.SetOn(isOpen());", "callbacks_.onChanged();")
	store := StripComments(ReadAppSource(t, "Sidecar/Host/ComputeBalance.cpp"))
	// off while it is drawn: the bars hear of it at once, and find nothing
	ProvideRequireOrder(t, "ComputeBalance::SetOn", DefinitionBody(t, "ComputeBalance.cpp", store, "void ComputeBalance::SetOn(bool on) {"),
		"controller.setOn(on);", "Changed();")
	ProvideRequireOrder(t, "ComputeBalance::Close", DefinitionBody(t, "ComputeBalance.cpp", store, "void ComputeBalance::Close() {"),
		"on_ = false;", "holder_.Close();")
	ProvideRequire(t, "ComputeBalance.h", StripComments(ReadAppSource(t, "Sidecar/Host/ComputeBalance.h")), "bool on_ = false;",
		"return sample_ ? &*sample_ : on_ ? holder_.snapshot().get() : nullptr;")

	// the page: from the shell, which stands exactly while it is open, and over the introduction with it
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	ProvideRequireOrder(t, "OpenComputeBalance", DefinitionBody(t, "MainWindow.xaml.cpp", window,
		"void MainWindow::OpenComputeBalance(std::function<void()> returned) {"), "if (!sidecarShell_) return;", "OpenComputePage(")
	changed := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OnSidecarChanged() {")
	ProvideRequireOrder(t, "OnSidecarChanged", changed, "if (!urnw::App().sidecarHost().isOpen()) {", "CloseComputePage(false);")
	ProvideRequireOrder(t, "OnSidecarChanged", changed, "CloseComputePage(false);", "sidecarShell_->End()")
	ProvideRequireOrder(t, "OpenSidecarProvider", DefinitionBody(t, "MainWindow.xaml.cpp", window,
		"void MainWindow::OpenSidecarProvider(std::string const& provider) {"), "if (!sidecarShell_) return;", `{"T7", ""}`)
	for path, source := range appSourceFiles(t, ".cpp", ".h") {
		name := filepath.Base(path)
		if strings.Contains(filepath.ToSlash(path), "Sidecar/") || name == "MainWindow.xaml.cpp" {
			continue
		}
		if strings.Contains(StripComments(source), `"T7"`) {
			t.Errorf("%s has a way to the compute balance's page past the shell", name)
		}
	}
	// a tray, a notification or a link has none either
	if count := strings.Count(window, "compute::MakeBalance"); count != 1 {
		t.Errorf("MainWindow.xaml.cpp opens the page by itself in %d places, expected OpenComputeBalance alone", count)
	}
}

// A press opens the compute balance's page from each place, and Back is the same place again: the bar itself, the introduction's step, or the sheet.
func TestComputeBarOpensItsPageAndComesBack(t *testing.T) {
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	open := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OpenComputeBalance(std::function<void()> returned) {")
	// over the destination in the shell, and by itself over the introduction, which covers that
	ProvideRequireOrder(t, "OpenComputeBalance", open, "if (onboarding_ && onboarding_->Visible()) {",
		"OpenComputePage(urnw::sidecar::compute::MakeBalance, std::move(returned));")
	ProvideRequire(t, "OpenComputeBalance", open, `sidecarShell_->OpenOver({"T7", ""}, std::move(returned));`)
	// Account
	ProvideRequire(t, "MainWindow.xaml.cpp", window, "if (auto self = weak.get()) self->accountComputeBar_->Focus();")
	// the introduction stays on its step under the page
	ProvideRequire(t, "EnsureOnboarding", DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::EnsureOnboarding() {"),
		"actions.openCompute = [weak](std::function<void()> returned) {", "self->OpenComputeBalance(std::move(returned));")
	bandwidth := DefinitionBody(t, "Onboarding.cpp", StripComments(ReadAppSource(t, "Onboarding.cpp")),
		"StackPanel Onboarding::BuildBandwidth() {")
	ProvideRequire(t, "BuildBandwidth", bandwidth, "self->actions_.openCompute([weak] {", "self->computeBar_->Focus();")
	markup := stripXamlComments(ReadAppSource(t, "MainWindow.xaml"))
	ProvideRequireOrder(t, "MainWindow.xaml", markup, `x:Name="OnboardingOverlay"`, `x:Name="ComputePageOverlay"`)
	// the sheet closes for the page and is up again after it
	sheet := DefinitionBody(t, "MainWindow.xaml.cpp", window, "winrt::fire_and_forget MainWindow::ShowDataInfoSheet() {")
	ProvideRequireOrder(t, "ShowDataInfoSheet", sheet, "self->sheetOpen_ = false;", "self->OpenComputeBalance(")
	ProvideRequireOrder(t, "ShowDataInfoSheet", sheet, "self->OpenComputeBalance(", "self->ShowDataInfoSheet();")

	// the shell's way back, and the lone page's
	shell := StripComments(ReadAppSource(t, "Sidecar/Shell/SidecarShell.cpp"))
	ProvideRequire(t, "SidecarShell::Back", DefinitionBody(t, "SidecarShell.cpp", shell, "void SidecarShell::Back() {"),
		"std::exchange(returned_, nullptr)) returned();")
	closes := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::CloseComputePage(bool returns) {")
	ProvideRequireOrder(t, "CloseComputePage", closes, "page->Leave();", "if (returns && returned) returned();")
	page := StripComments(ReadAppSource(t, "Sidecar/Shell/LonePage.cpp"))
	ProvideRequire(t, "LonePage.cpp", page, "VirtualKey::Escape", "VirtualKey::Left", "VirtualKey::GoBack", "IsXButton1Pressed()",
		"KeyboardNavigationMode::Cycle", "SetIsDialog(root_, true);")
	ProvideRequireOrder(t, "~MainWindow", DefinitionBody(t, "MainWindow.xaml.cpp", window, "MainWindow::~MainWindow() {"),
		"computePage_.reset();", "sidecarShell_.reset();")
}

// The page and what it sells are there with no sidecar on this computer; only a machine of the
// network's own waits for one.
func TestComputeBalanceWithoutASidecar(t *testing.T) {
	screen := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/BalanceScreen.cpp"))
	opens := DefinitionBody(t, "BalanceScreen.cpp", screen, "void OpenController() {")
	ProvideRequire(t, "BalanceScreen::OpenController", opens, "OpenAnywhere(", "sidecar.openComputeViewController(api)",
		"api.openSidecarComputeViewController()")
	ProvideRequire(t, "ControllerScreen::OpenAnywhere", DefinitionBody(t, "ControllerScreen.h",
		StripComments(ReadAppSource(t, "Sidecar/Shell/ControllerScreen.h")), "void OpenAnywhere("), "this->ShowsWithoutSidecar();")
	plans := StripComments(ReadAppSource(t, "Sidecar/Shell/Plans.cpp"))
	ProvideRequire(t, "Plans::OpenAlone", DefinitionBody(t, "Plans.cpp", plans, "void Plans::OpenAlone() {"),
		"api.openSidecarComputePlansViewController()")
	for signature, needs := range map[string]string{
		"void Plans::Open(const std::string& sheet, const std::string& action) {": "Needs::SignIn",
		"void Plans::OpenRequest(const std::string& key) {":                       "Needs::SignIn",
		"void Plans::OpenEnclave(bool indexer, const std::string& why) {":         "Needs::Sidecar",
	} {
		ProvideRequire(t, signature, DefinitionBody(t, "Plans.cpp", plans, signature), needs)
	}
	// a payment is not cut by the sidecar that comes meanwhile
	ProvideRequireOrder(t, "Plans::OnHost", DefinitionBody(t, "Plans.cpp", plans, "void Plans::OnHost() {"),
		"if (openedAlone_ && isPaying()) return;", "openedFor_ = generation;")
}

// The storage that the plan includes is the bar's first part and the key's first word, in
// bytes as Storage writes them, and T7 begins with the same bar and a row to Storage.
func TestComputeBarBeginsWithTheIncludedStorage(t *testing.T) {
	bar := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/ComputeBar.cpp"))
	draw := DefinitionBody(t, "ComputeBar.cpp", bar, "void ComputeParts::Draw(const ComputeBarLook& look) {")
	order := []string{`{L"KitComputeStorageUsedStyle", look.storageUsedPoints}`, `{L"KitComputeStorageLeftStyle", look.storageLeftPoints}`,
		`{L"KitComputeUsedStyle", look.usedPoints}`, `{L"KitComputeSetAsideStyle", look.setAsidePoints}`,
		`{L"KitComputeTrackStyle", look.availablePoints}`}
	for i := 1; i < len(order); i++ {
		ProvideRequireOrder(t, "ComputeParts::Draw", draw, order[i-1], order[i])
	}
	key := DefinitionBody(t, "ComputeBar.cpp", bar, "ComputeParts::ComputeParts(const Place& place) {")
	ProvideRequireOrder(t, "ComputeParts", key, "keys.Children().Append(storageKey_);", `add(L"KitDotComputeUsedStyle", Loc("used_data_key"));`)
	sizes := DefinitionBody(t, "ComputeBar.cpp", bar, "hstring StoredOfIncluded(const ComputeBarLook& look) {")
	ProvideRequire(t, "StoredOfIncluded", sizes, `Say("compute_storage_used_of", SizeInSentence(look.storageUsedByteCount),`)
	if strings.Contains(bar, "FormatByteCount") {
		t.Error("the storage is written in the transfer balance's units, and Storage says another number")
	}
	// the storage's own green, no part's color twice in any theme
	kit := stripXamlComments(ReadAppSource(t, "Sidecar/Kit/Kit.xaml"))
	brushes := regexp.MustCompile(`x:Key="KitCompute(StorageUsed|StorageLeft|Used|SetAside|Track)Brush" Color="([^"]+)"`).FindAllStringSubmatch(kit, -1)
	if len(brushes) != 15 {
		t.Fatalf("Kit.xaml has %d brushes for the bar's five parts, expected them in three dictionaries", len(brushes))
	}
	for theme := 0; theme < 3; theme++ {
		seen := map[string]string{}
		for _, brush := range brushes[5*theme : 5*theme+5] {
			if other, twice := seen[brush[2]]; twice {
				t.Errorf("dictionary %d draws %s and %s in the same color %s", theme, other, brush[1], brush[2])
			}
			seen[brush[2]] = brush[1]
		}
	}

	screen := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/BalanceScreen.cpp"))
	balance := DefinitionBody(t, "BalanceScreen.cpp", screen, "void AddBalance(Items& items) {")
	ProvideRequireOrder(t, "BalanceScreen::AddBalance", balance, "if (bar.shown) AddBar(items, bar);", `{.key = "balance",`)
	begins := DefinitionBody(t, "BalanceScreen.cpp", screen, "void AddBar(Items& items, const ComputeBarLook& bar) {")
	ProvideRequireOrder(t, "BalanceScreen::AddBar", begins, "parts_->Draw(bar);", "if (!bar.storageShown) return;")
	ProvideRequire(t, "BalanceScreen::AddBar", begins, `Loc("compute_storage_included")`, `Loc("compute_storage_first")`)
	ProvideRequireOrder(t, "BalanceScreen::AddBar", begins, "kit::End::Go(StoredOfIncluded(bar))", `context().open({"ST3", ""});`)
}

// The credits are a page of T7 beside the activity: read only while open, each kind and
// each state in words, and no row for who may not see them.
func TestComputeCredits(t *testing.T) {
	screen := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/BalanceScreen.cpp"))
	kinds := DefinitionBody(t, "BalanceScreen.cpp", screen, "hstring CreditKindWords(const std::string& kind) {")
	for kind, key := range map[string]string{"Bought": "compute_credit_bought", "Plan": "compute_credit_plan",
		"Promotion": "compute_credit_promotion", "Adjustment": "compute_credit_adjustment", "Paygo": "compute_tier_paygo"} {
		ProvideRequire(t, "CreditKindWords", kinds, `if (kind == urnet::SidecarComputeCredit`+kind+`) return Loc("`+key+`");`)
	}
	// days that nobody could spend it add no credit: their line has no amount and no press
	row := DefinitionBody(t, "BalanceScreen.cpp", screen, "kit::Row CreditRow(const Credit& credit, std::function<void()> ask) {")
	extended, _, _ := strings.Cut(row, "kit::Row row{")
	ProvideRequire(t, "CreditRow", extended, "if (credit.kind == urnet::SidecarComputeCreditExtended) {",
		`SayCount("compute_credit_extended", credit.extended_days, credit.extended_days)`, "return {")
	if strings.Contains(extended, "End::") || strings.Contains(extended, "press") || strings.Contains(extended, "nano_usd") {
		t.Error("the line of an extension has an amount or something to press")
	}
	states := DefinitionBody(t, "BalanceScreen.cpp", screen, "hstring CreditStateWords(const Credit& credit) {")
	for state, words := range map[string]string{"Open": "return left;", "Used": `Loc("compute_credit_used")`,
		"Expired":  `Say("compute_credit_expired", BalanceIn(credit.expired_nano_usd))`,
		"Refunded": `Say("compute_credit_refunded", BalanceIn(credit.refunded_nano_usd)), left}`,
		"Reversed": `Loc("compute_credit_reversed")`} {
		ProvideRequireOrder(t, "CreditStateWords", states, "credit.state == urnet::SidecarComputeCredit"+state, words)
	}
	ProvideRequire(t, "HasCredits", DefinitionBody(t, "BalanceScreen.cpp", screen, "bool HasCredits(const Snapshot& now) {"),
		"urnet::SidecarReadNotAllowed", "urnet::SidecarReadUnavailable")
	ProvideRequireOrder(t, "BalanceScreen.cpp", screen, "if (HasCredits(*shown_)) {", "ShowList(OpenList::Credits);")
	ProvideRequire(t, "TellOpen", DefinitionBody(t, "BalanceScreen.cpp", screen,
		"static void TellOpen(const Controller& controller, OpenList list) {"),
		"controller.setActivityShown(list == OpenList::Activity);", "controller.setCreditsShown(list == OpenList::Credits);")
	ProvideRequire(t, "DrawCredits", DefinitionBody(t, "BalanceScreen.cpp", screen, "void DrawCredits() {"),
		"compute_credits_none", "compute_credits_unread", "compute_credits_not_allowed", "shown_->credit_read")
}

// A payment under way, its draft and its suggestion are the sdk's to keep, on the disk before a page opens: the
// shell writes nothing of them, and a device that couldn't save one says so.
func TestComputePlansKeepNothingThemselves(t *testing.T) {
	plans := StripComments(ReadAppSource(t, "Sidecar/Shell/Plans.cpp"))
	for _, gone := range []string{"StorageRoot(", "CreateFileW(", "ofstream", "savedState(", "restoreState("} {
		if strings.Contains(plans, gone) {
			t.Errorf("Plans.cpp has %s: a payment is kept by the sdk alone", gone)
		}
	}
	words := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/PlanWords.cpp"))
	ProvideRequire(t, "ErrorWords", DefinitionBody(t, "PlanWords.cpp", words, "hstring ErrorWords(const std::string& errorId, const hstring& other) {"),
		`if (errorId == urnet::SidecarComputeErrorNotKept) return Loc("compute_pay_not_kept");`)
}

// The Compute plans can wait for enclaves while credit is on sale (decision 1533): the button
// and a payment that was refused for it say so, and never that credit isn't on sale.
func TestComputePlansClosed(t *testing.T) {
	words := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/PlanWords.cpp"))
	ProvideRequire(t, "ErrorWords", DefinitionBody(t, "PlanWords.cpp", words, "hstring ErrorWords(const std::string& errorId, const hstring& other) {"),
		`if (errorId == urnet::SidecarComputeErrorPlansClosed) return Loc("compute_plans_closed");`)
	ProvideRequire(t, "ReasonWords", DefinitionBody(t, "PlanWords.cpp", words, "hstring ReasonWords(const std::string& reason) {"),
		`if (reason == urnet::SidecarComputeReasonPlansClosed) return Loc("compute_plans_closed");`)
}

// The refund of a credit, over T7's Credits (DESIGN-COMPUTE 9.12, decision 1459). What
// each state says and sends is Core/RefundLook.h, run by sidecar-core-tests.cpp; this is
// how the screen draws it and what it calls.
func TestComputeCreditRefund(t *testing.T) {
	screen := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/BalanceScreen.cpp"))
	body := func(signature string) string { return DefinitionBody(t, "BalanceScreen.cpp", screen, signature) }
	// a member's, which ends inside its class
	member := func(signature string) string {
		t.Helper()
		_, after, found := strings.Cut(screen, "  "+signature+"\n")
		inside, _, ended := strings.Cut(after, "\n  }\n")
		if !found || !ended {
			t.Fatalf("BalanceScreen.cpp no longer defines %s; update this contract", signature)
		}
		return inside
	}

	inOrder := func(name, source string, steps ...string) {
		t.Helper()
		at := 0
		for _, step := range steps {
			next := strings.Index(source[at:], step)
			if next < 0 {
				t.Errorf("%s: no %q after what stands before it", name, step)
				return
			}
			at += next + len(step)
		}
	}

	// the row itself is the way in, and only where somebody gives the credit back
	row := body("kit::Row CreditRow(const Credit& credit, std::function<void()> ask) {")
	inOrder("CreditRow", row,
		"const bool isByCard = credit.refund_by == urnet::SidecarComputeRefundByCard;",
		`isByCard ? Say("compute_refund_until", InSentence(DayText(credit.refund_until_millis)))`,
		"if (!isByCard && !IsStoreRefund(credit.refund_by)) {", "row.end = kit::End::Value(added);", "return row;",
		"row.end = kit::End::Go(added);", "row.press = std::move(ask);")
	ask := member("void AskRefund(const std::string& key, const std::string& by) {")
	inOrder("AskRefund", ask, "if (IsStoreRefund(by)) {", "ShowStore(by);", "return;", "c.openRefund(key);")

	// each call to the controller has one place
	for _, call := range []string{"openRefund(", "sendRefund(", "closeRefund("} {
		if count := strings.Count(screen, call); count != 1 {
			t.Errorf("BalanceScreen.cpp calls %s) in %d places, not in one", call, count)
		}
	}
	// what is sent is the revision of the amount that is drawn, and closing sends nothing else
	sheet := member("SheetParts RefundSheet() {")
	inOrder("RefundSheet", sheet, "const RefundLook look = RefundLookOf(*shown_->refund);",
		`Loc("compute_refund_title")`, "RefundSaidWords(look)", "if (look.asks)", `"compute_refund_card"`,
		"if (look.saysStays)", `"compute_refund_stays"`, "if (look.saysAfter)", `"compute_refund_after"`,
		"revision = look.revision", "c.sendRefund(revision);", ".busy = look.busy",
		`if (look.finished) sheet.leave = Loc("done");`)
	if end := strings.TrimSpace(member("void EndRefund() {")); end != "Act([](const Controller& c) { c.closeRefund(); });" {
		t.Errorf("leaving the question does more than close it: %s", end)
	}
	ProvideRequire(t, "DrawRefund", member("void DrawRefund() {"), "shown_ && shown_->refund && shown_->refund->open")
	if strings.Contains(sheet+ask, "refresh()") {
		t.Error("the sdk reads the balance and the credits again after a refund, not the app")
	}

	said := body("hstring RefundSaidWords(const RefundLook& look) {")
	for state, words := range map[string]string{"Done": `Say("compute_refund_done", BalanceIn(look.amountNanoUsd))`,
		"Unknown": `Loc("compute_refund_unknown")`, "Changed": `Loc("compute_refund_changed")`,
		"NotRefundable": `Loc("compute_refund_none")`, "NotAllowed": `Loc("compute_refund_not_allowed")`,
		"Failed": `Loc("compute_refund_failed")`} {
		ProvideRequire(t, "RefundSaidWords", said, "case RefundLook::Said::"+state+": return "+words+";")
	}

	// a store's sheet opens the store's page, and asks our own server for nothing
	store := member("static SheetParts StoreSheet(const std::string& by) {")
	ProvideRequire(t, "StoreSheet", store, `Loc("compute_refund")`, "urnet::SidecarComputeRefundAppStoreUrl",
		"urnet::SidecarComputeRefundGooglePlayUrl", "OpenLink(page);", `Loc("compute_refund_app_store")`,
		`Loc("compute_refund_google_play")`, `Loc("compute_refund_app_store_open")`,
		`Loc("compute_refund_google_play_open")`)
	if strings.Contains(store, "Act(") {
		t.Error("a store's refund goes through the controller")
	}
	// Return alone refunds nothing: the kit's sheet has no default button
	ProvideRequire(t, "Kit.cpp", StripComments(ReadAppSource(t, "Sidecar/Kit/Kit.cpp")),
		"dialog.DefaultButton(controls::ContentDialogButton::None);")
}

// Pay as you go over T7 (DESIGN-COMPUTE 48.9). What each state offers and says is
// Core/PaygoLook.h, run by sidecar-core-tests.cpp; this is how the page draws it, what it
// calls, and when the shared controller reads and closes.
func TestComputePaygo(t *testing.T) {
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/PaygoPage.cpp"))
	body := func(signature string) string { return DefinitionBody(t, "PaygoPage.cpp", page, signature) }
	inOrder := func(name, source string, steps ...string) {
		t.Helper()
		at := 0
		for _, step := range steps {
			next := strings.Index(source[at:], step)
			if next < 0 {
				t.Errorf("%s: no %q after what stands before it", name, step)
				return
			}
			at += next + len(step)
		}
	}

	// from top to bottom, each part by its own field
	inOrder("Items", body("std::vector<kit::Item> PaygoPage::Items() {"), "ViewOfRead(paygo->read, words)", "c.refresh();",
		"if (look.state == PaygoState::None) return items;", "PaygoStateSays(", "if (look.refused != PaygoRefused::None) {",
		`AddSaid(items, "paygo-refused", RefusedWords(look.refused), kit::Tone::Danger);`, "if (look.paysInvoice) {",
		`Loc("compute_paygo_pay")`, `Say("site_compute_paygo_rule", BalanceIn(paygo->block_nano_usd))`,
		"paygo->threshold_nano_usd", "paygo->bill_at_nano_usd", "paygo->cap_nano_usd",
		"if (look.turnsOn) {", `Loc("site_compute_paygo_setup")`, "Open(urnet::SidecarComputePaygoOn);",
		"if (look.turnsOff) {", `Loc("site_compute_paygo_stop")`, "Open(urnet::SidecarComputePaygoOff);",
		"if (look.onWeb) {", `Loc("compute_paygo_on_web")`, "c.openPaygoWeb();",
		"if (look.reason != PaygoLook::Reason::None) {", `Loc("site_compute_paygo_role")`, `Loc("site_compute_paygo_closed")`,
		"if (look.opensBilling) {", `Loc("compute_billing_open")`, "if (look.billingBusy) {",
		"if (look.pageFailed != PaygoLook::PageFailed::None) {", `Loc("compute_billing_none")`, `Loc("compute_manage_failed")`)
	// and none of those words anywhere else, where a store's build could show them
	for word, count := range map[string]int{`"compute_paygo_on_web"`: 1, `"compute_paygo_pay"`: 1,
		`"compute_billing_open"`: 2, `"site_compute_paygo_setup"`: 2} {
		if got := strings.Count(page, word); got != count {
			t.Errorf("PaygoPage.cpp says %s in %d places, want %d", word, got, count)
		}
	}

	// it goes by itself once it is done, and says nothing of success
	inOrder("DrawAsk", body("void PaygoPage::DrawAsk() {"), `if (look.ends) context_.plans->Act([](const Controller& c) { c.askPaygo(""); });`,
		"look.kind != PaygoAskLook::Kind::None && !look.ends;", "ask_.Show(over_, context_,")
	inOrder("AskSheet", body("SheetParts PaygoPage::AskSheet() {"), "PaygoErrorWords(look.kind, look.errorId), kit::Tone::Danger",
		`Loc("compute_paygo_opened"), kit::Tone::Info`, `Loc("compute_paygo_off_unknown"), kit::Tone::Caution`,
		"revision = look.revision", "c.sendPaygo(revision);", "sheet.canLeave = !look.busy;",
		"AddForm(sheet, look, paygo);", ".enabled = look.canSend()", `Loc("site_compute_paygo_owed")`,
		`isAgain ? Loc("try_again") : Loc("turn_off")`, ".enabled = look.canSend()")
	form := body("void PaygoPage::AddForm(SheetParts& sheet, const PaygoAskLook& look, const Paygo& paygo) {")
	inOrder("AddForm", form, ".text = winrt::to_hstring(text)", ".fill = look.busy ? 2 : 1,", ".enabled = !look.busy", "if (look.limit == limit) {",
		"typed.line = LimitWords(look);", "c.setPaygoLimit(limitId, text);",
		"ask.threshold_text, Limit::Threshold,", "urnet::SidecarComputePaygoThreshold", "ask.bill_at_text, Limit::BillAt,",
		"urnet::SidecarComputePaygoBillAt", "ask.cap_text, Limit::Cap, urnet::SidecarComputePaygoCap",
		`Say("site_compute_paygo_blocks"`)
	errors := body("hstring PaygoErrorWords(PaygoAskLook::Kind kind, const std::string& errorId) {")
	for id, key := range map[string]string{"OfferChanged": "compute_paygo_changed", "MayNotBuy": "site_compute_paygo_role",
		"SalesClosed": "site_compute_paygo_closed", "InvoiceUnpaid": "site_compute_paygo_failed", "Guest": "compute_pay_guest",
		"SignInAgain": "api_error_sign_in_again", "Offline": "compute_pay_offline", "Busy": "compute_redeem_rate_limited",
		"NoBrowser": "compute_manage_failed"} {
		ProvideRequire(t, "PaygoErrorWords", errors, "if (errorId == urnet::SidecarComputeError"+id+`) return Loc("`+key+`");`)
	}

	ProvideRequire(t, "PaygoErrorWords", errors, "if (refused != PaygoRefused::None) return RefusedWords(refused);")
	refused := body("hstring RefusedWords(PaygoRefused refused) {")
	ProvideRequire(t, "RefusedWords", refused, `return refused == PaygoRefused::Card ? Loc("site_compute_paygo_refused_card")`)
	ProvideRequire(t, "RefusedWords", refused, `: Loc("site_compute_paygo_refused_changed");`)

	// T7 opens the page from its row, shows it alone, and closes it with itself
	screen := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/BalanceScreen.cpp"))
	inOrder("BalanceScreen.cpp", screen, "~BalanceScreen() override {", "if (paygoShown_) context().plans->ClosePaygo();",
		"void OpenController() {", "context().plans->OpenForBalance();", "void ShowList(OpenList list) {",
		"if (list != OpenList::None && paygoShown_) context().plans->ClosePaygo();",
		"PaygoRowOf(now.paygo_state, paygo && paygo->shows_off);", "if (state == PaygoState::None) return;",
		"context().plans->OpenPaygo();", "void DrawPaygo() {",
		`OpenInner("paygo", Loc("compute_tier_paygo"), [this] { context().plans->ClosePaygo(); });`)

	// what the person did on the card company's page is asked for as they come back, and a
	// sidecar that comes meanwhile takes nothing of the page away
	plans := StripComments(ReadAppSource(t, "Sidecar/Shell/Plans.cpp"))
	inOrder("Plans::OnReturn", DefinitionBody(t, "Plans.cpp", plans, "void Plans::OnReturn() {"),
		"if (!snapshot || (snapshot->sheet.empty() && !isPaygoOpen())) return;", "controller.refresh();")
	ProvideRequire(t, "Plans::isPaying", DefinitionBody(t, "Plans.cpp", plans, "bool Plans::isPaying() const {"),
		"isPaygoOpen()")
	for signature, does := range map[string]string{"void Plans::OpenPaygo() {": "controller.openPaygo(); }, Needs::SignIn);",
		"void Plans::ClosePaygo() {":     "Act([](const Controller& controller) { controller.closePaygo(); });",
		"void Plans::OpenForBalance() {": "if (!openedFor_ && !openedAlone_) OpenAlone();"} {
		ProvideRequire(t, signature, DefinitionBody(t, "Plans.cpp", plans, signature), does)
	}
}

// A sentence with an amount in it has its place for one in every language: std::vformat
// throws at a place with a name, and the app would end as the page opens.
func TestComputeSentencesTakeTheirAmounts(t *testing.T) {
	keys := map[string]bool{}
	for _, name := range []string{"PaygoPage.cpp", "BalanceScreen.cpp"} {
		source := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/"+name))
		for _, said := range regexp.MustCompile(`\bSay\("([a-z0-9_]+)"`).FindAllStringSubmatch(source, -1) {
			keys[said[1]] = true
		}
	}
	if len(keys) < 20 {
		t.Fatalf("found %d sentences with a value in them, want at least 20", len(keys))
	}
	files, err := filepath.Glob(filepath.Join(RepositoryRoot(t), "app", "src", "App", "Strings", "*", "Resources.resw"))
	if err != nil || len(files) < 30 {
		t.Fatalf("found %d languages: %v", len(files), err)
	}
	entry := regexp.MustCompile(`(?s)<data name="([a-z0-9_]+)"[^>]*>\s*<value>(.*?)</value>`)
	named := regexp.MustCompile(`\{[^}0-9]`)
	for _, file := range files {
		source, err := os.ReadFile(file)
		if err != nil {
			t.Fatal(err)
		}
		for _, text := range entry.FindAllStringSubmatch(string(source), -1) {
			if keys[text[1]] && (named.MatchString(text[2]) || !strings.Contains(text[2], "{")) {
				t.Errorf("%s, %s: %q has no place that Say fills", filepath.Base(filepath.Dir(file)), text[1], text[2])
			}
		}
	}
}

// Who bills, and so what may be bought or turned on here, follows how the build reached
// the person, in every controller that sells. No setting has a word in it.
func TestComputeBuildIsTheBuildsOwn(t *testing.T) {
	for _, file := range []string{"Sidecar/Shell/Plans.cpp", "Sidecar/Areas/Compute/BalanceScreen.cpp",
		"Sidecar/Areas/Account/TeamPlanScreen.cpp"} {
		source := StripComments(ReadAppSource(t, file))
		if got, own := strings.Count(source, ".setBuild("), strings.Count(source, ".setBuild(urnet::ClientDistributionWindows, false)"); got != 1 || own != 1 {
			t.Errorf("%s: %d calls of setBuild, %d with this build's own distribution, want 1 and 1", file, got, own)
		}
	}
	words := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/PlanWords.cpp"))
	ProvideRequire(t, "PlanWords.cpp", words, `if (errorId == urnet::SidecarComputeErrorHold) return Loc("compute_hold_refused");`)
	team := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/TeamPlanScreen.cpp"))
	if got := strings.Count(team, `if (reason == urnet::SidecarTeamReasonElsewhere) return Loc("compute_plan_change_there");`); got != 2 {
		t.Errorf("TeamPlanScreen.cpp says in %d places that the plan is billed elsewhere, want 2", got)
	}
}

// What costs money may ask for the account's own sign-in first (Core/AccountSignIn.h). The app
// opens it for the sdk's handoff alone, which only a person's press makes: never as a sheet
// opens, nor by the field that says why.
func TestComputeAccountSignIn(t *testing.T) {
	plans := StripComments(ReadAppSource(t, "Sidecar/Shell/Plans.cpp"))
	do := DefinitionBody(t, "Plans.cpp", plans, "void Plans::Do(")
	ProvideRequireOrder(t, "Plans::Do", do, "handoff.kind == urnet::SidecarComputeHandoffAccountSignIn", "callbacks_.signInToAccount(")
	ProvideRequireOrder(t, "Plans::Do", do, "callbacks_.signInToAccount(", "answered(MoneySignInOutcome(kept));")
	if strings.Count(plans, "signInToAccount(") != 1 {
		t.Error("the plans open the account's sign-in in more than one place")
	}
	for _, name := range []string{"PlanSheet.cpp", "PlanWords.cpp", "PaygoPage.cpp", "BalanceScreen.cpp"} {
		if strings.Contains(StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/"+name)), "signInToAccount") {
			t.Errorf("%s opens the account's sign-in by itself", name)
		}
	}

	words := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/PlanWords.cpp"))
	_, waits, _ := strings.Cut(DefinitionBody(t, "PlanWords.cpp", words, "PlanSays SaysOf("), "state == urnet::SidecarComputePurchaseAccountSignIn")
	waits, _, _ = strings.Cut(waits, "\n  }\n")
	if !strings.Contains(waits, `Loc("compute_buy_sign_in")`) || !strings.Contains(waits, `Loc("api_error_sign_in_again")`) || strings.Contains(waits, ".money") {
		t.Error("a purchase that waits for the account's sign-in says something of money, or not why")
	}
	sheet := StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/PlanSheet.cpp"))
	ProvideRequireOrder(t, "PlanSheet::AddFoot", DefinitionBody(t, "PlanSheet.cpp", sheet, "void PlanSheet::AddFoot("),
		"if (button.account_sign_in_first)", "sheet.action = {.label = ButtonWords(now.sheet, button)")
	paygo := DefinitionBody(t, "PaygoPage.cpp", StripComments(ReadAppSource(t, "Sidecar/Areas/Compute/PaygoPage.cpp")), "std::vector<kit::Item> PaygoPage::Items() {")
	for _, button := range []string{"if (look.paysInvoice) {", "if (look.turnsOn) {", "if (look.turnsOff) {", "if (look.opensBilling) {"} {
		ProvideRequireOrder(t, "PaygoPage::Items", paygo, "if (look.signsInFirst)", button)
	}

	// the window answers in every case: kept, Back, signed out, and where it can't be shown
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	open := DefinitionBody(t, "MainWindow.xaml.cpp", window, "bool MainWindow::OpenAccountSignIn(")
	ProvideRequireOrder(t, "MainWindow::OpenAccountSignIn", open, "if (accountSignInOpen_ || sheetOpen_) return false;", "login_->BeginAccountSignIn(whyKey,")
	closed := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::CloseAccountSignIn(bool kept)")
	ProvideRequireOrder(t, "MainWindow::CloseAccountSignIn", closed, "if (!kept) {", "if (closed) closed(false);")
	ProvideRequireOrder(t, "MainWindow::CloseAccountSignIn", closed, "if (closed) closed(false);", "if (closed) closed(true);")
	if !strings.Contains(window, "if (!self || !self->OpenAccountSignIn(whyKey, ended)) ended(std::nullopt);") {
		t.Error("a sign-in that can't be shown leaves the plans waiting")
	}
}
