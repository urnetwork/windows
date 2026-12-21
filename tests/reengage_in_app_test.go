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

// The in-app re-engagement on Windows (owner's go, 2026-11-30): a local
// reminder after 14 and 30 days without a connection, with its Settings
// switch, and the welcome-back sheet on the first start after 30 quiet days.
// Every rule is the sdk's (reengage_in_app.go) and is tested there; this pins
// what the app does with it: the spec of App/ReengagePresentation.h (the words
// and the reminder timer's plan), run with negative controls, the sdk's ids it
// spells, and the wiring the spec cannot run, read with every comment blanked.
// The sdk's third part, the auto-connect offer, is not made on Windows
// (TestReengageMakesNoAutoConnectOffer).

// Compile the spec (app/tools/reengage-tests.cpp) against
// App/ReengagePresentation.h. `mutate`, when set, rewrites a copy of the header
// for a negative control.
func reengageTestProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("re-engagement tests require a C++20 compiler: ", err)
	}
	root := repositoryRoot(t)
	includeDir := t.TempDir()
	source, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "ReengagePresentation.h"))
	if err != nil {
		t.Fatal(err)
	}
	content := string(source)
	if mutate != nil {
		content = mutate(content)
		if content == string(source) {
			t.Fatal("negative control did not change the production ReengagePresentation.h")
		}
	}
	if err := os.WriteFile(filepath.Join(includeDir, "ReengagePresentation.h"), []byte(content), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(includeDir, "reengage-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I"+includeDir,
		filepath.Join(root, "app", "tools", "reengage-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build re-engagement tests: %v\n%s", err, output)
	}
	return program
}

// Execute the spec: the words for each change, answer and item, the platform
// facts the sdk is given, and the timer's plan (a plan cancels its keys, a
// moment comes due once, the latest day is asked for first, an autostart asks
// for day 30 then day 14).
func TestReengagePresentation(t *testing.T) {
	t.Parallel()
	program := reengageTestProgram(t, nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("re-engagement: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
	project := readAppSource(t, "App.vcxproj")
	for _, item := range []string{
		`<ClInclude Include="ReengagePresentation.h" />`,
		`<ClInclude Include="ReengageInApp.h" />`,
		`<ClInclude Include="ReengageReminders.h" />`,
		`<ClInclude Include="WelcomeBackSheet.h" />`,
		`<ClCompile Include="ReengageInApp.cpp" />`,
		`<ClCompile Include="ReengageReminders.cpp" />`,
		`<ClCompile Include="WelcomeBackSheet.cpp" />`,
	} {
		if !strings.Contains(project, item) {
			t.Errorf("App.vcxproj does not list %s", item)
		}
	}
}

// Run the spec against a rewritten copy of the header and require that it
// fails, naming want.
func requireReengageFailure(t *testing.T, old, replacement, want string) {
	t.Helper()
	program := reengageTestProgram(t, func(source string) string {
		if strings.Count(source, old) != 1 {
			t.Fatalf("negative control expects exactly one %q in ReengagePresentation.h", old)
		}
		return strings.Replace(source, old, replacement, 1)
	})
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), want) {
		t.Fatalf("negative control was not detected (want %q): %v\n%s", want, err, output)
	}
}

// The sdk hands out one reminder, the latest due: ask for the earlier day
// first, and a machine asleep through both moments gets the day 14 line.
func TestReengagePresentationRejectsTheEarlierDayFirst(t *testing.T) {
	t.Parallel()
	requireReengageFailure(t,
		"      return true;\n    });\n    std::sort(days.begin(), days.end(), std::greater<>());\n",
		"      return true;\n    });\n    std::sort(days.begin(), days.end());\n",
		"timer: both due, day 30 asked for first")
}

// A plan cancels every key it lists: keep the old moments, and a connection,
// the switch turned off or the holdout arm would leave a reminder pending.
func TestReengagePresentationRejectsAPlanThatCancelsNothing(t *testing.T) {
	t.Parallel()
	requireReengageFailure(t,
		"      return std::find(cancelKeys.begin(), cancelKeys.end(), pending.key) != cancelKeys.end();\n",
		"      return cancelKeys.empty() && pending.key.empty();\n",
		"plan: a plan with no notifications cancels every reminder")
}

