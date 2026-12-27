// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// Compile and execute the balance read gate (App/BalanceReadGate.h; monitor
// alert 213, found on linux): a read whose answer never comes back is given
// up as failed at its 20 s deadline and the next read may start, a late
// balance lands only when it is newer than any applied, a late failure is
// dropped, and a new session forgets the reads before.
func TestBalanceReadGate(t *testing.T) {
	t.Parallel()
	runAppToolTests(t, "balance-read-gate-tests")
}

// Compile and execute the plan card's and the figures' view of the sdk's
// decision (App/PlanView.h): an unknown plan is never Free (support inbox
// 4074), and the balance figures show Loading or the failure until a snapshot
// has landed, never "0 B", with Try again for a failed read (monitor alert
// 213).
func TestPlanView(t *testing.T) {
	t.Parallel()
	runAppToolTests(t, "plan-view-tests")
}

// The store reads the balance through the gate: one read at a time, a
// deadline armed with each read that fails it as an error answer does, the
// answer judged by the gate, and a new session resetting it. The flag that the
// answer alone cleared, which a lost answer or a TryEnqueue that did not queue
// left set for the session, is gone.
func TestBalanceStoreReadsThroughTheGateWithADeadline(t *testing.T) {
	store := stripLineComments(ReadAppSource(t, "SubscriptionBalance.cpp"))
	if strings.Contains(store, "loading_") {
		t.Errorf("SubscriptionBalance.cpp: the balance read is still marked by a flag only its answer clears")
	}
	body := func(signature string) string {
		return DefinitionBody(t, "SubscriptionBalance.cpp", store, signature)
	}
	requireBalanceReadOrder(t, "SubscriptionBalanceStore::Initialize", body("void SubscriptionBalanceStore::Initialize("),
		"readDeadlineTimer_ = queue_.CreateTimer();",
		"readDeadlineTimer_.Interval(std::chrono::milliseconds(kBalanceReadDeadlineMillis));",
		"readDeadlineTimer_.IsRepeating(false);",
		"ExpireRead(readDeadlineRead_);")
	requireBalanceReadOrder(t, "SubscriptionBalanceStore::Fetch", body("void SubscriptionBalanceStore::Fetch()"),
		"if (!sdk_.IsLoggedIn()) return;",
		"const uint64_t read = readGate_.Begin();",
		"if (read == 0) return;",
		"readDeadlineRead_ = read;",
		"readDeadlineTimer_.Stop();",
		"readDeadlineTimer_.Start();",
		"subscriptionBalanceForStorefront(",
		"if (generation != generation_) return;",
		"const bool ok = !err && result;",
		"const BalanceReadGate::Answer answer = readGate_.Answered(read, ok);",
		"if (!readGate_.InFlight() && readDeadlineTimer_) readDeadlineTimer_.Stop();",
		"if (answer == BalanceReadGate::Answer::Drop) return;",
		"if (!ok) {",
		"NoteReadFailed();",
		"Settle();",
		"Apply(*result);",
		"Settle();")
	requireBalanceReadOrder(t, "SubscriptionBalanceStore::ExpireRead", body("void SubscriptionBalanceStore::ExpireRead(uint64_t read)"),
		"if (!readGate_.Expire(read)) return;",
		"balance: fetch failed: no answer after",
		"NoteReadFailed();",
		"Settle();")
	requireBalanceReadOrder(t, "SubscriptionBalanceStore::NoteReadFailed", body("void SubscriptionBalanceStore::NoteReadFailed()"),
		"proTracker_.balanceFailed();",
		"if (SyncPlan()) Publish();")
	requireBalanceReadOrder(t, "SubscriptionBalanceStore::SyncPlan", body("bool SubscriptionBalanceStore::SyncPlan()"),
		"const bool lastReadFailed = proTracker_.getLastReadFailed();",
		"snapshot_.lastReadFailed != lastReadFailed;",
		"snapshot_.lastReadFailed = lastReadFailed;")
	for _, signature := range []string{"void SubscriptionBalanceStore::Start()", "void SubscriptionBalanceStore::Stop()"} {
		requireBalanceReadOrder(t, signature, body(signature),
			"++generation_;", "readGate_.Reset();", "if (readDeadlineTimer_) readDeadlineTimer_.Stop();")
	}
	requireBalanceReadOrder(t, "~SubscriptionBalanceStore", body("SubscriptionBalanceStore::~SubscriptionBalanceStore()"),
		"if (readDeadlineTimer_) readDeadlineTimer_.Stop();")
}

