// SPDX-License-Identifier: MPL-2.0

package tests

import (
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
	ProvideRequireOrder(t, "ComputeBar::Draw", draw, "if (!look.shown) return;", "DrawParts(look);")
	// an app that has none reads nothing of the kit
	ProvideRequire(t, "ComputeBar::Draw", draw, "if (look.shown && !amount_) Build();")
	if strings.Count(bar, "kit::Load();") != 1 ||
		!strings.Contains(DefinitionBody(t, "ComputeBar.cpp", bar, "void ComputeBar::Build() {"), "kit::Load();") {
		t.Error("the bar reads the kit's styles before it shows")
	}
	words := DefinitionBody(t, "ComputeBar.cpp", bar, "void ComputeBar::DrawWords(const ComputeBarLook& look) {")
	for name, body := range map[string]string{"ComputeBar::DrawParts": DefinitionBody(t, "ComputeBar.cpp", bar,
		"void ComputeBar::DrawParts(const ComputeBarLook& look) {"), "ComputeBar::DrawWords": words} {
		if strings.Contains(body, "Visibility(") {
			t.Errorf("%s hides a part of the bar, and the page moves when it comes back", name)
		}
	}
	// one button with one name; every word in it is hidden from a screen reader
	ProvideRequire(t, "ComputeBar::DrawWords", words, `Say("compute_bar_label",`, "SetName(root_, name);", `Loc("loading")`)
	if made, hidden := strings.Count(bar, "kit::MakeText("), strings.Count(bar, "HideFromReader(block);"); made != 1 || hidden != 1 {
		t.Errorf("the bar makes text in %d places and hides it in %d", made, hidden)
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

// A press opens the compute balance's page from each place, in every state of the app, and
// Back is the same place again: the bar itself, the introduction's step, or the sheet.
func TestComputeBarOpensItsPageAndComesBack(t *testing.T) {
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	open := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OpenComputeBalance(std::function<void()> returned) {")
	// over the destination in the shell; by itself without one, and over the introduction
	ProvideRequireOrder(t, "OpenComputeBalance", open,
		"if (sidecarShell_ && computePlans_ && !computePlans_->isPaying()) computePlans_.reset();", "if (sidecarShell_ && !introduces")
	ProvideRequire(t, "OpenComputeBalance", open, "const bool introduces = onboarding_ && onboarding_->Visible();",
		"if (sidecarShell_ && !introduces && !computePlans_) {",
		`sidecarShell_->OpenOver({"T7", ""}, std::move(returned));`,
		"OpenComputePage(urnw::sidecar::compute::MakeBalance, std::move(returned));")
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
	// nothing of one person's stays over the next one's window
	ProvideRequireOrder(t, "ApplyAuthState", DefinitionBody(t, "MainWindow.xaml.cpp", window,
		"void MainWindow::ApplyAuthState(urnw::AuthState state, std::string const& error) {"), "EndComputeOfOthers();", "ApplyLoginRoot();")
	ProvideRequireOrder(t, "~MainWindow", DefinitionBody(t, "MainWindow.xaml.cpp", window, "MainWindow::~MainWindow() {"),
		"computePage_.reset();", "sidecarShell_.reset();")
}

// The page and what it sells are there with no sidecar set up; only a machine of the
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
	ProvideRequireOrder(t, "MoveComputePage", DefinitionBody(t, "MainWindow.xaml.cpp",
		StripComments(ReadAppSource(t, "MainWindow.xaml.cpp")), "void MainWindow::MoveComputePage() {"),
		"computePlans_->isPaying()) return;", "computePlans_.reset();")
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
