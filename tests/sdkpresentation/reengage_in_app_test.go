// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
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

// The header spells the sdk's ids so its spec needs no sdk header; they must be
// the sdk's (cgo urnetwork_sdk.hpp, from the in-app re-engagement sdk on).
// ReengageInApp.cpp static_asserts the same at compile time. Skipped with no
// such header around (URNETWORK_SDK_INCLUDE names one).
func TestReengageSpellsTheSdksValues(t *testing.T) {
	header := sdkHeaderWith(t, "class ReengageInApp")
	presentation := tests.ReadAppSource(t, "ReengagePresentation.h")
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
		dirs = append(dirs, filepath.Join(tests.RepositoryRoot(t), "app", "third_party", "urnetwork-sdk", arch))
	}
	for _, dir := range dirs {
		if data, err := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.h")); err == nil &&
			strings.Contains(string(data), marker) {
			return string(data)
		}
	}
	return ""
}
