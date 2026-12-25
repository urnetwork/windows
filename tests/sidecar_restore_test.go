// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// "Restore from an export", which writes a storage and ends the access of the export's other
// devices: nothing starts before the person said that none of them is left, and the 12 words
// go to the sdk alone.
func TestSidecarRestoreFromAnExport(t *testing.T) {
	const name = "RestoreScreen.cpp"
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/"+name))
	may := restoreMethod(t, page, "bool MayRestore() const {")
	ProvideRequire(t, "MayRestore", may, "!isBusy()", "TakesExport()", "noneLeft_", "ExportStops(*shown_->export_).empty()")
	ProvideRequire(t, "Restore", restoreMethod(t, page, "void Restore() {"), "if (MayRestore())")
	if count := strings.Count(page, "c.restore("); count != 1 {
		t.Errorf("%s restores in %d places", name, count)
	}

	// what was said of one export isn't said of another
	draw := restoreMethod(t, page, "void Draw(const Snapshot* snapshot) override {")
	ProvideRequire(t, "Draw", draw, "if (Chosen() != was) noneLeft_ = false;", "awake_.Set(shown_ && shown_->can_cancel);")

	// what the export costs is said before the switch that allows it
	chosen := restoreMethod(t, page, "bool AddChosen(std::vector<kit::Item>& items, settings::Asked& asked, const Export& chosen) {")
	ProvideRequireOrder(t, "AddChosen", chosen, "ExportStops(chosen)", "AddDevices(items, chosen);")
	ProvideRequireOrder(t, "AddChosen", chosen, `Loc("storage_restore_other_device_app")`, `Loc("storage_restore_none_left")`)
	ProvideRequireOrder(t, "AddChosen", chosen, `Loc("storage_restore_mail")`, `Loc("storage_restore_none_left")`)

	// the words: in the hidden field, wiped after the call, out of captures while they show
	ProvideRequireOrder(t, "Send", restoreMethod(t, page, "void Send(SecretField& field, std::function<bool(const Controller&, const std::string&)> act) {"),
		"act(c, words)", "apikeys::Wipe(words);")
	ProvideRequire(t, "DrawNow", restoreMethod(t, page, "void DrawNow() {"), "ShowsSecret(code_.isShown() || again_.isShown());")

	// a computer that restores, or waits after that, is led to this page from any other
	shell := StripComments(ReadAppSource(t, "Sidecar/Shell/Screen.cpp"))
	ProvideRequireOrder(t, "NetworkAction", shell, "urnet::SidecarWaitingRestoreWords", "open(account::kRestore);")
}

// The method of the page's class at signature. definitionBody would read on to the end of a
// function outside of it.
func restoreMethod(t *testing.T, page, signature string) string {
	t.Helper()
	_, body, found := strings.Cut(page, "\n  "+signature+"\n")
	if !found {
		t.Fatalf("the restore page has no %s", signature)
	}
	body, _, found = strings.Cut(body, "\n  }\n")
	if !found {
		t.Fatalf("%s has no end", signature)
	}
	return body
}