// The Account figures (Daily Data Balance, Used, Pending, Available) and the
// onboarding page's daily balance show their state until a snapshot has
// landed, never "0 B", and the plan value's Try again also shows for the
// figures' failure (a Pro claim's or a guest's plan shows none).
func TestBalanceFiguresWaitForTheirSnapshot(t *testing.T) {
	window := stripLineComments(ReadAppSource(t, "MainWindow.xaml.cpp"))
	figure := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void ApplyBalanceFigure(")
	requireBalanceReadOrder(t, "ApplyBalanceFigure", figure,
		"case urnw::planview::FigureView::Figure:",
		"FormatByteCountCompact(byteCount)",
		"value.ClearValue(TextBlock::ForegroundProperty());",
		"case urnw::planview::FigureView::Loading:",
		"urnw::rows::FieldState::Loading",
		"case urnw::planview::FigureView::Failed:",
		"urnw::rows::FieldState::Failed",
		"case urnw::planview::FigureView::NoSession:",
		"urnw::rows::FieldState::NoSession")
	apply := DefinitionBody(t, "MainWindow.xaml.cpp", window, "void MainWindow::ApplyBalance()")
	requireBalanceReadOrder(t, "MainWindow::ApplyBalance", apply,
		"urnw::planview::FigureFor(balance_.loaded, balance_.lastReadFailed, Sdk().IsLoggedIn());",
		"urnw::planview::OffersBalanceRetry(planView, figureView, balance_.guest)",
		"ApplyBalanceFigure(AccountDailyValue(), figureView, balance_.startBalanceByteCount);",
		"ApplyBalanceFigure(AccountUsedValue(), figureView, balance_.usedByteCount);",
		"ApplyBalanceFigure(AccountPendingValue(), figureView, balance_.pendingByteCount);",
		"ApplyBalanceFigure(AccountAvailableValue(), figureView, balance_.availableByteCount);")
	if strings.Contains(apply, "FormatByteCountCompact(balance_.") {
		t.Errorf("MainWindow::ApplyBalance: prints a balance figure whatever the snapshot")
	}
	if strings.Contains(apply, "OffersRetry(planView, balance_.guest)") {
		t.Errorf("MainWindow::ApplyBalance: Try again follows the plan alone, not the figures")
	}

	onboarding := stripLineComments(ReadAppSource(t, "Onboarding.cpp"))
	bandwidth := DefinitionBody(t, "Onboarding.cpp", onboarding, "void Onboarding::ApplyBandwidth()")
	requireBalanceReadOrder(t, "Onboarding::ApplyBandwidth", bandwidth,
		"planview::FigureFor(balance_.loaded, balance_.lastReadFailed, Sdk().IsLoggedIn())",
		"case planview::FigureView::Figure:",
		"FormatByteCountCompact(balance_.startBalanceByteCount)",
		"case planview::FigureView::Loading:",
		"case planview::FigureView::Failed:",
		"case planview::FigureView::NoSession:")
	if strings.Contains(bandwidth, "dailyValue_.Text(") {
		t.Errorf("Onboarding::ApplyBandwidth: prints the daily balance whatever the snapshot")
	}
}

// Builds app/tools/<name>.cpp against the app's headers and runs it with
// `arguments`.
func runAppToolTests(t *testing.T, name string, arguments ...string) {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal(name, " requires a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), name)
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", name+".cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build %s: %v\n%s", name, err, output)
	}
	if output, err := exec.Command(program, arguments...).CombinedOutput(); err != nil {
		t.Fatalf("%s: %v\n%s", name, err, output)
	} else {
		t.Logf("%s", output)
	}
}

// Each needle occurs in `code` after the one before it.
func requireBalanceReadOrder(t *testing.T, what, code string, needles ...string) {
	t.Helper()
	from := 0
	for _, needle := range needles {
		at := strings.Index(code[from:], needle)
		if at < 0 {
			t.Errorf("%s: missing, or out of order: %s", what, needle)
			return
		}
		from += at + len(needle)
	}
}
