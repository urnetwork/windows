// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// A failed account deletion shows the sheet's line chosen by the sdk's kind,
// urnet::deleteAccountErrorKindFor (owner 2026-12-08), never the call's own
// error: the sheet put Go's words under its line when offline.
func TestDeleteAccountFailureIsTheSdksKind(t *testing.T) {
	sheets := stripComments(readAppSource(t, "SettingsSheets.cpp"))
	if !strings.Contains(sheets, "urnet::deleteAccountErrorKindFor(err.value_or(std::string()), result.has_value(),") {
		t.Error("SettingsSheets.cpp does not ask the sdk's kind of a failed deletion")
	}
	if strings.Contains(sheets, "err ? &*err : nullptr, result.has_value(), serverError,") {
		t.Error("SettingsSheets.cpp still hands the call's own error to the sheet")
	}
}
