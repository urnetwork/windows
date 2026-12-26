// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// What the sign-in through a Team's own identity provider shows, when it opens the browser
// and which of the person's own sign-ins is linked first (App/TeamSignInFlow.h).
func TestTeamSignInFlow(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the Team sign-in tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "team-sign-in-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "team-sign-in-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build the Team sign-in tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("Team sign-in: %v\n%s", err, output)
	}
}

// A sign-in of the person's own is linked to the Team's only where they made it on the
// sign-in screen. One from outside never is: a code or a link that opened the app, a kept
// sign-in, a switch of networks.
func TestTeamSignInLinksOnlyTheScreensOwnSignIns(t *testing.T) {
	host := SdkHostSource(t)
	made := []string{
		"void SdkHost::LoginWithPassword(",
		"void SdkHost::StartLogin(",
		"void SdkHost::SendNetworkCreate(",
		"void SdkHost::VerifyCode(",
		"void SdkHost::LoginWithSeedphrase(",
		"void SdkHost::ConfirmInstantAccount(",
		"void SdkHost::AuthLoginWithSso(",
		"void SdkHost::AuthLoginWithWallet(",
	}
	for _, signature := range made {
		body := DefinitionBody(t, "SdkHost.cpp", host, signature)
		if got := strings.Count(body, "LinkedFirst("); got != 1 {
			t.Errorf("%s asks %d times whether its sign-in is linked first, want once", signature, got)
			continue
		}
		ProvideRequireOrder(t, signature, body, "LinkedFirst(", "RegisterNetworkClient(")
	}
	// those, and the one that asks
	if got, want := strings.Count(host, "LinkedFirst("), len(made)+1; got != want {
		t.Errorf("SdkHost.cpp names LinkedFirst %d times, want %d: a sign-in that came from outside must not be linked", got, want)
	}
	for _, signature := range []string{
		"void SdkHost::LoginWithCode(", "void SdkHost::RetryRegistration(", "void SdkHost::SwitchNetwork(",
		"void SdkHost::RegisterNetworkClient(", "void SdkHost::FinishSignIn(",
	} {
		if strings.Contains(DefinitionBody(t, "SdkHost.cpp", host, signature), "LinkedFirst(") {
			t.Errorf("%s links a sign-in that the person didn't make on the sign-in screen", signature)
		}
	}
	app := StripComments(ReadAppSource(t, "AppController.cpp"))
	ProvideRequire(t, "AppController.cpp", app, "return teamSignIn_.TakesOwn(byJwt, epoch, done);")
	own := DefinitionBody(t, "TeamSignIn.cpp", StripComments(ReadAppSource(t, "TeamSignIn.cpp")), "void TeamSignIn::OnOwn(")
	// asked again on the UI thread, where the person may have left the link meanwhile
	ProvideRequireOrder(t, "OnOwn", own, "if (!flow_.TakesOwn()) {", "c.link(byJwt);")
}

// The provider's page is any Team's to choose: it opens in the system's browser alone, and
// what redeems the sign-in is kept, for this Windows user, before the browser has it.
func TestTeamSignInOpensTheSystemsBrowser(t *testing.T) {
	app := StripComments(ReadAppSource(t, "AppController.cpp"))
	ProvideRequire(t, "AppController.cpp", app, ".browse = sidecar::PageOpener(")
	source := StripComments(ReadAppSource(t, "TeamSignIn.cpp"))
	hear := DefinitionBody(t, "TeamSignIn.cpp", source, "void TeamSignIn::Hear(")
	ProvideRequireOrder(t, "Hear", hear, "Keep(c);", "browse(url)")
	keep := DefinitionBody(t, "TeamSignIn.cpp", source, "void Keep(")
	ProvideRequireOrder(t, "Keep", keep, "if (kept.empty()) {", "DropKept();")
	ProvideRequire(t, "WriteKept", DefinitionBody(t, "TeamSignIn.cpp", source, "bool WriteKept("),
		"::CryptProtectData(", "CRYPTPROTECT_UI_FORBIDDEN")
	if strings.Contains(source, "CRYPTPROTECT_LOCAL_MACHINE") {
		t.Error("TeamSignIn.cpp keeps the sign-in for every user of the computer")
	}
	for _, name := range []string{"TeamSignIn.cpp", "TeamSignInCard.cpp", "Sidecar/Areas/Account/TeamRepairScreen.cpp"} {
		text := StripComments(ReadAppSource(t, name))
		if strings.Contains(text, "WebView") {
			t.Errorf("%s shows a page in a view of the app", name)
		}
	}
	// no address, code or credential goes to the log
	for _, call := range regexp.MustCompile(`Log(Info|Warn|Error)\([^;]*;`).FindAllString(source, -1) {
		if !regexp.MustCompile(`^Log\w+\("[^"{}]*"\);$`).MatchString(call) {
			t.Errorf("TeamSignIn.cpp logs more than fixed words: %s", call)
		}
	}
}