// The connection fixes line names the platform ("Connections on Windows got
// more reliable"), and another feature's notification is not this app's to show.
func TestReengagePresentationRejectsTheWrongWords(t *testing.T) {
	t.Parallel()
	requireReengageFailure(t,
		`.key = "reengage_reminder_connection_fixes", .namesPlatform = true`,
		`.key = "reengage_reminder_connection_fixes", .namesPlatform = false`,
		"reminder: the connection fixes line names the platform")
	requireReengageFailure(t,
		"if (!KeepsKind(reminder.kind) || reminder.key.empty()) continue;",
		"if (reminder.key.empty()) continue;",
		"plan: another kind of notification is left out")
}

// The trial reminder shares the timer: taken with the connection reminders'
// days, it would be asked of the re-engagement sdk and never posted.
func TestReengagePresentationRejectsTheTrialTakenAsADay(t *testing.T) {
	t.Parallel()
	requireReengageFailure(t,
		"      if (pending.kind != kKindReminder || nowMillis < pending.fireAtMillis) return false;\n",
		"      if (nowMillis < pending.fireAtMillis) return false;\n",
		"trial: never taken as a connection reminder's day")
}

// The header spells the sdk's ids so its spec needs no sdk header; they must be
// the sdk's (cgo urnetwork_sdk.hpp, from the in-app re-engagement sdk on).
// ReengageInApp.cpp static_asserts the same at compile time. Skipped with no
// such header around (URNETWORK_SDK_INCLUDE names one).
func TestReengageSpellsTheSdksValues(t *testing.T) {
	header := sdkHeaderWith(t, "class ReengageInApp")
	presentation := readAppSource(t, "ReengagePresentation.h")
	for _, pair := range [][2]string{
		{"ReengageHighlightConnectionFixes", "kHighlightConnectionFixes"},
		{"ReengageHighlightConnectionRegion", "kHighlightConnectionRegion"},
		{"ReengageHighlightPostQuantum", "kHighlightPostQuantum"},
		{"ReengageReasonStopped", "kReasonStopped"},
		{"ReengageReasonSlow", "kReasonSlow"},
		{"ReengageReasonNotNeeded", "kReasonNotNeeded"},
		{"ReengageReasonSwitched", "kReasonSwitched"},
		{"ReengageReasonOther", "kReasonOther"},
		{"LocalNotificationKindReengageReminder", "kKindReminder"},
		{"LocalNotificationKindTrialReminder", "kKindTrialReminder"},
	} {
		sdkValue := constantValue(t, "urnetwork_sdk.hpp", header, pair[0])
		appValue := constantValue(t, "ReengagePresentation.h", presentation, pair[1])
		if sdkValue != appValue {
			t.Errorf("ReengagePresentation.h: %s is %q, the sdk's %s is %q", pair[1], appValue, pair[0], sdkValue)
		}
	}
	// the C functions the app calls with the arguments it passes, from the C
	// header beside that hpp
	cHeader := sdkCHeaderWith(t, "urnet_new_reengage_in_app")
	if cHeader == "" {
		t.Log("no urnetwork_sdk.h with the re-engagement beside the hpp: the C signatures are not checked")
		return
	}
	for _, want := range []string{
		"uint64_t urnet_new_reengage_in_app(uint64_t network_space, const char* platform, uint64_t event_queue);",
		"char* urnet_reengage_in_app_record_connected(uint64_t self, bool notifications_permitted, int64_t utc_offset_seconds);",
		"char* urnet_reengage_in_app_get_reminder_plan(uint64_t self, bool notifications_permitted, int64_t utc_offset_seconds);",
		"char* urnet_reengage_in_app_take_due_reminder(uint64_t self, int64_t day, bool notifications_permitted);",
		"void urnet_reengage_in_app_record_reminder_opened(uint64_t self, int64_t day, const char* highlight);",
		"void urnet_reengage_in_app_set_plan(uint64_t self, const char* result_json);",
		"bool urnet_reengage_in_app_submit_stop_reason(uint64_t self, const char* reason);",
		"char* urnet_reengage_reasons(void);",
		"char* urnet_reengage_reminder_keys(void);",
	} {
		if !strings.Contains(cHeader, want) {
			t.Errorf("urnetwork_sdk.h: missing %s", want)
		}
	}
}

// The sdk's C header (urnetwork_sdk.h) from the directories sdkHeaderWith
// reads, holding marker, or "" when none does.
func sdkCHeaderWith(t *testing.T, marker string) string {
	t.Helper()
	dirs := []string{}
	if explicit := os.Getenv("URNETWORK_SDK_INCLUDE"); explicit != "" {
		dirs = append(dirs, explicit)
	}
	for _, arch := range []string{"amd64", "arm64"} {
		dirs = append(dirs, filepath.Join(repositoryRoot(t), "app", "third_party", "urnetwork-sdk", arch))
	}
	for _, dir := range dirs {
		if data, err := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.h")); err == nil &&
			strings.Contains(string(data), marker) {
			return string(data)
		}
	}
	return ""
}

