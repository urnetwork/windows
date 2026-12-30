// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"path/filepath"
	"strings"
	"testing"
)

// The release note the app bundles (App/ReleaseNotes.h), run as its C++ spec
// against the asset the localization store generates; and the call sites that
// need Windows, read from their sources with every comment blanked: the asset
// ships beside the exe, and Settings' App version row opens it.

// The app is unpackaged, so the note has to BE beside the exe: App.vcxproj
// copies it to $(OutDir)Assets, where the MSI's harvest and the portable zip
// take everything, and the sheet reads it from there for the UI language.
func TestReleaseNotesShipBesideTheExe(t *testing.T) {
	root := RepositoryRoot(t)
	project := parseXML(t, filepath.Join(root, "app", "src", "App", "App.vcxproj"))
	copied := false
	for _, node := range project.descendants(msbuildNamespace, "CopyFileToFolders") {
		if include, _ := node.attribute("Include"); include != `Assets\ReleaseNotes.json` {
			continue
		}
		if destination := node.child(msbuildNamespace, "DestinationFolders"); destination != nil &&
			strings.TrimSpace(destination.Text) == "$(OutDir)Assets" {
			copied = true
		}
	}
	if !copied {
		t.Error(`App.vcxproj does not copy Assets\ReleaseNotes.json to $(OutDir)Assets`)
	}
	listed := false
	for _, node := range project.descendants(msbuildNamespace, "ClInclude") {
		if include, _ := node.attribute("Include"); include == "ReleaseNotes.h" {
			listed = true
		}
	}
	if !listed {
		t.Error("App.vcxproj does not list ReleaseNotes.h")
	}

	sheets := StripComments(ReadAppSource(t, "SettingsSheets.cpp"))
	bundled := DefinitionBody(t, "SettingsSheets.cpp", sheets, "releasenotes::Note const* ReleaseNotesSheet::Bundled() {")
	signOutRequireInOrder(t, "ReleaseNotesSheet::Bundled", bundled,
		`ExeDir\(\);`,
		`dir / L"Assets" / L"ReleaseNotes\.json"`,
		`releasenotes::Parse\(body\.str\(\), PrimaryLanguage\(\)\)`,
		`catch \(\.\.\.\)`)
}

// The sheet shows the note as every app does (localizations README, "Release
// notes"): titled release_notes, then the note's title, the running build's
// version as the App version row shows it with the note's date (owner
// 2026-11-19; never the note's own version), its intro, then each section's
// heading over its bullets, in the note's own direction. The date is the
// reader's medium date of a calendar day: midnight UTC of the day, formatted in
// UTC.
func TestReleaseNotesTheSheetShowsTheNote(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "SettingsSheets.cpp"))
	build := DefinitionBody(t, "SettingsSheets.cpp", sheets,
		"void ReleaseNotesSheet::Build(XamlRoot const& root, releasenotes::Note const& note,")
	signOutRequireInOrder(t, "ReleaseNotesSheet::Build", build,
		`MakeSheet\(root, Loc\("release_notes"\)\);`,
		`content\.FlowDirection\(releasenotes::IsRightToLeft\(note\.locale\) \? FlowDirection::RightToLeft\s+: FlowDirection::LeftToRight\);`,
		`NoteLine\(note\.title\)`,
		`NoteDate\(note\.date\)`,
		`releasenotes::MetaLine\(Widen\(version\), day\)`,
		`NoteLine\(note\.intro\)`,
		`section\.heading`,
		`NoteLine\(item\)`,
		`dialog_\.Content\(scroll\);`)
	if strings.Contains(build, "note.version") {
		t.Error("ReleaseNotesSheet::Build shows the note's own version; the line names the running build (owner 2026-11-19)")
	}
	if strings.Contains(build, "version::kString") {
		t.Error("ReleaseNotesSheet::Build reads the running build itself; it shows the string the App version row hands it")
	}
	create := DefinitionBody(t, "SettingsSheets.cpp", sheets,
		"std::shared_ptr<ReleaseNotesSheet> ReleaseNotesSheet::Create(XamlRoot const& root,")
	ProvideRequire(t, "ReleaseNotesSheet::Create", create, "sheet->Build(root, note, version);")
	date := DefinitionBody(t, "SettingsSheets.cpp", sheets, "std::wstring NoteDate(std::string const& date) {")
	signOutRequireInOrder(t, "NoteDate", date,
		`releasenotes::ParseDay\(date\);`,
		`DateTimeFormatter formatter\(\s*L"month\.abbreviated day year"\);`,
		`releasenotes::EpochDays\(\*day\) \* 86'400`,
		`formatter\.Format\(winrt::clock::from_sys\(midnight\), L"UTC"\)`,
		`catch \(\.\.\.\)`)
}

