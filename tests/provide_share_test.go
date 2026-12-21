// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"strings"
	"testing"
)

// The Connect page's sharing limits (App/ProvideSharePresentation.h; sdk
// provide_share.go, owner decision 2026-11-28, feature 10): the C++ spec,
// alone and against the generated sdk header, and the wiring of SdkHost, the
// page and the markup, read from the app sources with comments stripped.

// The two pickers' values, No limit first and a limit the cli set in its
// place, the selection, the whole Mbps of a speed, and the line under them.
func TestProvideSharePresentation(t *testing.T) {
	t.Parallel()
	RunProvideShareTests(t, BuildProvideShareTests(t))
}

// SdkHost and the page cannot be built off Windows: the device's status
// reaches the page through the drawer's subscriptions, seeded once and
// cleared when the session ends; a picker writes both limits on the write
// worker, the other one read from the device there; the group is hidden,
// never disabled, while there is no status, right under the router port
// mapping row; and every string it shows is the store's.
func TestProvideShareWiring(t *testing.T) {
	root := RepositoryRoot(t)

	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	subscribe := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::SubscribeDrawer() {")
	ProvideRequire(t, "SdkHost::SubscribeDrawer", subscribe,
		"presentationSubs_.push_back(device_->addProvideShareStatusChangeListener(",
		"NoteProvideShareStatus(generation, std::move(status));",
		`ReadSdkList(loggedProvideShareStatus, "getProvideShareStatus",`)
	ProvideRequireOrder(t, "SdkHost::SubscribeDrawer", subscribe,
		"device_->addProvideShareStatusChangeListener(", "device_->getProvideShareStatus()")
	clear := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::ClearDrawer(bool sessionEnding) {")
	ProvideRequire(t, "SdkHost::ClearDrawer", clear,
		"if (sessionEnding && onProvideShareStatus_) onProvideShareStatus_(std::nullopt);")
	set := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::SetProvideShareLimits(")
	quitRequireSequence(t, "SdkHost::SetProvideShareLimits", set,
		regexp.QuoteMeta(`PostWrite("set provide share limits",`),
		regexp.QuoteMeta("std::scoped_lock lock(mutex_);"),
		regexp.QuoteMeta("if (!device_) return;"),
		regexp.QuoteMeta("if (maxBytesPerSecond) device_->setProvideShareMaxBytesPerSecond(*maxBytesPerSecond);"),
		regexp.QuoteMeta("if (monthlyByteCount) device_->setProvideShareMonthlyByteCount(*monthlyByteCount);"))
	header := StripComments(ReadAppSource(t, "SdkHost.h"))
	ProvideRequire(t, "SdkHost.h", header,
		"void SetProvideShareStatusHandler(ProvideShareStatusHandler h) {",
		"ProvideShareStatusHandler onProvideShareStatus_;",
		"void SetProvideShareLimits(std::optional<int64_t> maxBytesPerSecond,")

	page := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	feeds := functionBody(page, "void ConnectPage::WireDrawerFeeds(")
	// the argument comments are blanked with the rest
	quitRequireSequence(t, "the sharing limits' push",
		handlerSource(t, "ConnectPage.cpp", feeds, "sdk.SetProvideShareStatusHandler("),
		regexp.QuoteMeta("queue.TryEnqueue("), regexp.QuoteMeta("page.provideShareStatus_ = status;"),
		`page\.ApplyProvideShareRows\(\s*false\);`)
	rows := DefinitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplyProvideShareRows(bool restring) {")
	ProvideRequire(t, "ConnectPage::ApplyProvideShareRows", rows,
		"w_.ProvideShareGroup().Visibility(shown ? Visibility::Visible : Visibility::Collapsed);",
		"provideshare::SpeedChoices(status.max_bytes_per_second)",
		"provideshare::MonthlyChoices(status.monthly_byte_count)",
		"updatingControls_ = true;",
		"provideshare::StatusLineFor(status)",
		`urnw::Format("provide_share_limit_reached",`,
		"urnw::FormatLocalDate(status.period_end_millis)",
		`urnw::Format("provide_share_used_of_limit", shared,`,
		"urnw::FormatByteCountCompact(status.monthly_byte_count)",
		`urnw::Format("provide_share_used", shared);`,
		"urnw::FormatByteCountCompact(status.byte_count)")
	requireNone(t, "ConnectPage::ApplyProvideShareRows", rows, "IsEnabled(", "SetProvideShareLimits(")
	ProvideRequire(t, "the pickers' labels", page,
		`if (bytesPerSecond <= 0) return Loc("provide_share_no_limit");`,
		`urnw::Format("provide_share_speed_mbps", provideshare::SpeedMbps(bytesPerSecond))`,
		`if (byteCount <= 0) return Loc("provide_share_no_limit");`,
		"return H(urnw::FormatByteCountCompact(byteCount));")
	for signature, write := range map[string]string{
		"void ConnectPage::OnProvideShareSpeedChanged() {":   "Sdk().SetProvideShareLimits(maxBytesPerSecond, std::nullopt);",
		"void ConnectPage::OnProvideShareMonthlyChanged() {": "Sdk().SetProvideShareLimits(std::nullopt, monthlyByteCount);",
	} {
		changed := DefinitionBody(t, "ConnectPage.cpp", page, signature)
		ProvideRequireOrder(t, signature, changed, "if (updatingControls_) return;", "if (!provideShareStatus_) return;")
		ProvideRequireOrder(t, signature, changed, "if (!provideShareStatus_) return;", write)
		// nothing rebuilt inside the picker's own selection change
		requireNone(t, signature, changed, "ApplyProvideShareRows(", "Items()")
	}
	initialize := DefinitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::Initialize() {")
	ProvideRequire(t, "ConnectPage::Initialize", initialize,
		"w_.ProvideShareSpeedPicker().SelectionChanged(", "self->connect().OnProvideShareSpeedChanged();",
		"w_.ProvideShareMonthlyPicker().SelectionChanged(", "self->connect().OnProvideShareMonthlyChanged();")
	applyStrings := DefinitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::ApplyStrings() {")
	quitRequireSequence(t, "ConnectPage::ApplyStrings", applyStrings,
		regexp.QuoteMeta(`w_.ProvideShareLabel().Text(Loc("provide_share_limits"));`),
		regexp.QuoteMeta(`w_.ProvideShareSpeedLabel().Text(Loc("provide_share_max_speed"));`),
		regexp.QuoteMeta(`w_.ProvideShareMonthlyLabel().Text(Loc("provide_share_monthly_limit"));`),
		regexp.QuoteMeta(`w_.ProvideShareHelpText().Text(Loc("provide_share_limits_help"));`),
		`ApplyProvideShareRows\(\s*true\);`)

	// The markup: the group right under the router port mapping row, ahead of
	// the connect options, hidden until a status shows it, each picker named
	// by its title.
	xaml := ReadAppSource(t, "MainWindow.xaml")
	ProvideRequire(t, "MainWindow.xaml", xaml,
		`<StackPanel x:Name="ProvideShareGroup" Visibility="Collapsed">`,
		`AutomationProperties.LabeledBy="{Binding ElementName=ProvideShareSpeedLabel}"`,
		`AutomationProperties.LabeledBy="{Binding ElementName=ProvideShareMonthlyLabel}"`)
	ProvideRequireOrder(t, "MainWindow.xaml", xaml, `x:Name="PortMappingRow"`, `x:Name="ProvideShareGroup"`)
	ProvideRequireOrder(t, "MainWindow.xaml", xaml, `x:Name="ProvideShareGroup"`, `x:Name="ConnectOptionsLabel"`)
	group := sourceBetween(t, "MainWindow.xaml", xaml, `x:Name="ProvideShareGroup"`, `x:Name="ConnectOptionsLabel"`)
	for _, pattern := range []string{
		`<TextBlock x:Name="ProvideShareLabel"[^>]*Style="\{StaticResource UrGroupHeaderTextStyle\}"`,
		`<ComboBox x:Name="ProvideShareSpeedPicker"`,
		`<ComboBox x:Name="ProvideShareMonthlyPicker"`,
		`<TextBlock x:Name="ProvideShareStatusText"[^>]*Style="\{StaticResource UrRowNoteStyle\}"`,
		`<TextBlock x:Name="ProvideShareHelpText"[^>]*Style="\{StaticResource UrRowNoteStyle\}"`,
	} {
		if !regexp.MustCompile(pattern).MatchString(group) {
			t.Errorf("MainWindow.xaml: the sharing limits group is missing %s", pattern)
		}
	}
	requireNone(t, "the sharing limits group", group, "IsEnabled=", "SelectedIndex=", "SelectionChanged=")

	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="ProvideSharePresentation.h" />`) {
		t.Error("App.vcxproj does not list ProvideSharePresentation.h")
	}

	// the strings, as the spec words them
	for key, want := range map[string]string{
		"provide_share_limits":        "Sharing limits",
		"provide_share_max_speed":     "Max sharing speed",
		"provide_share_monthly_limit": "Monthly data limit",
		"provide_share_no_limit":      "No limit",
		"provide_share_speed_mbps":    "{} Mbps",
		"provide_share_used":          "{} shared this month",
		"provide_share_used_of_limit": "{0} of {1} shared this month",
		"provide_share_limit_reached": "Monthly limit reached. Sharing with others resumes {}.",
		"provide_share_limits_help":   "A limit lowers how much this device shares, which can lower its reliability ranking and its earnings.",
	} {
		if got := ReswValue(t, root, "en", key); got != want {
			t.Errorf("en resw %s = %q, want %q", key, got, want)
		}
	}
}
