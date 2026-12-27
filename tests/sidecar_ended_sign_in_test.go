// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The sdk's desktop host says when this app signs out, why, and whether this computer is being cleared of a network
// (App/Sidecar/Host/SidecarHost.h). The app does what it asks, once, and never to somebody who signed in since; it draws
// nothing of a person who left; and it decides none of it itself.
func TestTheSharedHostEndsTheSignIn(t *testing.T) {
	host := StripComments(ReadAppSource(t, "Sidecar/Host/SidecarHost.cpp"))
	body := func(signature string) string { return DefinitionBody(t, "SidecarHost.cpp", host, signature) }
	ask := body("void SidecarHost::AskApp(bool itsSignIn) {")
	ProvideRequireOrder(t, "SidecarHost::AskApp", ask, "if (!itsSignIn || signOut == 0 || signOut == signOutId_) return;", "signOutId_ = signOut;")
	ProvideRequireOrder(t, "SidecarHost::AskApp", ask, "signOutId_ = signOut;", "callbacks_.signOut();")
	// what the app keeps by the network itself goes before it signs out, which takes the network's name with it
	ProvideRequireOrder(t, "SidecarHost::AskApp", ask, "callbacks_.networkDeleted(deleted);", "callbacks_.signOut();")
	if strings.Count(host, "callbacks_.signOut()") != 1 {
		t.Error("the app is asked to sign out in more than one place")
	}
	// a snapshot that was read for another sign-in shows nothing of a person
	view := body("void SidecarHost::OnView(const HostHolder::SnapshotPtr& view) {")
	ProvideRequireOrder(t, "SidecarHost::OnView", view, "const bool its = view && signIn_ && view->signIn == signIn_;", "if (!its) ForgetPerson();")
	ProvideRequireOrder(t, "SidecarHost::OnView", view, "if (!its) ForgetPerson();", "callbacks_.onChanged();")
	ProvideRequireOrder(t, "SidecarHost::OnView", view, "callbacks_.onChanged();", "if (view) AskApp(its);")
	ProvideRequire(t, "SidecarHost::ForgetPerson", body("void SidecarHost::ForgetPerson() {"), "view_.shell = {};", "view_.daemon = {};",
		"view_.said.account_notice_id.clear();")
	signIn := body("void SidecarHost::SetSignIn(std::optional<uint64_t> signIn) {")
	ProvideRequireOrder(t, "SidecarHost::SetSignIn", signIn, "signIn_ = signIn;", "ForgetPerson();")
	ProvideRequireOrder(t, "SidecarHost::SetSignIn", signIn, "ForgetPerson();", "callbacks_.onChanged();")

	app := StripComments(ReadAppSource(t, "AppController.cpp"))
	callbacks := DefinitionBody(t, "AppController.cpp", app, "sidecar::SidecarHost::Callbacks AppController::SidecarCallbacks() {")
	ProvideRequire(t, "AppController::SidecarCallbacks", callbacks, ".signOut = [this] { sdk_.Logout(); },",
		".networkDeleted = [](const std::string& networkId) { ForgetBittensorKey(networkId); },")
	progress := handlerSource(t, "AppController.cpp", app, "sdk_.SetSignOutProgressHandler(")
	ProvideRequireOrder(t, "the sign-out's progress", progress, "if (sdk_.SigningOut()) {", "sidecar_.BeginSignOut();")
	ProvideRequireOrder(t, "the sign-out's progress", progress, "sidecar_.BeginSignOut();", "sidecar_.SignedOut();")
	// a sign-out that the server asked for ends in one place, and the page that deletes an account in none
	if got := strings.Count(app, "sdk_.Logout();"); got != 1 {
		t.Errorf("AppController.cpp signs out from %d places, want the shared host's alone", got)
	}
	for name, source := range appSourceFiles(t, ".cpp", ".h") {
		source = StripComments(source)
		for _, call := range []string{"getAuthLogoutCause(", "getAccountSignInRequiredCause(", "auth_logout_cause(", "eraseDeletedNetwork(", "eraseLeftData("} {
			if strings.Contains(source, call) {
				t.Errorf("%s decides by %s) what is the shared host's", name, call)
			}
		}
	}

	// the sign-in page says why, once; the window says that the account asks for its sign-in, until the person closes it
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	said := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::ApplySignedOutNotice() {")
	ProvideRequireOrder(t, "MainWindow::ApplySignedOutNotice", said, "urnw::authlogout::SignOutNoticeKey(host.signOutNoticeId())", "login_->ShowSignedOutNotice(")
	ProvideRequireOrder(t, "MainWindow::ApplySignedOutNotice", said, "login_->ShowSignedOutNotice(", "host.SignOutNoticeSeen();")
	ProvideRequire(t, "SidecarHost::SignOutNoticeSeen", body("void SidecarHost::SignOutNoticeSeen() {"),
		"view_.said.sign_out_notice_id.clear();", "host.host().noticeSeen();")
	changed := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OnSidecarChanged() {")
	ProvideRequireOrder(t, "MainWindow::OnSidecarChanged", changed, "if (previewUi_) return;", "ApplyAccountSignInNotice();")
	ProvideRequireOrder(t, "MainWindow::OnSidecarChanged", changed, "if (!identityShown_) ApplySignedOutNotice();", "isOpen()")

	// while this computer is cleared the page says so over the whole window, where nothing takes a press
	erasing := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::ApplyErasing() {")
	ProvideRequireOrder(t, "MainWindow::ApplyErasing", erasing, "HomeNav().IsEnabled(!erasing);", "over.Append(page);")
	ProvideRequire(t, "MainWindow::ApplyErasing", erasing, `AddSaid(words, "erasing", Loc("deleted_network_erasing")`, "over.RemoveAt(at);")
	if strings.Contains(erasing, "Button") || strings.Contains(erasing, "kit::Action") {
		t.Error("the page that this computer is being cleared has something to press")
	}
	ProvideRequireOrder(t, "MainWindow::OnSidecarChanged", changed, "ApplyErasing();", "isOpen()")
}