// The sdk facade: every C function of the re-engagement over its handle, made
// for this platform beside the space's event queue, each JSON answer freed and
// the handle released. Nothing in it throws: an answer that does not read is
// none.
func TestReengageInAppWrapsTheSdk(t *testing.T) {
	source := stripComments(readAppSource(t, "ReengageInApp.cpp"))
	provideRequire(t, "ReengageInApp.cpp", source,
		"urnet_new_reengage_in_app(networkSpace, urnet::EventPlatformWindows, eventQueue)",
		"urnet_release(handle_);",
		"urnet_free_string(json);",
		"urnet_reengage_in_app_record_connected(handle_, notificationsPermitted, utcOffsetSeconds)",
		"urnet_reengage_in_app_get_reminder_plan(handle_, notificationsPermitted, utcOffsetSeconds)",
		"urnet_reengage_in_app_take_due_reminder(handle_, day, notificationsPermitted)",
		"urnet_reengage_in_app_record_reminder_opened(handle_, day, highlight.c_str());",
		"urnet_reengage_in_app_set_plan(handle_, json.c_str());",
		"urnet_reengage_in_app_set_device_region(handle_, region.c_str());",
		"urnet_reengage_in_app_get_reminders_enabled(handle_)",
		"urnet_reengage_in_app_set_reminders_enabled(handle_, enabled);",
		"urnet_reengage_in_app_get_welcome_back(handle_)",
		"urnet_reengage_in_app_welcome_back_shown(handle_);",
		"urnet_reengage_in_app_welcome_back_connect(handle_);",
		"urnet_reengage_in_app_welcome_back_dismissed(handle_);",
		"urnet_reengage_in_app_submit_stop_reason(handle_, reason.c_str())",
		"urnet_reengage_reasons()",
		"urnet_reengage_reminder_keys()",
		// the plan response by its wire names, as the hpp's own setPlan writes it
		"json = nlohmann::json(result).dump();",
		// the platform's facts: its notification switches, its zone, its region
		`L"Software\\Microsoft\\Windows\\CurrentVersion\\PushNotifications"`,
		`L"Software\\Microsoft\\Windows\\CurrentVersion\\Notifications\\Settings"`,
		"ids::kAppUserModelId",
		"ReadUserDword(kPushNotificationsKey, L\"ToastEnabled\")",
		"ReadUserDword(appKey.c_str(), L\"Enabled\")",
		"::GetTimeZoneInformation(&zone)",
		"GlobalizationPreferences::HomeGeographicRegion()",
		"static_assert(std::string_view(urnet::LocalNotificationKindReengageReminder) ==")
	take := definitionBody(t, "ReengageInApp.cpp", source, "std::optional<T> Take(char* json, const char* what) {")
	provideRequire(t, "Take", take, "try {", "catch (const std::exception& e) {", "urnet_free_string(json);")
	// the region is the user's setting, never the network's
	requireNone(t, "ReengageInApp.cpp", source, "NetworkCountry", "IngressCountry", "GeoIp")
}

