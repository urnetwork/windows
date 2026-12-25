// SPDX-License-Identifier: MPL-2.0

package tests

import "testing"

// An act that takes a recent sign-in was not done, and the person is still signed in: the
// Team's pages say to sign in again (TeamWords.cpp), and not that the role doesn't have it.
func TestSidecarTeamRefusalAsksForANewSignIn(t *testing.T) {
	const name = "TeamWords.cpp"
	page := stripComments(readAppSource(t, "Sidecar/Areas/Account/"+name))
	refusal := definitionBody(t, name, page, "hstring RefusalText(const std::string& errorId, const std::string& message) {")
	provideRequireOrder(t, "RefusalText", refusal,
		`if (errorId == urnet::SidecarTeamErrorSignInAgain) return Loc("api_error_sign_in_again");`, `return Loc("storage_act_refused");`)
}

// The review of a change to a Team's access rules (Areas/Account/TeamReview.cpp): the save
// puts in force what somebody else changed too, and the person reads that before they agree.
func TestSidecarTeamRulesSaveSaysWhatElseItSaves(t *testing.T) {
	const name = "TeamReview.cpp"
	page := stripComments(readAppSource(t, "Sidecar/Areas/Account/"+name))

	asked := definitionBody(t, name, page,
		"void AddAsked(std::vector<kit::Item>& items, const Change& change, const ReviewActs& acts, bool saving) {")
	provideRequireOrder(t, "AddAsked", asked, `Loc("team_rules_pending"), change.pending);`,
		`Loc("team_rules_left_out"), change.left_out);`)

	// each with what it is, and one that this app doesn't know is still said to be there
	record := definitionBody(t, name, page, "hstring RecordName(const std::string& id) {")
	provideRequire(t, "RecordName", record, "urnet::SidecarTeamRecordServices", "urnet::SidecarTeamRecordVersions",
		"urnet::SidecarTeamRecordPolicy", "urnet::SidecarTeamRecordBridge")
	provideRequireOrder(t, "RecordName", record, "urnet::SidecarTeamRecordBridge", `return Loc("team_rules_left_other");`)

	// a save that got no answer may have gone through
	provideRequireOrder(t, "RefusalOf", definitionBody(t, name, page, "hstring RefusalOf(const std::string& id) {"),
		`if (id == urnet::SidecarTeamErrorUnknown) return Loc("product_updates_email_outcome_unknown");`,
		`return Loc("storage_act_refused");`)

	// the same review stands before every change that writes the rules
	for _, screen := range []string{"TeamRulesScreen.cpp", "TeamGroupScreen.cpp", "TeamOwnRoleScreen.cpp", "TeamRolesScreen.cpp"} {
		provideRequire(t, screen, stripComments(readAppSource(t, "Sidecar/Areas/Account/"+screen)), " ReviewSheet(")
	}

	// the sheet's yes waits for the end of all of it, and starts again when it changes
	provideRequire(t, name, page, "parts.asked = AskedBy(change, {", ".agrees = true};")
}

// The page of a device that waits, after a recovery code was entered on it (SetUpScreen.cpp):
// an id without words of its own would say that the recovery ended.
func TestSidecarWaitingCodeNeedsASignature(t *testing.T) {
	const name = "SetUpScreen.cpp"
	page := stripComments(readAppSource(t, "Sidecar/Areas/Account/"+name))
	entered := definitionBody(t, name, page, "hstring EnteredWords(const WaitSnapshot& now) {")
	provideRequireOrder(t, "EnteredWords", entered,
		`if (code == urnet::SidecarWaitingCodeSignature) return Loc("waiting_code_signature");`, `return Loc("waiting_code_ended");`)
}
