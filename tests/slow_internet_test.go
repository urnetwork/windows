// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"regexp"
	"sort"
	"strings"
	"testing"
)

// What the app says about a slow internet connection (App/SlowInternet.h) as
// a C++ spec, with negative controls that rewrite a copy of the header; and
// its use, read with comments blanked: SdkHost's session-scoped feed gated on
// the remote, AppController's dwell, tray and balloon, the window's pill, the
// Settings toggle, and the store keys the windows app looks up.

// Execute the spec: the formats, the dwell, the tray's decision and one
// balloon per episode.
func TestSlowInternet(t *testing.T) {
	t.Parallel()
	project := ReadAppSource(t, "App.vcxproj")
	for _, item := range []string{
		`<ClInclude Include="SlowInternet.h" />`,
		`<ClInclude Include="SleepClock.h" />`,
		`<ClInclude Include="SlowInternetPill.h" />`,
		`<ClCompile Include="SlowInternetPill.cpp" />`,
	} {
		if !strings.Contains(project, item) {
			t.Errorf("App.vcxproj does not list %s", item)
		}
	}
	program := slowSpecProgram(t, "slow-internet-tests.cpp", "SlowInternet.h", nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("slow internet: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

func requireSlowInternetFailure(t *testing.T, old, replacement string, wants ...string) {
	t.Helper()
	requireSlowSpecFailure(t, "slow-internet-tests.cpp", "SlowInternet.h", func(source string) string {
		return replaceSlowOnce(t, "SlowInternet.h", source, old, replacement)
	}, wants...)
}

// The slow state at the first slow reading flaps with every blip.
func TestSlowInternetRejectsAppearingAtOnce(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "inline constexpr int64_t kDwellAppearMillis = 30'000;",
		"inline constexpr int64_t kDwellAppearMillis = 0;",
		"FAIL a steady slow level appears after 30 s", "FAIL blips never show")
}

// Without the minimum stay the slow state leaves with the first normal reading.
func TestSlowInternetRejectsNoMinimumStay(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "inline constexpr int64_t kDwellStayMillis = 60'000;",
		"inline constexpr int64_t kDwellStayMillis = 0;",
		"FAIL the stay and the recovered state")
}

// "Internet back to normal" for 3 s precedes the end.
func TestSlowInternetRejectsSkippingTheRecoveredState(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "inline constexpr int64_t kRecoveredMillis = 3'000;",
		"inline constexpr int64_t kRecoveredMillis = 0;",
		"FAIL the stay and the recovered state")
}

// A balloon on every tray update rather than once an episode.
func TestSlowInternetRejectsABalloonPerUpdate(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "      view.balloonDue = !facts.notified && facts.presentation.slowNow;\n",
		"      view.balloonDue = facts.presentation.slowNow;\n",
		"FAIL the tray decision", "FAIL one balloon per episode")
}

// A balloon for a level that was back to normal, and only held.
func TestSlowInternetRejectsABalloonForAHeldLevel(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "      view.balloonDue = !facts.notified && facts.presentation.slowNow;\n",
		"      view.balloonDue = !facts.notified;\n",
		"FAIL the tray decision", "FAIL no balloon for a level that is only held")
}

// An episode that ended as soon as nothing showed posted a balloon for each
// return of a connection that comes and goes.
func TestSlowInternetRejectsAnEpisodePerShowing(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "    if (!dwell_.episodeOpen()) notified_ = false;\n",
		"    if (presentation_.phase == Phase::Hidden) notified_ = false;\n",
		"FAIL a connection that comes and goes is one episode")
}

// Words from the last reading rather than the whole minute.
func TestSlowInternetRejectsWordsFromTheLastReading(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "      saysFallback_ = SaysFallback(nowMillis, fallback);\n",
		"      saysFallback_ = fallback;\n",
		"FAIL the words are of the whole minute", "FAIL sleep is not slow time")
}

// The words and the numbers of the normal reading through the minimum stay.
func TestSlowInternetRejectsTheNormalReadingsNumbers(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "      if (0 < depth) slowReading_ = *reading;\n",
		"      slowReading_ = *reading;\n",
		"FAIL the words are of the whole minute")
}

// Time asleep counted as slow: the first slow reading after a sleep showed.
func TestSlowInternetRejectsSleepAsSlowTime(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "    if (sleptMillis <= 0 || !slow_) return;\n",
		"    if (true || sleptMillis <= 0 || !slow_) return;\n",
		"FAIL sleep is not slow time", "FAIL a quiet minute asleep ends the episode")
}