// SdkHost makes one beside each network space's event queue, at the start and
// at each network server change, tells it the region, and hands it out under a
// lock of its own, never the session lock a pass holds through its rpcs.
func TestReengageSdkHostWiring(t *testing.T) {
	host := sdkHostSource(t)
	initialize := definitionBody(t, "SdkHost.cpp", host, "bool SdkHost::Initialize() {")
	provideRequireOrder(t, "SdkHost::Initialize", initialize,
		"events_ = std::make_unique<ClientEventQueue>(", "OpenReengageLocked();")
	server := definitionBody(t, "SdkHost.cpp", host, "bool SdkHost::ApplyNetworkServer(")
	provideRequireOrder(t, "SdkHost::ApplyNetworkServer", server,
		"events_ = std::make_unique<ClientEventQueue>(", "OpenReengageLocked();")
	if count := strings.Count(host, "OpenReengageLocked();"); count != 2 {
		t.Errorf("SdkHost.cpp opens the re-engagement %d times, want beside each of the 2 event queues", count)
	}
	open := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::OpenReengageLocked() {")
	provideRequire(t, "SdkHost::OpenReengageLocked", open,
		"std::make_shared<ReengageInApp>(networkSpace_->handle(), events_->Handle())",
		"reengage->SetDeviceRegion(ReengageDeviceRegion());",
		"std::scoped_lock reengageLock(reengageMutex_);",
		"reengage_ = std::move(reengage);")
	reengage := definitionBody(t, "SdkHost.cpp", host, "std::shared_ptr<ReengageInApp> SdkHost::Reengage() const {")
	provideRequire(t, "SdkHost::Reengage", reengage, "std::scoped_lock reengageLock(reengageMutex_);", "return reengage_;")
	requireNone(t, "SdkHost::Reengage", reengage, "lock(mutex_)")
	provideRequire(t, "ClientEvents.h", stripComments(readAppSource(t, "ClientEvents.h")),
		"uint64_t Handle() const { return handle_; }")

	// every plan response the app reads, handed to the sdk off the UI thread, in
	// order (SdkHost::PostFileWork; ui_thread_files_test.go)
	balance := stripComments(readAppSource(t, "SubscriptionBalance.cpp"))
	apply := definitionBody(t, "SubscriptionBalance.cpp", balance,
		"void SubscriptionBalanceStore::Apply(urnet::SubscriptionBalanceResult const& result) {")
	provideRequire(t, "SubscriptionBalanceStore::Apply", apply,
		"if (std::shared_ptr<ReengageInApp> reengage = sdk_.Reengage()) {",
		`sdk_.PostFileWork("the re-engagement plan", [reengage = std::move(reengage), result] {`,
		"reengage->SetPlan(result);")
}

// The reminder: the sdk's plan kept on the UI thread's timers, a moment that
// comes with the tunnel up recorded as a connection, otherwise the sdk asked
// for the reminder to post then, the latest day first, the first it hands out
// posted; an autostart asks for one that came due while the app was not
// running; a click recorded; nothing kept while signed out.
func TestReengageRemindersWiring(t *testing.T) {
	source := stripComments(readAppSource(t, "ReengageReminders.cpp"))
	tick := definitionBody(t, "ReengageReminders.cpp", source, "void ReengageReminders::OnTick() {")
	signOutRequireInOrder(t, "ReengageReminders::OnTick", tick,
		regexp.QuoteMeta("if (schedule_.TakeDueOf(reengage::kKindTrialReminder, NowUnixMillis()) && callbacks_.trialDue) {"),
		regexp.QuoteMeta("callbacks_.trialDue();"),
		regexp.QuoteMeta("schedule_.TakeDue(NowUnixMillis())"),
		regexp.QuoteMeta("if (Connected()) {"),
		regexp.QuoteMeta("RecordConnected();"),
		regexp.QuoteMeta("return;"),
		regexp.QuoteMeta("PostFirstDue(due);"),
		regexp.QuoteMeta("Arm();"))
	post := definitionBody(t, "ReengageReminders.cpp", source,
		"void ReengageReminders::PostFirstDue(std::vector<std::int64_t> const& days) {")
	signOutRequireInOrder(t, "ReengageReminders::PostFirstDue", post,
		regexp.QuoteMeta("if (!SignedIn()) return;"),
		regexp.QuoteMeta("const bool permitted = ReengageNotificationsPermitted();"),
		regexp.QuoteMeta("for (const std::int64_t day : days) {"),
		regexp.QuoteMeta("reengage->TakeDueReminder(day, permitted);"),
		regexp.QuoteMeta("if (!reminder) continue;"),
		regexp.QuoteMeta("callbacks_.post(ReengageReminderText(reminder->highlight))"),
		regexp.QuoteMeta("posted_ = Posted{.day = reminder->day, .highlight = reminder->highlight};"),
		regexp.QuoteMeta("return;"))
	autostart := definitionBody(t, "ReengageReminders.cpp", source, "void ReengageReminders::OnAutostart() {")
	signOutRequireInOrder(t, "ReengageReminders::OnAutostart", autostart,
		regexp.QuoteMeta("if (Connected()) return;"),
		regexp.QuoteMeta("PostFirstDue(reengage::ReminderDaysLatestFirst(ReengageReminderKeys()));"))
	check := definitionBody(t, "ReengageReminders.cpp", source, "void ReengageReminders::CheckAfterAutostart() {")
	provideRequire(t, "ReengageReminders::CheckAfterAutostart", check,
		"if (!autostartTimer_ || autostartChecked_) return;", "autostartChecked_ = true;",
		"settings_.autostartDelayMillis", "autostartTimer_.Start();")
	opened := definitionBody(t, "ReengageReminders.cpp", source, "void ReengageReminders::Opened() {")
	provideRequire(t, "ReengageReminders::Opened", opened,
		"reengage->RecordReminderOpened(posted_->day, posted_->highlight);", "posted_.reset();")
	apply := definitionBody(t, "ReengageReminders.cpp", source,
		"void ReengageReminders::Apply(std::optional<urnet::LocalNotificationPlan> const& plan) {")
	signOutRequireInOrder(t, "ReengageReminders::Apply", apply,
		regexp.QuoteMeta("if (plan->notifications && SignedIn()) {"),
		regexp.QuoteMeta(".fireAtMillis = notification.fire_at_unix_millis"),
		regexp.QuoteMeta("schedule_.Apply(plan->keys.value_or(std::vector<std::string>{}), reminders);"),
		regexp.QuoteMeta("Arm();"))
	record := definitionBody(t, "ReengageReminders.cpp", source, "void ReengageReminders::RecordConnected() {")
	signOutRequireInOrder(t, "ReengageReminders::RecordConnected", record,
		regexp.QuoteMeta("if (!SignedIn()) return;"),
		regexp.QuoteMeta("Withdraw();"),
		regexp.QuoteMeta("Apply(reengage->RecordConnected(ReengageNotificationsPermitted(), ReengageUtcOffsetSeconds()));"))
	applyPlan := definitionBody(t, "ReengageReminders.cpp", source,
		"void ReengageReminders::ApplyPlan(std::optional<urnet::LocalNotificationPlan> const& plan) {")
	provideRequire(t, "ReengageReminders::ApplyPlan", applyPlan, "Apply(plan);")
	reschedule := definitionBody(t, "ReengageReminders.cpp", source, "void ReengageReminders::Reschedule() {")
	provideRequire(t, "ReengageReminders::Reschedule", reschedule,
		"Apply(reengage->GetReminderPlan(ReengageNotificationsPermitted(), ReengageUtcOffsetSeconds()));")
	cancel := definitionBody(t, "ReengageReminders.cpp", source, "void ReengageReminders::Cancel() {")
	provideRequire(t, "ReengageReminders::Cancel", cancel, "schedule_.Clear();", "Stop();", "Withdraw();", "posted_.reset();")
	arm := definitionBody(t, "ReengageReminders.cpp", source, "void ReengageReminders::Arm() {")
	provideRequire(t, "ReengageReminders::Arm", arm, "schedule_.WaitMillis(NowUnixMillis(), settings_)",
		"if (wait < 0) return;", "timer_.Start();")
	text := definitionBody(t, "ReengageReminders.cpp", source,
		"std::wstring ReengageReminderText(std::string const& highlight) {")
	provideRequire(t, "ReengageReminderText", text, "reengage::ReminderWordsFor(highlight)",
		"if (!words.namesPlatform) return Localized(words.key);", "const std::wstring platform = reengage::kPlatformName;",
		"return Format(words.key, platform);")
	// a reminder never connects or disconnects anything
	requireNone(t, "ReengageReminders.cpp", source, "Disconnect", "Connect(", "ConnectSelected", "ConnectBestAvailable")
}

// The controller: the tunnel's edges are the sdk's connections, the sign-in
// keeps the plan and the sign-out cancels it, the tray posts and withdraws the
// reminder under its own tag and records its click, an autostart looks for a
// missed one, the app's end records a tunnel still up and stops the timers,
// and the welcome back is asked for once the signed-in window is on screen and
// the tunnel's state is known. Nothing here connects or disconnects.
func TestReengageAppControllerWiring(t *testing.T) {
	controller := appControllerSource(t)
	start := definitionBody(t, "AppController.cpp", controller, "void AppController::Start() {")
	provideRequire(t, "AppController::Start", start,
		"if (tag == kBalloonReengageReminder) {",
		"reminders_.Opened();",
		"return tray_.ShowBalloon(Localized(\"app_name\"), text, kBalloonReengageReminder);",
		"reminderCallbacks.withdraw = [this] { tray_.HideBalloon(kBalloonReengageReminder); };",
		"reminderCallbacks.connected = [this] { return connected_; };",
		"return authState_ == AuthState::LoggedIn && sdk_.IsLoggedIn();",
		"reminders_.Start(uiThread_, sdk_, std::move(reminderCallbacks));")
	provideRequire(t, "AppController.cpp", controller, "constexpr int kBalloonReengageReminder = 4;")

	tunnel := definitionBody(t, "AppController.cpp", controller, "void AppController::OnTunnelState(")
	signOutRequireInOrder(t, "AppController::OnTunnelState", tunnel,
		regexp.QuoteMeta("const bool wasConnected = connected_;"),
		regexp.QuoteMeta("connected_ = isUp;"),
		regexp.QuoteMeta("if (isUp != wasConnected) reminders_.RecordConnected();"),
		regexp.QuoteMeta("ObserveWelcomeBack();"))

	auth := definitionBody(t, "AppController.cpp", controller, "void AppController::OnAuthState(")
	signOutRequireInOrder(t, "AppController::OnAuthState", auth,
		regexp.QuoteMeta("if (state == AuthState::LoggedIn) {\n    reminders_.Reschedule();"),
		regexp.QuoteMeta("} else if (state == AuthState::LoggedOut && wasLoggedIn) {"),
		regexp.QuoteMeta("reminders_.Cancel();"),
		regexp.QuoteMeta("reminders_.Reschedule();"),
		regexp.QuoteMeta("ObserveWelcomeBack();"))

	shutdown := definitionBody(t, "AppController.cpp", controller, "void AppController::Shutdown(lifetime::Ending ending) {")
	signOutRequireInOrder(t, "AppController::Shutdown", shutdown,
		regexp.QuoteMeta("if (quitting_.exchange(true, std::memory_order_acq_rel)) return;"),
		regexp.QuoteMeta("if (connected_) reminders_.RecordConnected();"),
		regexp.QuoteMeta("reminders_.Stop();"),
		regexp.QuoteMeta("tray_.Destroy();"))

	serve := definitionBody(t, "AppController.cpp", controller,
		"void AppController::ServeLaunch(const instance::LaunchRequest& request) {")
	trayOnly := quitSourceFrom(t, "AppController::ServeLaunch", serve, "case instance::LaunchAction::TrayOnly:", "return;")
	provideRequire(t, "ServeLaunch's tray-only case", trayOnly, "if (request.autostart) reminders_.CheckAfterAutostart();")

	switchOn := definitionBody(t, "AppController.cpp", controller, "void AppController::SetConnectionRemindersEnabled(bool on) {")
	signOutRequireInOrder(t, "AppController::SetConnectionRemindersEnabled", switchOn,
		regexp.QuoteMeta("reengage->SetRemindersEnabled(on);"),
		regexp.QuoteMeta("reminders_.Reschedule();"))
	provideRequire(t, "AppController::ConnectionRemindersEnabled",
		definitionBody(t, "AppController.cpp", controller, "bool AppController::ConnectionRemindersEnabled() {"),
		"return reengage ? reengage->GetRemindersEnabled() : true;")

	welcome := definitionBody(t, "AppController.cpp", controller, "void AppController::ObserveWelcomeBack() {")
	signOutRequireInOrder(t, "AppController::ObserveWelcomeBack", welcome,
		regexp.QuoteMeta("if (welcomeBackAsked_ || !windowVisible_ || !window_ || !lastTunnelStatus_) return;"),
		regexp.QuoteMeta("if (authState_ != AuthState::LoggedIn || !sdk_.IsLoggedIn()) return;"),
		regexp.QuoteMeta("welcomeBackAsked_ = self->OfferWelcomeBack();"))
	present := definitionBody(t, "AppController.cpp", controller, "void AppController::ReconcileWindowPresentation() {")
	provideRequire(t, "AppController::ReconcileWindowPresentation", present, "ObserveWelcomeBack();")

	for name, body := range map[string]string{
		"ObserveWelcomeBack": welcome, "SetConnectionRemindersEnabled": switchOn,
	} {
		requireNone(t, name, body, "Disconnect", "StopServiceTunnel", "ConnectSelected", "ConnectBestAvailable")
	}
	pages := stripComments(readAppSource(t, "PageContext.cpp"))
	provideRequire(t, "PageContext.cpp", pages,
		"bool ConnectionRemindersEnabled() { return urnw::App().ConnectionRemindersEnabled(); }",
		"void SetConnectionRemindersEnabled(bool on) { urnw::App().SetConnectionRemindersEnabled(on); }")
}

// The window: the welcome back asked of the sdk and shown in the gate, never
// over another sheet; its Connect the app's one-tap connect, its Something
// else the feedback page.
func TestReengageWindowWiring(t *testing.T) {
	window := stripComments(readAppSource(t, "MainWindow.xaml.cpp"))
	offer := definitionBody(t, "MainWindow.xaml.cpp", window, "bool MainWindow::OfferWelcomeBack() {")
	signOutRequireInOrder(t, "MainWindow::OfferWelcomeBack", offer,
		regexp.QuoteMeta("if (!Sdk().IsLoggedIn()) return false;"),
		regexp.QuoteMeta("if (sheetOpen_) {"),
		regexp.QuoteMeta("return true;"),
		regexp.QuoteMeta("reengage->GetWelcomeBack();"),
		regexp.QuoteMeta("if (welcomeBack) ShowWelcomeBackSheet(*welcomeBack);"),
		regexp.QuoteMeta("return true;"))
	welcome := definitionBody(t, "MainWindow.xaml.cpp", window,
		"winrt::fire_and_forget MainWindow::ShowWelcomeBackSheet(urnet::ReengageWelcomeBack welcomeBack) {")
	signOutRequireInOrder(t, "MainWindow::ShowWelcomeBackSheet", welcome,
		regexp.QuoteMeta("urnw::WelcomeBackSheet::Create(Content().XamlRoot(), Sdk().Reengage(), welcomeBack);"),
		regexp.QuoteMeta("const ContentDialogResult result = co_await self->welcomeBackSheet_->Dialog().ShowAsync();"),
		regexp.QuoteMeta("outcome = self->welcomeBackSheet_->Settle(result);"),
		regexp.QuoteMeta("self->sheetOpen_ = false;"),
		regexp.QuoteMeta("case urnw::WelcomeBackSheet::Outcome::Connect:"),
		regexp.QuoteMeta("self->HomeNav().SelectedItem(self->ConnectNavItem());"),
		regexp.QuoteMeta("Sdk().ConnectSelected();"),
		regexp.QuoteMeta("case urnw::WelcomeBackSheet::Outcome::Feedback:"),
		regexp.QuoteMeta("self->HomeNav().SelectedItem(self->SupportNavItem());"))
	for name, body := range map[string]string{"OfferWelcomeBack": offer, "ShowWelcomeBackSheet": welcome} {
		requireNone(t, "MainWindow::"+name, body, "Disconnect", "StopServiceTunnel", "SetLaunchAtStartup(")
	}
}

// The sheet: it tells the sdk it showed from its Opened event, and what its
// close meant once ShowAsync returned (never for a sheet that did not open);
// its answers in the sdk's order, each sent once and thanked for, Something
// else closing it for the feedback page; the words the store has for each.
func TestReengageWelcomeBackSheetWiring(t *testing.T) {
	sheets := stripComments(readAppSource(t, "WelcomeBackSheet.cpp"))
	build := definitionBody(t, "WelcomeBackSheet.cpp", sheets,
		"void WelcomeBackSheet::Build(XamlRoot const& root, urnet::ReengageWelcomeBack const& welcomeBack) {")
	signOutRequireInOrder(t, "WelcomeBackSheet::Build", build,
		regexp.QuoteMeta(`dialog_.Title(winrt::box_value(Loc("reengage_welcome_back_title")));`),
		regexp.QuoteMeta(`dialog_.PrimaryButtonText(Loc("connect"));`),
		regexp.QuoteMeta(`dialog_.CloseButtonText(Loc("not_now"));`),
		regexp.QuoteMeta("dialog_.Opened("),
		regexp.QuoteMeta("reengage::HighlightParagraphs(welcomeBack.highlights.value_or(std::vector<std::string>{}));"),
		regexp.QuoteMeta(`Loc("reengage_welcome_back_ready")`),
		regexp.QuoteMeta(`Loc("email_re_r1_subject")`),
		regexp.QuoteMeta(`Loc("reengage_welcome_back_reasons_title")`),
		regexp.QuoteMeta(`Loc("reengage_welcome_back_reasons_hint")`),
		regexp.QuoteMeta("for (const std::string& reason : ReengageReasons()) {"),
		regexp.QuoteMeta("reengage::ReasonButtonFor(reason);"),
		regexp.QuoteMeta("self->Answer(reason);"),
		regexp.QuoteMeta(`Loc("reengage_welcome_back_thanks")`))
	provideRequire(t, "WelcomeBackSheet::OnOpened",
		definitionBody(t, "WelcomeBackSheet.cpp", sheets, "void WelcomeBackSheet::OnOpened() {"),
		"if (shown_) return;", "shown_ = true;", "reengage_->WelcomeBackShown();")
	answer := definitionBody(t, "WelcomeBackSheet.cpp", sheets, "void WelcomeBackSheet::Answer(std::string const& reason) {")
	signOutRequireInOrder(t, "WelcomeBackSheet::Answer", answer,
		regexp.QuoteMeta("if (answered_) return;"),
		regexp.QuoteMeta("reengage_->SubmitStopReason(reason)"),
		regexp.QuoteMeta("answers_.Visibility(Visibility::Collapsed);"),
		regexp.QuoteMeta("thanks_.Visibility(Visibility::Visible);"),
		regexp.QuoteMeta("if (reengage::ReasonOpensFeedback(reason)) {"),
		regexp.QuoteMeta("openFeedback_ = true;"),
		regexp.QuoteMeta("dialog_.Hide();"))
	settle := definitionBody(t, "WelcomeBackSheet.cpp", sheets,
		"WelcomeBackSheet::Outcome WelcomeBackSheet::Settle(ContentDialogResult result) {")
	signOutRequireInOrder(t, "WelcomeBackSheet::Settle", settle,
		regexp.QuoteMeta("if (!shown_) return Outcome::None;"),
		regexp.QuoteMeta("if (result == ContentDialogResult::Primary) {"),
		regexp.QuoteMeta("reengage_->WelcomeBackConnect();"),
		regexp.QuoteMeta("return Outcome::Connect;"),
		regexp.QuoteMeta("reengage_->WelcomeBackDismissed();"),
		regexp.QuoteMeta("return openFeedback_ ? Outcome::Feedback : Outcome::Dismissed;"))

	// the sheet connects or disconnects nothing itself: the window runs its
	// Connect once it has closed
	requireNone(t, "WelcomeBackSheet.cpp", sheets, "Disconnect", "ConnectSelected", "ConnectBestAvailable")
}

// Settings > General: "Connection reminders", with its note, bound to the sdk's
// switch through the controller, read again whenever the page loads, and
// guarded against its own read echoing back as a write.
func TestReengageSettingsToggle(t *testing.T) {
	settings := stripComments(readAppSource(t, "SettingsPage.cpp"))
	general := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::BuildGeneralSection(Panel const& host) {")
	signOutRequireInOrder(t, "SettingsPage::BuildGeneralSection", general,
		regexp.QuoteMeta(`connectionReminders_ = ToggleRow(card, Loc("reengage_reminders_setting_title"),`),
		regexp.QuoteMeta(`Loc("reengage_reminders_setting_description"));`),
		regexp.QuoteMeta("ApplyConnectionReminders();"),
		regexp.QuoteMeta("connectionReminders_.Toggled([this](auto const&, auto const&) { OnConnectionRemindersToggled(); });"))
	apply := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::ApplyConnectionReminders() {")
	signOutRequireInOrder(t, "SettingsPage::ApplyConnectionReminders", apply,
		regexp.QuoteMeta("if (!connectionReminders_) return;"),
		regexp.QuoteMeta("applyingConnectionReminders_ = true;"),
		regexp.QuoteMeta("connectionReminders_.IsOn(urnw::pages::ConnectionRemindersEnabled());"),
		regexp.QuoteMeta("applyingConnectionReminders_ = false;"))
	toggled := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::OnConnectionRemindersToggled() {")
	signOutRequireInOrder(t, "SettingsPage::OnConnectionRemindersToggled", toggled,
		regexp.QuoteMeta("if (applyingConnectionReminders_) return;"),
		regexp.QuoteMeta("urnw::pages::SetConnectionRemindersEnabled(connectionReminders_.IsOn());"))
	local := definitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::ApplyLocalDeviceState() {")
	provideRequire(t, "SettingsPage::ApplyLocalDeviceState", local, "ApplyConnectionReminders();")
}

// The sdk's auto-connect offer is not made on Windows (owner's scope,
// 2026-11-30): connections here are click-only and a launch never starts one
// (SdkHost.cpp, D8: "resume" reattaches only), so "Launch URnetwork on system
// startup" reconnects nothing and the platform has no auto-connect to offer.
// No app source asks the sdk about the offer, records one or looks up its
// words, and launch on system startup keeps its one writer, the Settings
// toggle (launch_at_startup_wiring_test.go).
func TestReengageMakesNoAutoConnectOffer(t *testing.T) {
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		code := stripComments(source)
		for _, needle := range []string{
			"should_offer_auto_connect", "auto_connect_offer", "ShouldOfferAutoConnect", "AutoConnectOffer",
			"ReengageAutoConnect", "reengage_auto_connect_",
		} {
			if strings.Contains(code, needle) {
				t.Errorf("%s names %q: the auto-connect offer is not made on Windows", name, needle)
			}
		}
	}
}
