// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The connect page's Optimize row (owner, 2026-12-26: "a subtle "optimize"
// button under "connected to N providers" on the connect screen"; "the
// optimize button should run the speed test and remove slow providers in one
// tap, and have a spinner to show the overall progress"). Whether it shows,
// its state, progress, result and text are the sdk's: the app draws the
// snapshot and hands the tap back.

// What the row draws of each snapshot, compiled and run
// (tools/optimize-tests.cpp).
func TestOptimizeRowDrawsTheSnapshot(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the optimize tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "optimize-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "optimize-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build the optimize tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("optimize: %v\n%s", err, output)
	}
	ProvideRequire(t, "App.vcxproj", ReadAppSource(t, "App.vcxproj"),
		`<ClCompile Include="OptimizeRow.cpp" />`, `<ClInclude Include="OptimizeRow.h" />`,
		`<ClInclude Include="OptimizePresentation.h" />`)
	// the states and results it reads are the sdk's names, checked where the
	// sdk's header is: the page's static_asserts
	page := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	for _, name := range []string{"OptimizeStateHidden", "OptimizeStateWaiting", "OptimizeStateReady",
		"OptimizeStateRunning", "OptimizeStateDone", "OptimizeResultRemoved", "OptimizeResultNone",
		"OptimizeResultFailed"} {
		if !regexp.MustCompile(`static_assert\(std::string_view\(urnet::` + name + `\) == optimize::k\w+\);`).MatchString(page) {
			t.Errorf("ConnectPage.cpp does not hold optimize:: to urnet::%s", name)
		}
	}
}

