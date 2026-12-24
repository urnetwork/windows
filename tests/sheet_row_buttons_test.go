// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"strings"
	"testing"
)

// The rows of the location chooser, the provider locations sheet and the transport
// settings are Buttons, so a keyboard and a screen reader reach them. Read with
// every comment blanked.

// A Button's Click comes from the press, so inside a row an action of its own has to
// be a Button too. The client id and the extender address copied on Tapped and marked
// it handled, which stopped a Grid's Tapped and does not stop a Button's Click: a
// click on either copied it and also selected the row.
func TestAnActionInsideASheetRowIsItsOwnButton(t *testing.T) {
	sheet := StripComments(ReadAppSource(t, "ProviderLocationsSheet.cpp"))
	row := functionBody(sheet, "Button ProviderLocationsSheet::MakeProviderRow(")
	quitRequireSequence(t, "ProviderLocationsSheet::MakeProviderRow", row,
		regexp.QuoteMeta(`Button idButton = kit::MakeRowLineButton(idText, Loc("copy_client_id"));`),
		regexp.QuoteMeta("idButton.Click("), regexp.QuoteMeta("self->CopyClientId(copyId);"),
		regexp.QuoteMeta("Button rowButton = kit::MakeRowButton(grid, hstring{announced});"),
		regexp.QuoteMeta("rowButton.Click("), regexp.QuoteMeta("self->Select(selectId);"))
	line := functionBody(sheet, "Button ProviderLocationsSheet::MakeExtenderLine(")
	quitRequireSequence(t, "ProviderLocationsSheet::MakeExtenderLine", line,
		regexp.QuoteMeta("kit::MakeRowLineButton(line, "),
		regexp.QuoteMeta("lineButton.Click("), regexp.QuoteMeta("self->CopyExtenderAddress(copyIp);"))

	stats := StripComments(ReadAppSource(t, "StatsSheets.cpp"))
	chooser := StripComments(ReadAppSource(t, "LocationSheets.cpp"))
	for name, body := range map[string]string{
		"ProviderLocationsSheet::MakeProviderRow":    row,
		"ProviderLocationsSheet::MakeExtenderLine":   line,
		"TransportSettingsSheet::BuildModeRow":       functionBody(stats, "void TransportSettingsSheet::BuildModeRow("),
		"LocationChooserSheet::MakeLocationRow":      functionBody(chooser, "Button LocationChooserSheet::MakeLocationRow("),
		"LocationChooserSheet::MakePeerRow":          functionBody(chooser, "Button LocationChooserSheet::MakePeerRow("),
		"LocationChooserSheet::MakeBestAvailableRow": functionBody(chooser, "Button LocationChooserSheet::MakeBestAvailableRow("),
	} {
		quitForbid(t, name, body, "a tap inside a row Button also clicks the row", ".Tapped(")
		if !strings.Contains(body, "kit::MakeRow") {
			t.Errorf("%s is not a row Button (kit::MakeRowButton)", name)
		}
	}
}

// The provider row's text column holds the client id, the extender lines and "Stay on
// this exit", so the column can't be taken out of the accessible view as a whole.
func TestAProviderRowKeepsItsButtonsReachable(t *testing.T) {
	sheet := StripComments(ReadAppSource(t, "ProviderLocationsSheet.cpp"))
	row := functionBody(sheet, "Button ProviderLocationsSheet::MakeProviderRow(")
	if regexp.MustCompile(`SetAccessibilityView\(\s*text\s*,`).MatchString(row) {
		t.Error("MakeProviderRow hides its whole text column, with the buttons in it, from a screen reader")
	}
	quitRequireSequence(t, "ProviderLocationsSheet::MakeProviderRow", row,
		regexp.QuoteMeta("text.Children().Append(stayButton);"),
		regexp.QuoteMeta(`SetName(remove, Loc("advanced_remove_provider"));`))
}

// The check of the chosen transport is drawn by opacity, so the row says it is
// selected, each time the draft changes.
func TestTheChosenTransportIsAnnounced(t *testing.T) {
	stats := StripComments(ReadAppSource(t, "StatsSheets.cpp"))
	quitRequireSequence(t, "TransportSettingsSheet::BuildModeRow",
		functionBody(stats, "void TransportSettingsSheet::BuildModeRow("),
		regexp.QuoteMeta("modeRows_.push_back(ModeRowUi{mode, rowButton, check});"))
	quitRequireSequence(t, "TransportSettingsSheet::SyncFromDraft",
		functionBody(stats, "void TransportSettingsSheet::SyncFromDraft("),
		regexp.QuoteMeta("const bool chosen = row.mode == selected;"),
		`SetFullDescription\(\s*row\.button, chosen \? pages::Adv\("adv_selected", L"selected"\) : hstring\{\}\);`)
}
