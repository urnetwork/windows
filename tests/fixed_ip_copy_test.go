// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// Fixed IP keeps one exit for the session (connect stickyExit: a Fixed IP
// window has no standing spare and is never drained on the hourly lifetime),
// so the connect options' Fixed IP row says so in a note under its title
// (fixed_ip_subtitle, from the localizations store).

const fixedIpSubtitleKey = "fixed_ip_subtitle"

// The English subtitle is the store's, and every other locale has a
// translation of its own.
func TestFixedIpSubtitleCopy(t *testing.T) {
	root := repositoryRoot(t)
	english := reswValue(t, root, "en", fixedIpSubtitleKey)
	if english != "Keeps one exit for the session; changes only if that provider goes offline." {
		t.Fatalf("en/Resources.resw %s = %q", fixedIpSubtitleKey, english)
	}
	entries, err := os.ReadDir(filepath.Join(root, "app", "src", "App", "Strings"))
	if err != nil {
		t.Fatal(err)
	}
	for _, entry := range entries {
		if !entry.IsDir() || entry.Name() == "en" {
			continue
		}
		value := reswValue(t, root, entry.Name(), fixedIpSubtitleKey)
		if value == "" {
			t.Errorf("%s translation of %s missing", entry.Name(), fixedIpSubtitleKey)
		} else if value == english {
			t.Errorf("%s translation of %s is English", entry.Name(), fixedIpSubtitleKey)
		}
	}
}

// The connect options' Fixed IP row sets the note from the store key, and the
// note sits between the row's title and its switch.
func TestFixedIpRowShowsTheSubtitle(t *testing.T) {
	root := repositoryRoot(t)
	appDir := filepath.Join(root, "app", "src", "App")
	read := func(name string) string {
		source, err := os.ReadFile(filepath.Join(appDir, name))
		if err != nil {
			t.Fatal(err)
		}
		return string(source)
	}

	page := read("ConnectPage.cpp")
	if !strings.Contains(page, `w_.FixedIpNote().Text(Loc("`+fixedIpSubtitleKey+`"));`) {
		t.Errorf("ConnectPage.cpp does not set the Fixed IP note from %s", fixedIpSubtitleKey)
	}

	// the note sits in the Fixed IP row, between its title and its switch
	window := read("MainWindow.xaml")
	label := strings.Index(window, `x:Name="FixedIpLabel"`)
	note := strings.Index(window, `x:Name="FixedIpNote"`)
	toggle := strings.Index(window, `x:Name="FixedIpToggle"`)
	if label < 0 || toggle < 0 {
		t.Fatal("MainWindow.xaml has no Fixed IP row")
	}
	if note < label || toggle < note {
		t.Errorf("MainWindow.xaml: FixedIpNote is not in the Fixed IP row (label %d, note %d, toggle %d)",
			label, note, toggle)
	}
}

// The connect drawer's Fixed IP switch is enabled in every mode the sdk says
// it applies in (owner, 2026-12-08: "Allow it in Auto"; sdk 1a47a783
// urnet::canUseFixedIp, true for auto, quality, speed and unset), Auto among
// them: the app keeps no mode rule of its own, neither the switch's enabling
// nor Auto turning it off. The mode's window type is the one the profile is
// written with. Until the sdk's Advanced settings view controller gives the
// switch's state, this is its enabling.
func TestFixedIpSwitchFollowsTheSdk(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	header := stripComments(readAppSource(t, "SdkHost.h"))
	provideRequire(t, "SdkHost.h", header,
		"std::string WindowTypeFor(ConnectionMode mode);", "bool CanUseFixedIp(ConnectionMode mode);")
	windowType := definitionBody(t, "SdkHost.cpp", host, "std::string WindowTypeFor(ConnectionMode mode) {")
	signOutRequireInOrder(t, "WindowTypeFor", windowType,
		regexp.QuoteMeta("case ConnectionMode::Web:"), regexp.QuoteMeta("return urnet::WindowTypeQuality;"),
		regexp.QuoteMeta("case ConnectionMode::Streaming:"), regexp.QuoteMeta("return urnet::WindowTypeSpeed;"),
		regexp.QuoteMeta("return urnet::WindowTypeAuto;"))
	provideRequire(t, "CanUseFixedIp", definitionBody(t, "SdkHost.cpp", host, "bool CanUseFixedIp(ConnectionMode mode) {"),
		"return urnet::canUseFixedIp(WindowTypeFor(mode));")
	provideRequire(t, "SdkHost::WritePerformanceProfileLocked",
		definitionBody(t, "SdkHost.cpp", host, "void SdkHost::WritePerformanceProfileLocked(const PerformanceSettings& settings) {"),
		"const std::string windowType = WindowTypeFor(settings.mode);")

	page := stripComments(readAppSource(t, "ConnectPage.cpp"))
	seed := definitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::SeedConnectControls() {")
	provideRequire(t, "ConnectPage::SeedConnectControls", seed,
		"w_.FixedIpToggle().IsEnabled(urnw::CanUseFixedIp(settings.mode));")
	changed := definitionBody(t, "ConnectPage.cpp", page, "void ConnectPage::OnConnectionModeChanged(SelectorBar const&,")
	signOutRequireInOrder(t, "ConnectPage::OnConnectionModeChanged", changed,
		regexp.QuoteMeta("const urnw::ConnectionMode mode = SelectedMode();"),
		regexp.QuoteMeta("const bool fixedIpApplies = urnw::CanUseFixedIp(mode);"),
		regexp.QuoteMeta("if (!fixedIpApplies && w_.FixedIpToggle().IsOn()) {"),
		regexp.QuoteMeta("w_.FixedIpToggle().IsOn(false);"),
		regexp.QuoteMeta("w_.FixedIpToggle().IsEnabled(fixedIpApplies);"),
		regexp.QuoteMeta("PushPerformanceSettings();"))
	quitForbid(t, "ConnectPage.cpp", page, "the sdk says in which modes Fixed IP applies (urnet::canUseFixedIp)",
		"FixedIpToggle().IsEnabled(settings.mode != urnw::ConnectionMode::Auto)",
		"FixedIpToggle().IsEnabled(mode != urnw::ConnectionMode::Auto)",
		"mode == urnw::ConnectionMode::Auto && w_.FixedIpToggle().IsOn()")
}
