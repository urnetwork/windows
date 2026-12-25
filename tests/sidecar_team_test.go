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