// The version a report has to name can be copied as it is shown, in both version
// sections: the App version row's press opens the note, so Copy sits on the row
// above it.
func TestReleaseNotesTheVersionShownIsTheVersionCopied(t *testing.T) {
	settings := StripComments(ReadAppSource(t, "SettingsPage.cpp"))
	for signature, value := range map[string]string{
		"void SettingsPage::BuildVersionSection(Panel const& host) {":     "versionValue_",
		"void SettingsPage::BuildVersionFoldSection(Panel const& host) {": "versionValueFold_",
	} {
		body := DefinitionBody(t, "SettingsPage.cpp", settings, signature)
		ProvideRequire(t, signature, body, value+" = CopyVersionRow(card);")
	}
	row := DefinitionBody(t, "SettingsPage.cpp", settings, "TextBlock SettingsPage::CopyVersionRow(Panel const& card) {")
	signOutRequireInOrder(t, "SettingsPage::CopyVersionRow", row,
		`ValueActionRow\(card, Loc\("version_info"\), Loc\("copy"\), copy\);`,
		`copy\.Click\(`,
		`CopyToClipboard\(winrt::to_string\(value\.Text\(\)\)\);`,
		`snackbar_\.Show\(Loc\("copied"\), InfoBarSeverity::Success\);`,
		`return value;`)
}

// Both version sections (About's, and its fold copy at the foot of General)
// build the App version row in one place, which opens the note and is the
// plain value row when there is none. The sheet names the running build by the
// very string the row shows (urnw::version::kString).
func TestReleaseNotesTheAppVersionRowOpensThem(t *testing.T) {
	settings := StripComments(ReadAppSource(t, "SettingsPage.cpp"))
	for _, signature := range []string{
		"void SettingsPage::BuildVersionSection(Panel const& host) {",
		"void SettingsPage::BuildVersionFoldSection(Panel const& host) {",
	} {
		body := DefinitionBody(t, "SettingsPage.cpp", settings, signature)
		if strings.Count(body, "BuildAppVersionRow(card);") != 1 {
			t.Errorf("%s does not build the App version row with BuildAppVersionRow", signature)
		}
		if strings.Contains(body, `"app_version"`) {
			t.Errorf("%s builds an App version row of its own beside BuildAppVersionRow", signature)
		}
	}
	row := DefinitionBody(t, "SettingsPage.cpp", settings, "void SettingsPage::BuildAppVersionRow(Panel const& card) {")
	signOutRequireInOrder(t, "SettingsPage::BuildAppVersionRow", row,
		`Missing\("app_version", L"App version"\)`,
		`if \(!urnw::ReleaseNotesSheet::Bundled\(\)\) \{`,
		`ApplyValue\(ValueRow\(card, label\), urnw::version::kString\);`,
		`return;`,
		`NavRow\(card, label, value\);`,
		`ApplyValue\(value, urnw::version::kString\);`,
		`SetHelpText\(row, Loc\("release_notes"\)\);`,
		`row\.Click\(\[this\]\(auto const&, auto const&\) \{ ShowReleaseNotesSheet\(\); \}\);`)
	show := DefinitionBody(t, "SettingsPage.cpp", settings, "winrt::fire_and_forget SettingsPage::ShowReleaseNotesSheet() {")
	signOutRequireInOrder(t, "SettingsPage::ShowReleaseNotesSheet", show,
		`urnw::ReleaseNotesSheet::Bundled\(\);`,
		`if \(!note\) co_return;`,
		`urnw::ReleaseNotesSheet::Create\(self->Content\(\)\.XamlRoot\(\), \*note,\s+urnw::version::kString\);`,
		`releaseNotesSheet_->Dialog\(\)\.ShowAsync\(\);`)
}