// The return is the sdk's to know, and no other reader of a link sees it. It can come to an
// app that was started for it: what was kept is read before the controller hears of it.
func TestTeamSignInReturnComesFirst(t *testing.T) {
	app := StripComments(ReadAppSource(t, "AppController.cpp"))
	link := DefinitionBody(t, "AppController.cpp", app, "void AppController::HandleDeepLink(")
	ProvideRequireOrder(t, "HandleDeepLink", link, "if (urnet::isTeamSignInReturnUrl(url)) {", "teamSignIn_.Return(url,")
	for _, other := range []string{"sdk_.HandleDeepLink(url)"} {
		ProvideRequireOrder(t, "HandleDeepLink", link, "teamSignIn_.Return(url,", other)
	}
	source := StripComments(ReadAppSource(t, "TeamSignIn.cpp"))
	returned := DefinitionBody(t, "TeamSignIn.cpp", source, "void TeamSignIn::Return(")
	ProvideRequireOrder(t, "Return", returned, "OpenController();", "c.return_(url);")
	ProvideRequire(t, "OpenController", DefinitionBody(t, "TeamSignIn.cpp", source, "void TeamSignIn::OpenController("),
		"ReadKept()", "controller.restore(kept);")
}

// The button stands with the address and on the two pages after it, and the person's own
// ways stay beside it.
func TestTeamSignInStandsBesideTheOwnWays(t *testing.T) {
	card := StripComments(ReadAppSource(t, "TeamSignInCard.cpp"))
	render := DefinitionBody(t, "TeamSignInCard.cpp", card, "void LoginPage::RenderTeamSignIn(")
	ProvideRequire(t, "RenderTeamSignIn", render, "w_.TeamSignInInitial()", "w_.TeamSignInPassword()", "w_.TeamSignInCreate()")
	login := StripComments(ReadAppSource(t, "LoginPage.cpp"))
	started := DefinitionBody(t, "LoginPage.cpp", login, "void LoginPage::OnGetStarted(")
	ProvideRequireOrder(t, "OnGetStarted", started, "urnw::App().teamSignIn().Look(userAuth);", "Sdk().StartLogin(")
	markup := ReadAppSource(t, "MainWindow.xaml")
	ProvideRequireOrder(t, "MainWindow.xaml", markup, `x:Name="LoginErrorText"`, `x:Name="TeamSignInInitial"`)
	ProvideRequireOrder(t, "MainWindow.xaml", markup, `x:Name="PasswordError"`, `x:Name="TeamSignInPassword"`)
	ProvideRequireOrder(t, "MainWindow.xaml", markup, `x:Name="CreateError"`, `x:Name="TeamSignInCreate"`)
}

// An Owner whom the Team's provider keeps out repairs its sign-in on a page that leads
// nowhere: not into the Team, and not to another page of the app.
func TestTeamRepairLeadsNowhere(t *testing.T) {
	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	open := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OpenTeamRepair(")
	ProvideRequire(t, "OpenTeamRepair", open, "TeamRepairOverlay()",
		".follow = [](urnw::sidecar::Section, std::vector<urnw::sidecar::Route>) {}", "OpenTeamRepair();")
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/TeamRepairScreen.cpp"))
	for _, way := range []string{"context().open", "context().follow", "OpenLink(", "OpenInner("} {
		if strings.Contains(page, way) {
			t.Errorf("TeamRepairScreen.cpp leads elsewhere: %s", way)
		}
	}
	host := SdkHostSource(t)
	refused := DefinitionBody(t, "SdkHost.cpp", host, "AuthResult SdkHost::SignInRefused(")
	ProvideRequire(t, "SignInRefused", refused, "error == teamsignin::kRequired", "api().getTeamRepair()", "onTeamRepair_();")
	networks := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/TeamScreen.cpp"))
	ProvideRequire(t, "TeamScreen.cpp", networks, "if (network.can_repair)", "if (change.can_repair)", "c.repairSignIn(id);")
}

// Who is outside since a provider was removed: that there can be more is said, that nobody
// is left never is; and how long a person who was turned off keeps their access is the
// sdk's number, where the sdk says to tell it.
func TestTeamSignInLatePeopleAndDays(t *testing.T) {
	page := StripComments(ReadAppSource(t, "Sidecar/Areas/Account/TeamSignInScreen.cpp"))
	late := DefinitionBody(t, "TeamSignInScreen.cpp", page, "  void AddLate(")
	ProvideRequire(t, "AddLate", late, "if (late.empty()) return;", `if (snapshot.has_more_late) items.push_back(NoteItem("late-more", Loc("team_late_more")));`)
	ProvideRequireOrder(t, "TeamSignInScreen.cpp", page, "if (snapshot->tells_days) {",
		`SayCount("team_provider_days", snapshot->access_days, snapshot->access_days)`)
}
