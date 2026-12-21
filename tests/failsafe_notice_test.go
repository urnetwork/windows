// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"regexp"
	"strings"
	"testing"
)

// The failsafe stop's balloon (App/FailsafeNotice.h) as a C++ spec, with
// negative controls that rewrite a copy of the header, and AppController's use
// of it, read with comments blanked. The balloon was posted again for the same
// stop after a restart of the app or a reconnect of the control pipe.

func TestFailsafeNotice(t *testing.T) {
	t.Parallel()
	project := ReadAppSource(t, "App.vcxproj")
	if !strings.Contains(project, `<ClInclude Include="FailsafeNotice.h" />`) {
		t.Error("App.vcxproj does not list FailsafeNotice.h")
	}
	program := slowSpecProgram(t, "failsafe-notice-tests.cpp", "FailsafeNotice.h", nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("failsafe notice: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

func requireFailsafeNoticeFailure(t *testing.T, old, replacement string, wants ...string) {
	t.Helper()
	requireSlowSpecFailure(t, "failsafe-notice-tests.cpp", "FailsafeNotice.h", func(source string) string {
		return replaceSlowOnce(t, "FailsafeNotice.h", source, old, replacement)
	}, wants...)
}

// The app's own status read as the end of the stop: what the app did.
func TestFailsafeNoticeRejectsTheAppsOwnStatus(t *testing.T) {
	t.Parallel()
	requireFailsafeNoticeFailure(t, "    if (!fromService) return false;\n", "    (void)fromService;\n",
		"FAIL the app's own status says nothing")
}

// A start of the app with nothing kept of the last one: what the app did.
func TestFailsafeNoticeRejectsForgettingAtARestart(t *testing.T) {
	t.Parallel()
	requireFailsafeNoticeFailure(t, ": announced_(announced) {}", ": announced_(false) { (void)announced; }",
		"FAIL a restart of the app says nothing again")
}

// A balloon for every status that carries the reason.
func TestFailsafeNoticeRejectsABalloonPerStatus(t *testing.T) {
	t.Parallel()
	requireFailsafeNoticeFailure(t, "    const bool says = failsafe && !announced_;\n",
		"    const bool says = failsafe;\n", "FAIL once a stop")
}

// A stop that is never said again after the first.
func TestFailsafeNoticeRejectsOneStopForGood(t *testing.T) {
	t.Parallel()
	requireFailsafeNoticeFailure(t, "    announced_ = failsafe;\n", "    if (failsafe) announced_ = true;\n",
		"FAIL the next stop is said")
}

// AppController: the kept answer loaded before the first status, the service's
// own statuses told by their protocol version, the change kept, and the balloon
// said by the rule.
func TestFailsafeNoticeWiring(t *testing.T) {
	app := appControllerSource(t)
	start := DefinitionBody(t, "AppController.cpp", app, "void AppController::Start() {")
	ProvideRequireOrder(t, "AppController::Start", start,
		"failsafeNotice_ = FailsafeNotice(LoadAppPrefs().value(kFailsafeAnnouncedPrefKey, false));",
		"sdk_.Initialize()")
	tunnel := DefinitionBody(t, "AppController.cpp", app,
		"void AppController::OnTunnelState(const proto::TunnelStatus& status) {")
	quitRequireSequence(t, "AppController::OnTunnelState", tunnel,
		regexp.QuoteMeta("failsafeNotice_.Observe(0 < status.protocol_version,"),
		regexp.QuoteMeta("proto::IsFailsafeStop(status.stop_reason));"),
		regexp.QuoteMeta("SaveAppPref(kFailsafeAnnouncedPrefKey, failsafeNotice_.announced());"),
		regexp.QuoteMeta("if (announce) {"),
		regexp.QuoteMeta("tray_.ShowBalloon("))
}