// Time the app was frozen counted as slow.
func TestSlowInternetRejectsAFreezeAsSlowTime(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "    if (0 <= nextMillis_ && kFrozenMillis <= nowMillis - nextMillis_) {\n",
		"    if (false && 0 <= nextMillis_) {\n",
		"FAIL a frozen app is not slow time")
}

// The same sleep returned at every observation.
func TestSlowInternetRejectsASleepTakenTwice(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "    taken_ = total;\n    return slept;\n", "    return slept;\n",
		"FAIL the sleep is taken once")
}

// The slow state over a status that says something more urgent.
func TestSlowInternetRejectsTheSlowStateOverOtherStatuses(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "  if (!facts.connected) return view;\n", "",
		"FAIL the tray decision", "FAIL the balloon's conditions")
}

// An episode that never ends posts one balloon for good.
func TestSlowInternetRejectsAnEpisodeThatNeverEnds(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "    if (!dwell_.episodeOpen()) notified_ = false;\n", "",
		"FAIL one balloon per episode", "two episodes post two balloons (1)")
}

// Slow time older than the minute still counted.
func TestSlowInternetRejectsTheWholeHistory(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "    const int64_t windowStart = nowMillis - kDwellWindowMillis;\n",
		"    const int64_t windowStart = 0;\n",
		"FAIL the history ages out")
}

// Slow again while recovering hid the slow state first.
func TestSlowInternetRejectsHidingWhileRecovering(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t,
		"          Enter(Phase::Slow, nowMillis);\n        } else if (kRecoveredMillis <= nowMillis - since_) {",
		"          Enter(Phase::Hidden, nowMillis);\n        } else if (kRecoveredMillis <= nowMillis - since_) {",
		"FAIL slow again during the recovered state")
}

// 9,950 ms rounded into the one-decimal form read "10.0 s".
func TestSlowInternetRejectsTenPointZeroSeconds(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "  if (tenths < 100) {\n", "  if (millis < 10000) {\n",
		"FAIL the delay format", `9950 ms reads "10.0 s", not "10 s"`)
}

// A limited rate under 500 bit/s read "0 kb/s".
func TestSlowInternetRejectsZeroKilobits(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "static_cast<long long>(std::max<int64_t>(1, kilobits))",
		"static_cast<long long>(kilobits)",
		"FAIL the rate format", `1 bit/s reads "0 kb/s", not "1 kb/s"`)
}

// Equal delays drew the upload amber, as the worse.
func TestSlowInternetRejectsAWorseDirectionForEqualDelays(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "  if (downDelayMillis < upDelayMillis) return Direction::Up;",
		"  if (downDelayMillis <= upDelayMillis) return Direction::Up;",
		"FAIL each direction shows its delay", "FAIL a direction with no delay shows its limited rate")
}

// The worse direction by the limited rate rather than the standing delay.
func TestSlowInternetRejectsTheWorseDirectionByRate(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t,
		"  content.worse = WorseDirection(reading.upQueueDelayMillis, reading.downQueueDelayMillis);",
		"  content.worse = WorseDirection(reading.upBitsPerSecond, reading.downBitsPerSecond);",
		"FAIL a direction with no delay shows its limited rate")
}

// With room for one direction the better one stayed.
func TestSlowInternetRejectsKeepingTheBetterDirection(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t,
		"      content.down.clear();\n    } else {\n      content.up.clear();",
		"      content.up.clear();\n    } else {\n      content.down.clear();",
		"FAIL the better direction goes first, then the numbers", "FAIL the pill fits its room")
}

// Short of room, the numbers went before the better direction alone.
func TestSlowInternetRejectsDroppingBothDirectionsAtOnce(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "  if (width(one) <= room) return one;\n", "",
		"FAIL the pill fits its room")
}

// The reading going away read "Internet back to normal".
func TestSlowInternetRejectsARecoveryWhenTheReadingGoesAway(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "  if (!reading || !shown) return std::nullopt;",
		"  if (!shown) return std::nullopt;",
		"FAIL a reading that goes away is no recovery")
}

// With no network the slow content stayed up, or said "back to normal".
func TestSlowInternetRejectsShowingWithNoNetwork(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "  if (reading && reading->noNetwork) return std::nullopt;\n", "",
		"FAIL no network shows nothing")
}

// The pill stayed up under the can't-reach banner.
func TestSlowInternetRejectsThePillOverTheBanner(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "  if (hidden) return std::nullopt;\n",
		"  if (hidden && !reading) return std::nullopt;\n",
		"FAIL a reading that goes away is no recovery")
}