// In the first pane's status block at every width, under the headline and the
// provider count, which shows in one place at a time: pane C's row, or while
// that pane is folded this line, over the same providers sheet.
func TestOptimizeRowIsUnderTheProviderCount(t *testing.T) {
	page := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	build := DefinitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::BuildOptimizeRow() {")
	quitRequireSequence(t, "ConnectPage::BuildOptimizeRow", build,
		regexp.QuoteMeta("w_.StatusText().Parent().try_as<Controls::StackPanel>();"),
		regexp.QuoteMeta("self->connect().OnProviderCountClick(nullptr, nullptr);"),
		regexp.QuoteMeta("status.Children().Append(statusCountLine_);"),
		regexp.QuoteMeta("Sdk().StartOptimize();"),
		regexp.QuoteMeta("status.Children().Append(optimizeRow_->root());"),
		// the handler first, so a change between the two is not missed
		regexp.QuoteMeta("Sdk().SetOptimizeHandler("),
		regexp.QuoteMeta("ApplyOptimize(Sdk().Optimize());"))
	initialize := DefinitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::Initialize() {")
	ProvideRequire(t, "ConnectPage::Initialize", initialize, "BuildOptimizeRow();")
	// the status block is the headline's panel, over the hero
	xaml := ReadAppSource(t, "MainWindow.xaml")
	ProvideRequireOrder(t, "MainWindow.xaml", xaml, `<TextBlock x:Name="StatusText"`, `<StackPanel x:Name="PostQuantumNoticeActions"`)
	ProvideRequireOrder(t, "MainWindow.xaml", xaml, `<StackPanel x:Name="PostQuantumNoticeActions"`, `<Button x:Name="ConnectHero"`)

	fold := DefinitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplyPaneCFolded(bool folded) {")
	quitRequireSequence(t, "ConnectPage::ApplyPaneCFolded", fold,
		regexp.QuoteMeta("statusCountLine_.Visibility(folded ? Visibility::Visible : Visibility::Collapsed);"),
		// also before the fold's doors are built
		regexp.QuoteMeta("if (!foldDoorHost_) return;"))
	quitForbid(t, "ConnectPage::ApplyPaneCFolded", fold, "Optimize stays in the first pane at every width", "optimizeRow_")
	stats := DefinitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplyStats(urnw::LiveStats const& stats) {")
	quitRequireSequence(t, "ConnectPage::ApplyStats", stats,
		regexp.QuoteMeta(`urnw::Plural("connected_provider_count", stats.providerCount)`),
		regexp.QuoteMeta("ApplyStatusCount(providerCount);"))
}

// The page hands the row the snapshot whole and decides nothing; the row acts
// only where the snapshot takes a tap.
func TestOptimizeRowDecidesNothing(t *testing.T) {
	page := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	apply := DefinitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplyOptimize(urnet::OptimizeSnapshot const& snapshot) {")
	ProvideRequire(t, "ConnectPage::ApplyOptimize", apply,
		"row.shown = snapshot.Shown;", "row.state = snapshot.State;", "row.canTap = snapshot.CanTap;",
		"row.progress = snapshot.Progress;", "row.automatic = snapshot.Automatic;", "row.result = snapshot.Result;",
		"snapshot.RemovedCount", "row.textKey = snapshot.TextKey;", "optimizeRow_->Apply(row);")
	quitForbid(t, "ConnectPage::ApplyOptimize", apply, "the state is the sdk's",
		"connected_", "health_", "providerCount_", "connectStatus_")

	row := StripComments(ReadAppSource(t, "OptimizeRow.cpp"))
	// noted before the call, so the run it starts is announced
	quitRequireSequence(t, "OptimizeRow's tap", row,
		regexp.QuoteMeta("if (!optimize::RowFor(snapshot_).tap || !onTap) return;"),
		regexp.QuoteMeta("tapped_ = true;"),
		regexp.QuoteMeta("onTap();"))
	ProvideRequire(t, "OptimizeRow.cpp", row,
		"urnw::Plural(row.key, snapshot_.removedCount)",
		"Loc(row.key)",
		"ring_.Value(advanced::ProgressPercent(snapshot_.progress));")
	quitForbid(t, "OptimizeRow.cpp", row, "the sdk's timers are the only ones", "Timer", "Storyboard")
}

// The box is there in every state, empty or not, so nothing under it moves: an
// empty line is drawn clear, never collapsed, and then neither hit, focused
// nor read.
func TestOptimizeRowKeepsItsBox(t *testing.T) {
	row := StripComments(ReadAppSource(t, "OptimizeRow.cpp"))
	shows := DefinitionBody(t, "OptimizeRow.cpp", row, "void OptimizeRow::SetLineShows(Button const& line, bool shows) {")
	ProvideRequire(t, "OptimizeRow::SetLineShows", shows,
		"line.Opacity(shows ? 1 : 0);", "line.IsHitTestVisible(shows);", "line.IsTabStop(shows);",
		"shows ? peers::AccessibilityView::Content : peers::AccessibilityView::Raw")
	quitForbid(t, "OptimizeRow::SetLineShows", shows, "a collapsed line gives its height away", "Visibility(")
	quitForbid(t, "OptimizeRow.cpp", row, "a collapsed line gives its height away", "line_.Visibility(")
	page := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	count := DefinitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplyStatusCount(hstring const& count) {")
	ProvideRequire(t, "ConnectPage::ApplyStatusCount", count,
		"urnw::OptimizeRow::SetLineShows(statusCountLine_, !count.empty());")
	quitForbid(t, "ConnectPage::ApplyStatusCount", count, "a collapsed line gives its height away", "Visibility(")
	if !strings.Contains(ReadAppSource(t, "App.xaml"), `<Style x:Key="UrQuietLineButtonStyle" TargetType="Button">`) {
		t.Error("App.xaml has no UrQuietLineButtonStyle, which both lines wear")
	}
}

// To a screen reader the line is named with its words, with the percent while
// a run goes; it keeps the keyboard's focus as a tap turns it into the ring,
// so it is never disabled; and what the user should hear is raised.
func TestOptimizeRowReadsToAScreenReader(t *testing.T) {
	row := StripComments(ReadAppSource(t, "OptimizeRow.cpp"))
	ProvideRequire(t, "OptimizeRow.cpp", row,
		"AutomationProperties::SetLiveSetting(line_, peers::AutomationLiveSetting::Polite);",
		"AutomationProperties::SetAccessibilityView(ring_, peers::AccessibilityView::Raw);",
		"optimize::SpokenPercent(snapshot_.progress)",
		"AutomationProperties::SetHelpText(line_, hint);")
	quitForbid(t, "OptimizeRow.cpp", row, "a disabled control loses the focus", "IsEnabled(")
	apply := DefinitionBody(t, "OptimizeRow.cpp", row, "void OptimizeRow::Apply(optimize::Snapshot const& snapshot) {")
	// named before it is raised: the reader reads the name
	quitRequireSequence(t, "OptimizeRow::Apply", apply,
		regexp.QuoteMeta("optimize::Announces(snapshot_, snapshot, tapped_);"),
		regexp.QuoteMeta("if (snapshot.state != optimize::kStateReady) tapped_ = false;"),
		regexp.QuoteMeta("Draw();"),
		regexp.QuoteMeta("if (!announces) return;"),
		regexp.QuoteMeta("RaiseAutomationEvent(peers::AutomationEvents::LiveRegionChanged);"))
}

// The controller is open with the connect screen, on the session's device, as
// the Advanced panel's is; closing it never ends a run, which is the device's.
func TestOptimizeControllerFollowsTheConnectScreen(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	open := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::OpenOptimizeLocked() {")
	quitRequireSequence(t, "SdkHost::OpenOptimizeLocked", open,
		// the comments are blanked: tellPage false
		`CloseOptimizeLocked\(\s*false\);`,
		regexp.QuoteMeta("if (!device_) return;"),
		regexp.QuoteMeta("generation = ++optimizeGeneration_;"),
		regexp.QuoteMeta("optimizeHeard_ = false;"),
		regexp.QuoteMeta("device_->openOptimizeViewController()"),
		regexp.QuoteMeta("optimizeVc_ = vc;"),
		regexp.QuoteMeta("sub = vc->addListener("),
		// heard: the listener's
		`PushOptimize\(generation, std::move\(\*snapshot\),\s*true\);`,
		// none opened: the page is told, so no button stands that nothing answers
		`if \(!vc\) \{\s*CloseOptimizeLocked\(\s*true\);\s*return;`,
		regexp.QuoteMeta("vc->getSnapshot()"),
		// not heard: the open's read
		`PushOptimize\(generation, std::move\(\*snapshot\),\s*false\);`)
	closeLocked := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::CloseOptimizeLocked(bool tellPage) {")
	quitRequireSequence(t, "SdkHost::CloseOptimizeLocked", closeLocked,
		regexp.QuoteMeta("++optimizeGeneration_;"),
		regexp.QuoteMeta("vc.swap(optimizeVc_);"),
		regexp.QuoteMeta("sub.swap(optimizeVcSub_);"),
		regexp.QuoteMeta("sub.reset();"),
		regexp.QuoteMeta("vc->close();"),
		regexp.QuoteMeta("if (!tellPage) return;"),
		regexp.QuoteMeta("optimizeSnapshot_ = urnet::OptimizeSnapshot{};"),
		regexp.QuoteMeta("if (handler) handler(urnet::OptimizeSnapshot{});"))
	push := DefinitionBody(t, "SdkHost.cpp", host,
		"void SdkHost::PushOptimize(std::uint64_t generation, urnet::OptimizeSnapshot snapshot, bool heard) {")
	quitRequireSequence(t, "SdkHost::PushOptimize", push,
		regexp.QuoteMeta("std::scoped_lock publishLock(optimizePublishMutex_);"),
		regexp.QuoteMeta("if (generation != optimizeGeneration_) return;"),
		regexp.QuoteMeta("optimizeHeard_ = true;"),
		regexp.QuoteMeta("} else if (optimizeHeard_) {"),
		regexp.QuoteMeta("optimizeSnapshot_ = snapshot;"),
		regexp.QuoteMeta("if (handler) handler(std::move(snapshot));"))
	tap := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::StartOptimize() {")
	quitRequireSequence(t, "SdkHost::StartOptimize", tap,
		regexp.QuoteMeta(`PostWrite("optimize",`),
		regexp.QuoteMeta("vc = optimizeVc_;"),
		regexp.QuoteMeta("vc->optimize();"))
	quitForbid(t, "SdkHost::StartOptimize", tap, "the tap waits for no command", "lock(mutex_)")
	presentation := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::ClosePresentationLocked(bool sessionEnding) {")
	quitRequireSequence(t, "SdkHost::ClosePresentationLocked", presentation,
		`CloseOptimizeLocked\(\s*sessionEnding \|\| !device_\);`)
	drawer := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::SubscribeDrawer() {")
	ProvideRequire(t, "SdkHost::SubscribeDrawer", drawer, "OpenOptimizeLocked();")
	// the listener goes before the host's workers and its device
	ProvideRequire(t, "SdkHost.cpp's destructor", host, "optimize.swap(optimizeVcSub_);")
}
