// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The app closed unexpectedly, and at its next start it asks whether to send the
// report. The sdk keeps the reports, decides when to ask and sends them; the app
// leaves the record of a crash (App/CrashRecord.h, CrashHandler.cpp), hands the
// last run's files over before this run's take their place, and draws the
// question. The record's text runs on any host; the rest needs Windows, so its
// sources are read here.

func TestCrashRecord(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("crash record tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "crash-record-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "crash-record-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build crash record tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("crash record: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The earlier runs' files are taken before SdkInit points the sdk's logs at the
// log directory and before the handler empties the native record, and a start
// goes on without either.
func TestCrashFilesAreTakenBeforeThisRunWrites(t *testing.T) {
	t.Parallel()
	app := StripComments(ReadAppSource(t, "App.xaml.cpp"))
	signOutRequireInOrder(t, "App::OnLaunched",
		DefinitionBody(t, "App.xaml.cpp", app, "void App::OnLaunched(LaunchActivatedEventArgs const&) {"),
		regexp.QuoteMeta("crashReports = urnw::TakeCrashReports();"),
		`urnw::InstallCrashHandler\(urnw::LogDir\(\s*false\)\);`,
		regexp.QuoteMeta("urnw::SdkInit("),
		regexp.QuoteMeta("controller->SetCrashReports(crashReports);"),
		regexp.QuoteMeta("controller->Start();"))
	// once, by the start that shows the app
	for _, name := range []string{"main.cpp", "AppController.cpp", "MainWindow.xaml.cpp"} {
		if strings.Contains(StripComments(ReadAppSource(t, name)), "InstallCrashHandler(") {
			t.Errorf("%s installs the crash handler too: App::OnLaunched does, once", name)
		}
	}

	reports := StripComments(ReadAppSource(t, "CrashReports.cpp"))
	take := DefinitionBody(t, "CrashReports.cpp", reports, "std::shared_ptr<urnet::CrashReportStore> TakeCrashReports() {")
	signOutRequireInOrder(t, "TakeCrashReports", take,
		regexp.QuoteMeta("try {"),
		regexp.QuoteMeta("urnet::newCrashReportStore(Narrow(dir.wstring()), urnet::EventPlatformWindows)"),
		`store->takeCrashFiles\(Narrow\(LogDir\(\s*false\)\.wstring\(\)\), facts\);`,
		regexp.QuoteMeta("} catch (const std::exception& e) {"),
		regexp.QuoteMeta("return nullptr;"))
}

// Between the crash and the record nothing allocates, locks, formats or logs, and
// no file is opened: the handle is ready before.
func TestCrashHandlerIsSafeInACrashedProcess(t *testing.T) {
	t.Parallel()
	source := StripComments(ReadAppSource(t, "CrashHandler.cpp"))
	for _, function := range []string{
		"void WriteText() {",
		"void WriteFrame(std::uint64_t address) {",
		"void WriteFrames() {",
		"void Record(std::uint32_t code, const CONTEXT& context) {",
		"LONG WINAPI OnUnhandledException(EXCEPTION_POINTERS* pointers) {",
		"void OnAbort(int) {",
		"void RecordCrash(std::uint32_t code) {",
	} {
		quitForbid(t, function, DefinitionBody(t, "CrashHandler.cpp", source, function),
			"the crashed process's heap and locks may be what broke",
			"std::string", "std::wstring", "std::format", "std::vector", "std::filesystem", "std::mutex",
			"new ", "malloc", "Log", "CreateFile", "GetModuleHandle", "GetModuleFileName", "LoadLibrary",
			"FlushFileBuffers", "MessageBox")
	}
	// the head goes out before the stack is walked, and once
	signOutRequireInOrder(t, "Record",
		DefinitionBody(t, "CrashHandler.cpp", source, "void Record(std::uint32_t code, const CONTEXT& context) {"),
		regexp.QuoteMeta("if (!g_armed.exchange(false, std::memory_order_acq_rel)) return;"),
		regexp.QuoteMeta("crash::AppendHead("),
		regexp.QuoteMeta("WriteText();"),
		regexp.QuoteMeta("__try {"),
		regexp.QuoteMeta("WriteFrames();"),
		regexp.QuoteMeta("} __except (EXCEPTION_EXECUTE_HANDLER) {"))
	// what ended the app before still ends it
	ProvideRequire(t, "OnUnhandledException",
		DefinitionBody(t, "CrashHandler.cpp", source, "LONG WINAPI OnUnhandledException(EXCEPTION_POINTERS* pointers) {"),
		"return g_previousFilter != nullptr ? g_previousFilter(pointers) : EXCEPTION_CONTINUE_SEARCH;")
	signOutRequireInOrder(t, "InstallCrashHandler",
		DefinitionBody(t, "CrashHandler.cpp", source, "void InstallCrashHandler(const std::filesystem::path& logDir) {"),
		regexp.QuoteMeta("logDir / crash::kPendingFileName;"),
		regexp.QuoteMeta("::CreateFileW("),
		regexp.QuoteMeta("FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE"),
		regexp.QuoteMeta("::SetThreadStackGuarantee("),
		regexp.QuoteMeta("g_armed.store(true, std::memory_order_release);"),
		regexp.QuoteMeta("::SetUnhandledExceptionFilter(&OnUnhandledException);"),
		regexp.QuoteMeta("std::signal(SIGABRT, &OnAbort);"))

	// XAML ends an exception by a fail-fast, past the filter: its handler records
	// before anything else can go wrong
	app := StripComments(ReadAppSource(t, "App.xaml.cpp"))
	signOutRequireInOrder(t, "App's UnhandledException handler",
		handlerSource(t, "App.xaml.cpp", app, "UnhandledException("),
		regexp.QuoteMeta("urnw::RecordCrash("),
		regexp.QuoteMeta("urnw::LogError("),
		regexp.QuoteMeta("urnw::FailVisible("))
	// an app that was asked to end does not close unexpectedly
	signOutRequireInOrder(t, "AppController::Shutdown",
		DefinitionBody(t, "AppController.cpp", appControllerSource(t), "void AppController::Shutdown(lifetime::Ending ending) {"),
		regexp.QuoteMeta("BeginExiting();"),
		regexp.QuoteMeta("DisarmCrashHandler();"),
		regexp.QuoteMeta("updates_.Stop();"),
		regexp.QuoteMeta("if (crashReports_) crashReports_->Close();"),
		regexp.QuoteMeta("window_.Close();"))
	ProvideRequire(t, "App.vcxproj", ReadAppSource(t, "App.vcxproj"),
		`<ClCompile Include="CrashHandler.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader></ClCompile>`,
		`<ClCompile Include="CrashReports.cpp" />`)
}

// The question comes once the first screen shows, signed in or not, and only
// while the sdk's controller asks. Send is the one way to send: Escape, a click
// outside and the other button are Don't send. A dialog that never opened, or that
// a hide to the tray took away, answers nothing: the question comes again.
func TestCrashQuestion(t *testing.T) {
	t.Parallel()
	controller := appControllerSource(t)
	observe := DefinitionBody(t, "AppController.cpp", controller, "void AppController::ObserveCrashQuestion() {")
	signOutRequireInOrder(t, "AppController::ObserveCrashQuestion", observe,
		regexp.QuoteMeta("if (!crashReports_ || !windowVisible_ || !window_) return;"),
		regexp.QuoteMeta("OnUi([this] {"),
		regexp.QuoteMeta("crashReports_->Follow(sdk_.api());"),
		regexp.QuoteMeta("self->OfferCrashQuestion();"))
	quitForbid(t, "AppController::ObserveCrashQuestion", observe,
		"the sdk waits for a session itself", "IsLoggedIn(", "authState_")
	// ahead of the welcome back, at a presentation and at an auth push
	for _, function := range []string{
		"void AppController::ReconcileWindowPresentation() {",
		"void AppController::OnAuthState(",
	} {
		signOutRequireInOrder(t, function, DefinitionBody(t, "AppController.cpp", controller, function),
			regexp.QuoteMeta("ObserveCrashQuestion();"),
			regexp.QuoteMeta("ObserveWelcomeBack();"))
	}

	reports := StripComments(ReadAppSource(t, "CrashReports.cpp"))
	signOutRequireInOrder(t, "CrashReportPrompt::Follow",
		DefinitionBody(t, "CrashReports.cpp", reports, "void CrashReportPrompt::Follow(urnet::Api const& api) {"),
		regexp.QuoteMeta("if (!store_ || api.handle() == api_) return;"),
		regexp.QuoteMeta("Close();"),
		regexp.QuoteMeta("api.openCrashReportViewController(*store_);"),
		regexp.QuoteMeta("vc.addCrashReportListener("),
		regexp.QuoteMeta("vc.start();"))
	quitForbid(t, "CrashReportPrompt::Close",
		DefinitionBody(t, "CrashReports.cpp", reports, "void CrashReportPrompt::Close() {"),
		"a close is no answer: the next start asks again", "send()", "dontSend()")

	window := StripComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	signOutRequireInOrder(t, "MainWindow::OfferCrashQuestion",
		DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::OfferCrashQuestion() {"),
		regexp.QuoteMeta("reports->Asks();"),
		regexp.QuoteMeta("if (!asks) {"),
		regexp.QuoteMeta("crashQuestionWithdrawn_ = true;"),
		regexp.QuoteMeta("crashQuestion_.Hide();"),
		regexp.QuoteMeta("if (sheetOpen_ ||"),
		regexp.QuoteMeta("crashQuestionRetry_.Start();"),
		regexp.QuoteMeta("ShowCrashQuestion();"))
	show := DefinitionBody(t, "MainWindow.xaml.cpp", window, "winrt::fire_and_forget MainWindow::ShowCrashQuestion() {")
	quitForbid(t, "MainWindow::ShowCrashQuestion", show,
		"it comes up by itself, and Enter in whatever the user was typing must not send", "DefaultButton(")
	signOutRequireInOrder(t, "MainWindow::ShowCrashQuestion", show,
		regexp.QuoteMeta("if (sheetOpen_) co_return;"),
		regexp.QuoteMeta("bool send = false;"),
		regexp.QuoteMeta(`Loc("crash_report_prompt");`),
		regexp.QuoteMeta("urnw::rows::MakeSheet("),
		regexp.QuoteMeta(`dialog.PrimaryButtonText(Loc("send"));`),
		regexp.QuoteMeta(`dialog.CloseButtonText(Loc("dont_send"));`),
		regexp.QuoteMeta("send = co_await dialog.ShowAsync() == ContentDialogResult::Primary;"),
		regexp.QuoteMeta("self->sheetOpen_ = false;"),
		regexp.QuoteMeta("if (!opened || self->crashQuestionWithdrawn_ || !reports) co_return;"),
		regexp.QuoteMeta("reports->Send();"),
		regexp.QuoteMeta("reports->DontSend();"))
	signOutRequireInOrder(t, "MainWindow::CloseSheetsForHide",
		DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::CloseSheetsForHide() {"),
		regexp.QuoteMeta("if (crashQuestion_) crashQuestionWithdrawn_ = true;"),
		regexp.QuoteMeta("dialog.Hide();"))
}
