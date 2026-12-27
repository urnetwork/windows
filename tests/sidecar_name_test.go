// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The network's name: X's hand-back is no sign-in, every act on a name goes through the shared controller, and
// nothing that somebody else wrote is drawn as the app's own words.
func TestANameReturnIsNoSignIn(t *testing.T) {
	links := DefinitionBody(t, "WalletConnect.cpp", StripComments(ReadAppSource(t, "WalletConnect.cpp")), "bool WalletConnect::HandleDeepLink(")
	ProvideRequireOrder(t, "HandleDeepLink", links, "urnet::isSidecarNameReturnUrl(url)", "on_name_return(url);", "return true;",
		"urnet::isXSignInReturnUrl(url)")
	shell := DefinitionBody(t, "SidecarShell.cpp", StripComments(ReadAppSource(t, "Sidecar/Shell/SidecarShell.cpp")), "void SidecarShell::NameReturned(")
	ProvideRequireOrder(t, "NameReturned", shell, "if (ended_) return;", "name_->returned = url;", "name_->onReturned();", "Follow(Section::Account, {{account::kName, \"\"}});")
}

func TestTheNamePageAsksAndPassesOn(t *testing.T) {
	const pageName = "Sidecar/Areas/Account/NameScreen.cpp"
	page := StripComments(ReadAppSource(t, pageName))
	// X's page opens in the person's own browser, once for each new address
	draw := DefinitionBody(t, pageName, page, "void Draw(const Snapshot* snapshot) override {")
	ProvideRequireOrder(t, pageName, draw, "browserVersion_ < browser", "OpenLink(now_->browser_url);", "browserVersion_ = browser;")
	// what takes a name or an address is asked first, and a claim agrees to exactly what the sheet showed
	ProvideRequireOrder(t, pageName, DefinitionBody(t, pageName, page, "void AddClaim("), "Ask({.title = Say(\"name_claim_cancel_title\"", "c.cancelClaim(id);")
	ProvideRequireOrder(t, pageName, DefinitionBody(t, pageName, page, "void AddAddresses("), "Ask({.title = Say(\"name_address_publish_title\"", "c.publishAddress(host);",
		"Ask({.title = Say(\"name_address_end_title\"", "c.endAddress(host);")
	ProvideRequireOrder(t, pageName, DefinitionBody(t, pageName, page, "void AddOffer("), "offer.can_claim)", "c.claim(digest);", ".agrees = true", "parts.asked = AskedBy(offer);")
	ProvideRequireOrder(t, pageName, DefinitionBody(t, pageName, page, "void DrawHandOver("), "c.handOverName(digest);", ".enabled = over.can_send", "parts.asked =")
	// nothing goes to the names team without the box
	for _, form := range []struct{ file, function, can string }{
		{pageName, "void DrawObjection(", "objection.can_send"},
		{"Sidecar/Areas/Account/NameCaseScreen.cpp", "void AddWriting(", "now.can_send"},
	} {
		body := DefinitionBody(t, form.file, StripComments(ReadAppSource(t, form.file)), form.function)
		ProvideRequireOrder(t, form.file, body, "AddNameBox(", form.can)
	}
	forms := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/NameFormScreens.cpp"))
	if boxes, sends := strings.Count(forms, "AddNameBox("), strings.Count(forms, "c.send();"); boxes != 2 || sends != 2 {
		t.Errorf("the two forms have %d boxes and %d ways to send, want 2 and 2", boxes, sends)
	}
}

func TestReportThisNameStandsWhereNamesDo(t *testing.T) {
	for file, place := range map[string]string{
		"MainWindow.xaml.cpp":                           "urnet::SidecarNameReportPlaceLeaderboard",
		"Sidecar/Areas/Account/TeamJoinScreen.cpp":      "urnet::SidecarNameReportPlaceInvite",
		"Sidecar/Areas/Account/NetworkSharesScreen.cpp": "urnet::SidecarNameReportPlaceShare",
		"Sidecar/Areas/Burner/MessageScreen.cpp":        "urnet::SidecarNameReportPlaceMail",
	} {
		ProvideRequire(t, file, StripComments(ReadAppSource(t, file)), place)
	}
	wallet := StripComments(ReadAppSource(t, "WalletPage.cpp"))
	// never one's own, and never one that isn't shown
	ProvideRequire(t, "WalletPage.cpp", wallet, "AddNameMenu(row.root, isOwn || masked ? std::string{} : earner.network_name);",
		"AddNameMenu(row.root, isOwn || anon ? std::string{} : r.displayName);")
}
