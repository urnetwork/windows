package tests

import (
	"strings"
	"testing"
)

// The screens of what the sdk says since: each draws the view's fields and calls the named
// functions, and words nothing by a rule of its own.

func gapsSource(t *testing.T, path string) string {
	return StripComments(ReadAppSource(t, "Sidecar/Areas/"+path))
}

// A session that a removed device wrote and nobody checked: marked quietly, said once over its
// thread, and gone on with only by a press of the person.
func TestSidecarNotChecked(t *testing.T) {
	sheet := gapsSource(t, "Bot/SwitchSheet.cpp")
	ProvideRequire(t, "SwitchSheet.cpp", sheet,
		"switching.error_id == urnet::SidecarSessionErrorNotChecked",
		`Loc("sessions_not_checked_title")`,
		`Say("sessions_not_checked_body", InSentence(switching.not_checked_device_name))`,
		`Loc("sessions_not_checked_none")`,
		`Say("sessions_not_checked_start", DateTimeText(switching.last_checked->time_millis))`,
		`Say("sessions_not_checked_last", DateTimeText(switching.last_checked->time_millis))`,
		"if (switching.from_last_checked && switching.last_checked) {")
	if n := strings.Count(sheet, "planFromLastChecked()"); n != 1 {
		t.Errorf("planFromLastChecked is called %d times, and only the button calls it", n)
	}

	ProvideRequire(t, "SessionsScreen.cpp", gapsSource(t, "Bot/SessionsScreen.cpp"),
		`session.not_checked ? Loc("sessions_not_checked")`)
	for _, name := range []string{"Bot/RunScreen.cpp", "Bot/RemoteScreen.cpp"} {
		ProvideRequire(t, name, gapsSource(t, name), "not_checked))",
			`Say("thread_not_checked", InSentence(one.device_name))`)
	}
	rows := gapsSource(t, "Bot/ThreadViews.cpp")
	ProvideRequire(t, "ThreadViews.cpp", rows,
		`Say("thread_gone_hidden", InSentence(row.gone_device))`,
		`Loc("thread_not_checked_part")`,
		"SetErases(words, row);")
}