// The numbers re-read while the pill says "Internet back to normal", and on
// the tray's 30 s rather than the pill's 10 s.
func TestSlowInternetRejectsThePillsRefreshOutsideTheSlowContent(t *testing.T) {
	t.Parallel()
	requireSlowInternetFailure(t, "  return presenting && shown && !shown->recovered;",
		"  return presenting && shown;",
		"FAIL the pill refreshes while it shows the numbers")
	requireSlowInternetFailure(t, "inline constexpr int64_t kPillRefreshMillis = 10'000;",
		"inline constexpr int64_t kPillRefreshMillis = 30'000;",
		"FAIL the pill refreshes while it shows the numbers")
}

// SdkHost's feed: session-scoped (the tray follows it while the window is
// hidden), registered before its first read, read off mutex_ by the device's
// handle, shown only over a connected remote, and ended, as unavailable, with
// the session.
func TestSlowInternetSdkHostWiring(t *testing.T) {
	header := StripComments(ReadAppSource(t, "SdkHost.h"))
	ProvideRequire(t, "SdkHost.h", header,
		"using TransportDelayHandler = std::function<void(std::optional<slow::Reading>)>;",
		"void SetTransportDelayHandler(TransportDelayHandler h) { onTransportDelay_ = std::move(h); }",
		"void RefreshTransportDelay() { transportDelayReader_.Request(); }",
		"CoalescedWorker transportDelayReader_{[this] { ReadTransportDelayOnWorker(); }};")

	host := SdkHostSource(t)
	bootstrap := DefinitionBody(t, "SdkHost.cpp", host, "bool SdkHost::BootstrapSession(")
	quitRequireSequence(t, "SdkHost::BootstrapSession", bootstrap,
		regexp.QuoteMeta("BeginTransportDelay(generation, device_->handle());"),
		regexp.QuoteMeta("NoteTransportDelayRemote(generation, remoteConnected);"),
		regexp.QuoteMeta("subs_.push_back(device_->addRemoteChangeListener(remoteChanged));"),
		regexp.QuoteMeta("subs_.push_back(device_->addTransportDelayChangeListener("),
		regexp.QuoteMeta("NoteTransportDelay(generation, ReadingOf(*delay));"),
		regexp.QuoteMeta("transportDelayReader_.Request();"))
	if strings.Count(host, "addTransportDelayChangeListener(") != 1 {
		t.Error("SdkHost.cpp must subscribe the transport delay once, in the session's subs_")
	}
	requireNone(t, "SdkHost.cpp", host, "presentationSubs_.push_back(device_->addTransportDelayChangeListener")

	teardown := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::TeardownSessionLocked(bool stopTunnel, bool hold) {")
	quitRequireSequence(t, "SdkHost::TeardownSessionLocked", teardown,
		regexp.QuoteMeta("EndTransportDelay();"), regexp.QuoteMeta("subs_.clear();"))
	for _, signature := range []string{"SdkHost::~SdkHost(", "void SdkHost::QuitInOrder("} {
		quitRequireSequence(t, signature, functionBody(host, signature),
			regexp.QuoteMeta("transportDelayReader_.Stop();"), regexp.QuoteMeta("std::scoped_lock lock(mutex_);"))
	}

	// the sdk's word that the computer has no network reaches every surface:
	// the reading carries it, and the feed publishes nothing then
	reading := functionBody(host, "slow::Reading ReadingOf(const urnet::TransportDelay& delay) {")
	ProvideRequire(t, "SdkHost.cpp ReadingOf", reading, "reading.noNetwork = delay.NoNetwork;")
	publish := functionBody(host, "void SdkHost::PublishTransportDelayLocked() {")
	ProvideRequireOrder(t, "SdkHost::PublishTransportDelayLocked", publish,
		"value = transportDelayFeed_.Current();", "value = slow::ShownReading(value);")
	ProvideRequireOrder(t, "SdkHost::PublishTransportDelayLocked", publish,
		"value = slow::ShownReading(value);", "if (value == transportDelayPublished_) return;")

	reader := functionBody(host, "void SdkHost::ReadTransportDelayOnWorker(")
	quitRequireSequence(t, "SdkHost::ReadTransportDelayOnWorker", reader,
		regexp.QuoteMeta("device = transportDelayDevice_;"),
		regexp.QuoteMeta("char* json = urnet_device_get_transport_delay(device);"),
		regexp.QuoteMeta("urnet_free_string(json);"))
	quitForbid(t, "SdkHost::ReadTransportDelayOnWorker", reader,
		"the read runs off mutex_ and by the device's handle, so a teardown cannot free what it reads",
		"device_->", "lock(mutex_")

	// what the feed keeps and shows is RemoteFeed's (remote_feed_test.go)
}

// AppController: the feed marshalled to the UI thread, the dwell observed on
// every reading, tunnel status and timer, the tray's icon, tooltip and balloon
// decided through the header over the connection status, the timers stopped
// with the app, and the pill fed while the window presents.
func TestSlowInternetAppControllerWiring(t *testing.T) {
	app := appControllerSource(t)
	start := DefinitionBody(t, "AppController.cpp", app, "void AppController::Start() {")
	ProvideRequire(t, "AppController::Start", start,
		"sdk_.SetTransportDelayHandler([this](std::optional<slow::Reading> reading) {",
		"OnUi([this, reading] { OnTransportDelay(reading); });",
		"slowNotify_ = LoadAppPrefs().value(kSlowInternetNotifyPrefKey, true);",
		"slowTimer_.IsRepeating(false);",
		"slowRefreshTimer_.Interval(std::chrono::milliseconds(slow::kNumbersRefreshMillis));",
		"slowRefreshTimer_.Tick([this](auto const&, auto const&) {")
	// the words move with time as the numbers do
	refresh := quitSourceFrom(t, "AppController::Start", start, "slowRefreshTimer_.Tick(", "});")
	quitRequireSequence(t, "the slow refresh", refresh,
		regexp.QuoteMeta("sdk_.RefreshTransportDelay();"),
		regexp.QuoteMeta("ObserveSlowInternet();"),
		regexp.QuoteMeta("UpdateTray();"))
	ProvideRequireOrder(t, "AppController::Start", start, "sdk_.SetTransportDelayHandler(", "sdk_.Initialize()")
	ProvideRequire(t, "AppController.cpp", app, `constexpr char kSlowInternetNotifyPrefKey[] = "notify_slow_internet";`)
	notify := DefinitionBody(t, "AppController.cpp", app, "void AppController::SetSlowInternetNotify(bool on) {")
	ProvideRequire(t, "AppController::SetSlowInternetNotify", notify,
		"slowNotify_ = on;", "SaveAppPref(kSlowInternetNotifyPrefKey, on);")

	observe := DefinitionBody(t, "AppController.cpp", app, "void AppController::ObserveSlowInternet() {")
	quitRequireSequence(t, "AppController::ObserveSlowInternet", observe,
		regexp.QuoteMeta("if (facts.signedIn && facts.statusKnown && facts.tunnel == tray::Tunnel::Up) {"),
		regexp.QuoteMeta("reading = transportDelay_;"),
		// first the sleep since the last time, on the same clock
		regexp.QuoteMeta("const int64_t now = SteadyMillis();"),
		regexp.QuoteMeta("slowTray_.Slept(slowSleep_.Take(CountingMillis(), StoppingMillis()), now);"),
		regexp.QuoteMeta("const slow::Presentation presentation = slowTray_.Observe(reading, now);"),
		regexp.QuoteMeta("if (0 <= presentation.nextMillis) {"),
		regexp.QuoteMeta("const bool refreshing = presentation.phase == slow::Phase::Slow;"))
	// the clock that counts through a sleep, and the one that stops in it
	ProvideRequire(t, "SleepClock.h", StripComments(ReadAppSource(t, "SleepClock.h")),
		"int64_t CountingMillis() { return static_cast<int64_t>(::GetTickCount64()); }",
		"::QueryUnbiasedInterruptTime(&hundredNanos);",
		"return static_cast<int64_t>(hundredNanos / 10'000);")
	tunnel := DefinitionBody(t, "AppController.cpp", app, "void AppController::OnTunnelState(const proto::TunnelStatus& status) {")
	quitRequireSequence(t, "AppController::OnTunnelState", tunnel,
		regexp.QuoteMeta("lastTunnelStatus_ = status;"),
		regexp.QuoteMeta("ObserveSlowInternet();"),
		regexp.QuoteMeta("UpdateTray();"))
	delay := DefinitionBody(t, "AppController.cpp", app,
		"void AppController::OnTransportDelay(std::optional<slow::Reading> reading) {")
	quitRequireSequence(t, "AppController::OnTransportDelay", delay,
		regexp.QuoteMeta("transportDelay_ = std::move(reading);"),
		regexp.QuoteMeta("ObserveSlowInternet();"),
		regexp.QuoteMeta("UpdateTray();"),
		regexp.QuoteMeta("if (windowVisible_ && window_) {"),
		regexp.QuoteMeta("self->OnTransportDelayChanged(transportDelay_);"))

	update := DefinitionBody(t, "AppController.cpp", app, "void AppController::UpdateTray() {")
	quitRequireSequence(t, "AppController::UpdateTray", update,
		regexp.QuoteMeta("const tray::View view = tray::Decide(CurrentTrayFacts());"),
		regexp.QuoteMeta("slowTray_.Decide(view.status == tray::Status::Connected, slowNotify_);"),
		`tray_\.SetState\(view\.connectedIcon \? TrayState::NoProvideConnect\s*:\s*TrayState::NoProvideNoConnect,\s*slowView\.icon\);`,
		regexp.QuoteMeta("switch (view.status) {"),
		regexp.QuoteMeta("switch (slowView.tip) {"),
		regexp.QuoteMeta("tray_.SetTooltip(tip);"),
		regexp.QuoteMeta("if (slowView.postBalloon) {"),
		regexp.QuoteMeta(`LogInfo("app: slow internet notice posted");`),
		regexp.QuoteMeta("tray_.ShowBalloon("))
	// the words and the numbers are the dwell's, never the last reading's
	ProvideRequire(t, "AppController::UpdateTray", update,
		"const bool fallback = slowTray_.presentation().fallback;")
	if strings.Contains(update, "transportDelay_") {
		t.Error("AppController::UpdateTray reads the last reading, not what the dwell says")
	}
	slowTip := quitSourceFrom(t, "AppController::UpdateTray", update, "case slow::Tip::Slow:", "break;")
	ProvideRequire(t, "the tray's slow tooltip", slowTip,
		`Localized(fallback ? "slow_internet_fallback_title" : "slow_internet")`,
		"slow::SlowStatus(", "slowTray_.slowReading(), tip.size() + 3)")
	recoveredTip := quitSourceFrom(t, "AppController::UpdateTray", update, "case slow::Tip::Recovered:", "break;")
	ProvideRequire(t, "the tray's recovered tooltip", recoveredTip, `Localized("slow_internet_recovered")`)
	balloon := quitSourceFrom(t, "AppController::UpdateTray", update, "if (slowView.postBalloon) {", "}")
	ProvideRequire(t, "the slow balloon", balloon,
		`Localized(fallback ? "slow_internet_fallback_title" : "slow_internet")`,
		`Localized(fallback ? "slow_internet_fallback_body" : "slow_internet_still_connected")`)
	if strings.Count(app, `"app: slow internet notice posted"`) != 1 {
		t.Error("AppController.cpp posts the slow balloon outside UpdateTray's one decision")
	}

	shutdown := DefinitionBody(t, "AppController.cpp", app, "void AppController::Shutdown(lifetime::Ending ending) {")
	quitRequireSequence(t, "AppController::Shutdown", shutdown,
		regexp.QuoteMeta("if (slowTimer_) slowTimer_.Stop();"),
		regexp.QuoteMeta("if (slowRefreshTimer_) slowRefreshTimer_.Stop();"),
		regexp.QuoteMeta("tray_.Destroy();"))
	reconcile := DefinitionBody(t, "AppController.cpp", app, "void AppController::ReconcileWindowPresentation() {")
	ProvideRequire(t, "AppController::ReconcileWindowPresentation", reconcile,
		"self->OnTransportDelayChanged(transportDelay_);", "sdk_.RefreshTransportDelay();")
}

// The window: the pane count pushed with the fold gate, the reading relayed
// to the connect page, the pill in the rightmost pane header on screen and
// hidden while the can't-reach banner is open.
func TestSlowInternetWindowWiring(t *testing.T) {
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	breakpoint := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::ApplyBreakpoint() {")
	quitRequireSequence(t, "MainWindow::ApplyBreakpoint", breakpoint,
		regexp.QuoteMeta("connect_->ApplyPaneCFolded(!connectThree);"),
		regexp.QuoteMeta("connect_->ApplyPaneCount(connectThree ? 3 : twoPanes ? 2 : 1);"))
	relay := DefinitionBody(t, "MainWindow.xaml.cpp", window,
		"void MainWindow::OnTransportDelayChanged(std::optional<urnw::slow::Reading> const& reading) {")
	ProvideRequire(t, "MainWindow::OnTransportDelayChanged", relay, "connect_->ApplyTransportDelay(reading);")

	connect := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	ProvideRequire(t, "ConnectPage::Initialize",
		DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::Initialize() {"), "BuildSlowPill();")
	ProvideRequire(t, "ConnectPage::SetPresentationActive",
		DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::SetPresentationActive(bool active) {"),
		"if (slowPill_) slowPill_->SetPresentationActive(active);")
	ProvideRequire(t, "ConnectPage::ApplyTransportDelay",
		DefinitionBody(t, "ConnectPage.cpp", connect,
			"void ConnectPage::ApplyTransportDelay(std::optional<urnw::slow::Reading> const& reading) {"),
		"if (slowPill_) slowPill_->Apply(reading);")
	quitRequireSequence(t, "ConnectPage::SlowPillHost",
		DefinitionBody(t, "ConnectPage.cpp", connect, "Controls::Panel ConnectPage::SlowPillHost(int panes) {"),
		regexp.QuoteMeta("if (3 <= panes) return w_.PaneCSlowHost();"),
		regexp.QuoteMeta("if (panes == 2) return w_.PaneBSlowHost();"),
		regexp.QuoteMeta("return w_.PaneASlowHost();"))
	// the pill fits beside the title of the header it is in, the same pane
	quitRequireSequence(t, "ConnectPage::PlaceSlowPill",
		DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::PlaceSlowPill() {"),
		regexp.QuoteMeta("SlowPillHost(paneCount_).Children().Append(slowPill_->Root());"),
		regexp.QuoteMeta("slowPill_->SetTitle(3 <= paneCount_"),
		regexp.QuoteMeta("w_.PaneCTitle()"),
		regexp.QuoteMeta("paneCount_ == 2 ? w_.PaneBTitle()"),
		regexp.QuoteMeta("w_.PaneATitle());"))
	ProvideRequire(t, "ConnectPage::BuildSlowPill",
		DefinitionBody(t, "ConnectPage.cpp", connect, "void ConnectPage::BuildSlowPill() {"),
		"Sdk().RefreshTransportDelay();",
		"w_.RegionPromptBar().RegisterPropertyChangedCallback(",
		"InfoBar::IsOpenProperty()",
		"page.slowPill_->SetSuppressed(self->RegionPromptBar().IsOpen());",
		"slowPill_->SetSuppressed(w_.RegionPromptBar().IsOpen());")

	// one host per pane header, in that header: after its title and before
	// the pane's body
	xaml := ReadAppSource(t, "MainWindow.xaml")
	at := func(name string) int {
		index := strings.Index(xaml, `x:Name="`+name+`"`)
		if index < 0 {
			t.Fatalf("MainWindow.xaml has no %s", name)
		}
		return index
	}
	for _, pane := range []struct{ title, host, body string }{
		{"PaneATitle", "PaneASlowHost", "PaneAScroll"},
		{"PaneBTitle", "PaneBSlowHost", "ConnectionsVerdictBar"},
		{"PaneCTitle", "PaneCSlowHost", "PaneCBody"},
	} {
		if !(at(pane.title) < at(pane.host) && at(pane.host) < at(pane.body)) {
			t.Errorf("MainWindow.xaml: %s is not in the header of %s's pane", pane.host, pane.title)
		}
	}
	// the rates keep their 12 from the title as a margin, so the empty slot
	// beside them moves nothing
	if !regexp.MustCompile(`x:Name="ThroughputText" Grid\.Column="1"\s+HorizontalAlignment="Right" Margin="12,0,0,0"`).MatchString(xaml) {
		t.Error("MainWindow.xaml: ThroughputText no longer keeps its 12 from the title as a margin")
	}
}

// The pill: the tunnel drawn from the header's geometry with mitered corners,
// settling about the vanishing point; the fades and the pill's own fade per
// §3, with "Show animations" off dropping only the scale; variant A+, a black
// box with square corners in a 35% amber outline that nothing opens from; its
// content, recovery, fit and re-read decided by the header; one element read;
// the store's words.
func TestSlowInternetPillWiring(t *testing.T) {
	pill := StripComments(ReadAppSource(t, "SlowInternetPill.cpp"))
	ProvideRequire(t, "TunnelShapes::TunnelShapes",
		DefinitionBody(t, "SlowInternetPill.cpp", pill, "TunnelShapes::TunnelShapes(double size) {"),
		"const tunnel::Square geometry = tunnel::SquareAt(size, index);",
		"path.StrokeLineJoin(media::PenLineJoin::Miter);",
		"scale.CenterX(vanishing);", "scale.CenterY(vanishing);",
		"colors::MakeBrush(colors::kUrAmber)")
	ProvideRequire(t, "TunnelShapes::SetDepth",
		DefinitionBody(t, "SlowInternetPill.cpp", pill, "void TunnelShapes::SetDepth(int depth, bool animate, bool scale) {"),
		"tunnel::FadesFor(from, depth)", "if (scale) {", "tunnel::kSettleScale")
	ProvideRequire(t, "SlowInternetPill::AnimationsEnabled",
		DefinitionBody(t, "SlowInternetPill.cpp", pill, "bool SlowInternetPill::AnimationsEnabled() const {"),
		"UISettings().AnimationsEnabled()")

	// the look: 0x59 of 0xFF is the 35% outline; the fill is the readout
	// pill's token, black on the dark page (and white on the light one)
	ProvideRequire(t, "SlowInternetPill.cpp", pill,
		"constexpr colors::ThemeColor kPillFill = colors::kPillFill;",
		"constexpr uint8_t kOutlineAlpha = 0x59;",
		"constexpr double kPillHeight = 30;")
	ProvideRequire(t, "SlowInternetPill::SlowInternetPill",
		DefinitionBody(t, "SlowInternetPill.cpp", pill,
			"SlowInternetPill::SlowInternetPill(std::function<void()> refresh) : refresh_(std::move(refresh)) {"),
		"root_.Background(colors::MakeBrush(kPillFill));",
		"root_.BorderBrush(colors::MakeBrush(colors::WithAlpha(colors::kUrAmber, kOutlineAlpha)));",
		"root_.CornerRadius(CornerRadiusHelper::FromUniformRadius(0));",
		"root_.MinHeight(kPillHeight);",
		"check_.Background(colors::MakeBrush(colors::kUrGreen));",
		"label_ = MakeText(14, colors::kUrAmber);")
	ProvideRequire(t, "SlowInternetPill::MakeDirection",
		DefinitionBody(t, "SlowInternetPill.cpp", pill,
			"SlowInternetPill::DirectionText SlowInternetPill::MakeDirection(wchar_t const* arrow) {"),
		"documents::Typography::SetNumeralAlignment(direction.number, FontNumeralAlignment::Tabular);")
	// a readout: no button, nothing to click, nothing that opens
	header := StripComments(ReadAppSource(t, "SlowInternetPill.h"))
	for name, source := range map[string]string{"SlowInternetPill.cpp": pill, "SlowInternetPill.h": header} {
		requireNone(t, name, source, "Button", "Flyout", "Click(", "Tapped(")
	}

	// what it shows next, as Apple's host draws it
	quitRequireSequence(t, "SlowInternetPill::Render",
		DefinitionBody(t, "SlowInternetPill.cpp", pill, "void SlowInternetPill::Render() {"),
		regexp.QuoteMeta("if (!presentationActive_) return;"),
		regexp.QuoteMeta("slow::NextPillContent(previous, reading_, suppressed_);"),
		regexp.QuoteMeta("UpdateRefresh();"),
		regexp.QuoteMeta("if (previous) Leave();"),
		regexp.QuoteMeta("if (!previous || !previous->recovered) Recover(*next);"),
		`tunnel_\.SetDepth\(slow::DepthOf\(\*reading_\),\s*true, AnimationsEnabled\(\)\);`,
		regexp.QuoteMeta("FadeIn();"))
	quitRequireSequence(t, "SlowInternetPill::Recover",
		DefinitionBody(t, "SlowInternetPill.cpp", pill, "void SlowInternetPill::Recover(slow::PillContent const& next) {"),
		`tunnel_\.SetDepth\(0,\s*true, AnimationsEnabled\(\)\);`,
		regexp.QuoteMeta("SetFace(true,"),
		regexp.QuoteMeta("FadeOut(slow::kRecoveredMillis);"))
	ProvideRequire(t, "SlowInternetPill::Leave",
		DefinitionBody(t, "SlowInternetPill.cpp", pill, "void SlowInternetPill::Leave() {"),
		"FadeOut(tunnel::ContainerHideDelayFor(from, 0));")
	ProvideRequire(t, "SlowInternetPill::FadeIn",
		DefinitionBody(t, "SlowInternetPill.cpp", pill, "void SlowInternetPill::FadeIn() {"),
		"tunnel::kFadeInMillis")
	ProvideRequire(t, "SlowInternetPill::FadeOut",
		DefinitionBody(t, "SlowInternetPill.cpp", pill, "void SlowInternetPill::FadeOut(int64_t beginMillis) {"),
		"tunnel::kFadeOutMillis, beginMillis", "shown_.reset();", "UpdateRefresh();")
	// off screen it is put away, so the replay on show is no recovery
	ProvideRequire(t, "SlowInternetPill::SetPresentationActive",
		DefinitionBody(t, "SlowInternetPill.cpp", pill, "void SlowInternetPill::SetPresentationActive(bool active) {"),
		"if (active) return;", "shown_.reset();", "root_.Visibility(Visibility::Collapsed);", "UpdateRefresh();")
	ProvideRequire(t, "SlowInternetPill::UpdateRefresh",
		DefinitionBody(t, "SlowInternetPill.cpp", pill, "void SlowInternetPill::UpdateRefresh() {"),
		"slow::PillRefreshes(shown_, presentationActive_)",
		"std::chrono::milliseconds(slow::kPillRefreshMillis)",
		"if (refresh_) refresh_();")
	ProvideRequire(t, "SlowInternetPill::Fit",
		DefinitionBody(t, "SlowInternetPill.cpp", pill, "void SlowInternetPill::Fit() {"),
		"headerWidth - Natural(title_, title_.Text())",
		"slow::FitPill(content_, room,")

	// the store's words, and one element read: the face showing, named in full
	text := DefinitionBody(t, "SlowInternetPill.cpp", pill, "void SlowInternetPill::ApplyText() {")
	quitRequireSequence(t, "SlowInternetPill::ApplyText", text,
		`Loc\(content_\.label == slow::PillContent::Label::Fallback\s*\?\s*"slow_internet_fallback_short"\s*:\s*"slow_internet_poor_signal"\)`,
		regexp.QuoteMeta(`Loc("slow_internet_recovered")`),
		regexp.QuoteMeta(`Loc("slow_internet_upload_delay")`),
		regexp.QuoteMeta(`Loc("slow_internet_download_delay")`),
		regexp.QuoteMeta("slow::PillName(label, content_, upWords, downWords)"),
		regexp.QuoteMeta("slow::PillName(recovered, content_, upWords, downWords)"),
		regexp.QuoteMeta("Fit();"))
	ProvideRequire(t, "SlowInternetPill::SetFace",
		DefinitionBody(t, "SlowInternetPill.cpp", pill, "void SlowInternetPill::SetFace(bool recovered, bool animate) {"),
		"label_, recovered ? AccessibilityView::Raw : AccessibilityView::Content",
		"recoveredText_, recovered ? AccessibilityView::Content : AccessibilityView::Raw")
}

// Settings > General's toggle writes the tray's preference through
// PageContext, and starts from it.
func TestSlowInternetSettingWiring(t *testing.T) {
	settings := StripComments(ReadAppSource(t, "SettingsPage.cpp"))
	ProvideRequire(t, "SettingsPage::BuildGeneralSection",
		DefinitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::BuildGeneralSection(Panel const& host) {"),
		`slowInternetNotify_ = ToggleRow(card, Loc("slow_internet_notify_toggle"), hstring{});`,
		"slowInternetNotify_.IsOn(urnw::pages::SlowInternetNotify());",
		"urnw::pages::SetSlowInternetNotify(slowInternetNotify_.IsOn());")
	context := StripComments(ReadAppSource(t, "PageContext.cpp"))
	ProvideRequire(t, "PageContext.cpp", context,
		"bool SlowInternetNotify() { return urnw::App().SlowInternetNotify(); }",
		"void SetSlowInternetNotify(bool on) { urnw::App().SetSlowInternetNotify(on); }")
}

// The windows app looks up exactly these slow-internet keys: the tray's and
// the balloon's, the Settings toggle, and the A+ pill's. The Apple-only "Slow"
// and the Live Activity toggle never; nor what only the old pill and its
// flyout used, "Fallback connection", the flyout's body and "Delays cleared",
// which the store has deprecated for windows.
func TestSlowInternetLooksUpTheWindowsKeys(t *testing.T) {
	want := []string{
		"slow_internet",
		"slow_internet_download_delay",
		"slow_internet_fallback_body",
		"slow_internet_fallback_short",
		"slow_internet_fallback_title",
		"slow_internet_notify_toggle",
		"slow_internet_poor_signal",
		"slow_internet_recovered",
		"slow_internet_still_connected",
		"slow_internet_upload_delay",
	}
	literal := regexp.MustCompile(`"(slow_internet[a-z_]*)"`)
	found := map[string]bool{}
	files := appSourceFiles(t, ".cpp", ".h")
	for _, name := range sortedNames(files) {
		for _, match := range literal.FindAllStringSubmatch(StripComments(files[name]), -1) {
			found[match[1]] = true
		}
	}
	got := []string{}
	for key := range found {
		got = append(got, key)
	}
	sort.Strings(got)
	if strings.Join(got, ",") != strings.Join(want, ",") {
		t.Errorf("the app looks up the slow-internet keys %v, want the windows set %v", got, want)
	}
}
