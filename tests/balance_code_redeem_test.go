// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// Compile and execute the redeem sheet's answer spec (App/BalanceCodeRedeem.h),
// and check the sheet redeems through the sdk's flow
// (urnet::Api::redeemBalanceCodeAndClassify: the redeem, the network's
// redeemed-code list when it did not credit, and the classification) instead
// of running its own (owner 2026-12-08: "Fix now, through the SDK"). Its own
// flow read the list, matched the code with a port of Go's unicode tables and
// read the server's "already redeemed" words; all of that is the sdk's now.
func TestBalanceCodeRedeem(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("balance code redeem tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	program := filepath.Join(t.TempDir(), "balance-code-redeem-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(root, "app", "src", "App"),
		filepath.Join(root, "app", "tools", "balance-code-redeem-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build balance code redeem tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("balance code redeem: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}

	source, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "BalanceSheets.cpp"))
	if err != nil {
		t.Fatal(err)
	}
	sheet := string(source)
	if n := strings.Count(sheet, "sdk_.api().redeemBalanceCodeAndClassify("); n != 1 {
		t.Errorf("BalanceSheets.cpp: want 1 sdk_.api().redeemBalanceCodeAndClassify call, got %d", n)
	}
	for _, want := range []string{
		"BalanceCodeRedeemNoticeFor(classification ? classification->outcome : std::string());",
		`Loc("balance_code_already_redeemed_message")`,
		`Loc("balance_code_transport_error")`,
		"urnet::isBalanceCodeFormatValid(",
		"urnet::BalanceCodeLength",
	} {
		if !strings.Contains(sheet, want) {
			t.Errorf("BalanceSheets.cpp: missing %s", want)
		}
	}
	// the sheet no longer runs its own flow, decides from the raw answer or
	// keeps a hardcoded length
	for _, unwanted := range []string{
		"urnet::classifyBalanceCodeRedeem(",
		"sdk_.api().redeemBalanceCode(",
		"getNetworkRedeemedBalanceCodes(",
		"RedeemedCodeKind(",
		"RefusalSaysAlreadyRedeemed(",
		"BalanceCodeRedeemNoticeAfterList(",
		"kBalanceCodeLength",
		"result->transfer_balance.has_value()",
	} {
		if strings.Contains(sheet, unwanted) {
			t.Errorf("BalanceSheets.cpp: still has %s", unwanted)
		}
	}
	// and no source keeps a port of the sdk's normalization or of its rules
	for name, code := range authLinkSourceFiles(t) {
		for _, unwanted := range []string{
			"NormalizeBalanceCode(", "NextCodePoint(", "RefusalSaysAlreadyRedeemed(",
			"BalanceCodeRedeemNoticeAfterList(", "BalanceCodeRedeemNeedsCodeList(",
		} {
			if strings.Contains(code, unwanted) {
				t.Errorf("%s: still has %s", name, unwanted)
			}
		}
	}
}

// A redeem is committed when the server answers: a data code's data is on the
// balance, and a gift code's year of Pro is granted before the answer. The
// redeem owner must read the balance once, which shows either (the plan flips
// to Pro on that read), and never start the Pro confirmation poll, which waits
// for a payment there is none of (the plan ring spins and the
// insufficient-balance notice is held back for 2 minutes, then the poll records
// a timed-out purchase).
func TestBalanceCodeRedeemReadsTheBalanceOnce(t *testing.T) {
	root := RepositoryRoot(t)
	source, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "MainWindow.xaml.cpp"))
	if err != nil {
		t.Fatal(err)
	}
	window := string(source)
	start := strings.Index(window, "winrt::fire_and_forget MainWindow::ShowRedeemSheet()")
	if start < 0 {
		t.Fatal("MainWindow.xaml.cpp: no ShowRedeemSheet")
	}
	end := strings.Index(window[start:], "\n}\n")
	if end < 0 {
		t.Fatal("MainWindow.xaml.cpp: ShowRedeemSheet has no end")
	}
	showRedeemSheet := window[start : start+end]
	if strings.Contains(showRedeemSheet, "StartConfirmationPolling(") {
		t.Errorf("ShowRedeemSheet: a redeemed data code starts the Pro confirmation poll")
	}
	if !strings.Contains(showRedeemSheet, "balance().Refresh()") {
		t.Errorf("ShowRedeemSheet: a redeemed code does not read the balance")
	}
}

// A gift code grants a year of Pro and a 0-byte transfer balance. The redeem
// sheet confirms the sdk's redeemed outcome with a pro as "A year of Pro is
// yours." or, for a year queued after a paid Pro period, the day it starts in
// the user's locale. A gift this network already holds, which the sdk finds
// in its redeemed-code list after a lost or refused answer, has the year the
// list gives, and confirms the same way. The field leaves room for a code in
// groups of four, as a card prints it. The redeemed-code list shows a gift as
// "A year of Pro", never "+0 B".
func TestBalanceCodeRedeemShowsAGiftsYearOfPro(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "BalanceSheets.cpp"))
	inOrder := func(name, code string, wants ...string) {
		t.Helper()
		at := 0
		for _, want := range wants {
			next := strings.Index(code[at:], want)
			if next < 0 {
				t.Errorf("%s: missing, or out of order: %s", name, want)
				return
			}
			at += next + len(want)
		}
	}
	inOrder("GiftRedeemedText", DefinitionBody(t, "BalanceSheets.cpp", sheets, "hstring GiftRedeemedText("),
		"const bool queued = pro.queued;",
		"LocalDateText(*pro.start_time)",
		"ShowsQueuedGiftLine(queued, !date.empty())",
		`Format("gift_pro_redeemed_queued", date)`,
		`Loc("gift_pro_redeemed")`)
	inOrder("LocalDateText", DefinitionBody(t, "BalanceSheets.cpp", sheets, "std::wstring LocalDateText("),
		"cryptopay::ParseRfc3339(rfc3339)", `DateTimeFormatter formatter(L"shortdate")`)
	inOrder("RedeemCodeSheet::Submit", DefinitionBody(t, "BalanceSheets.cpp", sheets, "void RedeemCodeSheet::Submit("),
		"sdk_.api().redeemBalanceCodeAndClassify(",
		"if (auto self = weak.lock()) self->ApplyResult(classification);")
	inOrder("RedeemCodeSheet::ApplyResult", DefinitionBody(t, "BalanceSheets.cpp", sheets, "void RedeemCodeSheet::ApplyResult("),
		"BalanceCodeRedeemNoticeFor(classification ? classification->outcome : std::string());",
		"if (notice == BalanceCodeRedeemNotice::Redeemed) {",
		"if (classification->pro) {",
		"GiftRedeemedText(*classification->pro)",
		`successAmountText_.Text(H("+" + FormatByteCountCompact(classification->added_byte_count)));`,
		"if (onRedeemed_) onRedeemed_(")
	for _, want := range []string{
		"static_assert(std::string_view(urnet::BalanceCodeKindProGift) == kBalanceCodeKindProGift);",
		"codeBox_.MaxLength(static_cast<int32_t>(2 * urnet::BalanceCodeLength));",
	} {
		if !strings.Contains(sheets, want) {
			t.Errorf("BalanceSheets.cpp: missing %s", want)
		}
	}

	account := StripComments(ReadAppSource(t, "AccountPage.cpp"))
	render := DefinitionBody(t, "AccountPage.cpp", account, "void AccountPage::RenderBalanceCodes(")
	for _, want := range []string{"IsProGiftCode(code.kind)", `? Loc("balance_code_pro_year")`,
		`: H("+" + urnw::FormatByteCountCompact(code.balance_byte_count))`} {
		if !strings.Contains(render, want) {
			t.Errorf("AccountPage::RenderBalanceCodes: missing %s", want)
		}
	}
}

// A discounted gift pack's year refused on the account that bought it, or on
// an account that got the welcome offer (owner 2026-11-30: "No self-redeem of
// discounted gifts"): the sdk's own outcomes, asserted to be the ones
// BalanceCodeRedeem.h reads, each with its own line in the sheet, never the
// invalid-code line or the server's words. Both lines are in the neutral
// catalog and tagged windows.
func TestBalanceCodeRedeemWordsTheDiscountedGiftRefusals(t *testing.T) {
	sheets := cryptoPayCode(ReadAppSource(t, "BalanceSheets.cpp"))
	for _, want := range []string{
		"static_assert(std::string_view(urnet::BalanceCodeRedeemOutcomeOwnGift)==kBalanceCodeRedeemOutcomeOwnGift);",
		"static_assert(std::string_view(urnet::BalanceCodeRedeemOutcomeWelcomeOffer)==kBalanceCodeRedeemOutcomeWelcomeOffer);",
	} {
		if !strings.Contains(sheets, want) {
			t.Errorf("BalanceSheets.cpp: missing %s", want)
		}
	}
	apply := cryptoPayCode(DefinitionBody(t, "BalanceSheets.cpp", StripComments(ReadAppSource(t, "BalanceSheets.cpp")),
		"void RedeemCodeSheet::ApplyResult("))
	for _, want := range []string{
		`caseBalanceCodeRedeemNotice::OwnGift:errorText_.Text(Loc("gift_redeem_error_own_gift"));break;`,
		`caseBalanceCodeRedeemNotice::WelcomeOffer:errorText_.Text(Loc("gift_redeem_error_welcome_offer"));break;`,
	} {
		if !strings.Contains(apply, want) {
			t.Errorf("RedeemCodeSheet::ApplyResult: missing %s", want)
		}
	}

	root := RepositoryRoot(t)
	tagged, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "Strings", "windows-keys.txt"))
	if err != nil {
		t.Fatal(err)
	}
	taggedKeys := readCatalogTaggedKeys(string(tagged))
	for _, key := range []string{"gift_redeem_error_own_gift", "gift_redeem_error_welcome_offer"} {
		if ReswValue(t, root, "en", key) == "" {
			t.Errorf("en/Resources.resw has no %s", key)
		}
		if !taggedKeys[key] {
			t.Errorf("%s is not tagged windows", key)
		}
	}
}

// Every outcome is worded from the sdk's kind, in the reader's language: a
// code another network redeemed (redeemed_elsewhere, in practice a gift
// someone else used) has its own line (balance_code_redeemed_elsewhere_message)
// instead of the already-redeemed line, which says the data is on the
// balance; and an invalid code is invalid_balance_code, never the server's
// English words (the classification's refusal_message), which the sheet
// showed before. Both lines are in the neutral catalog and tagged windows.
func TestBalanceCodeRedeemWordsEveryOutcomeItself(t *testing.T) {
	source := ReadAppSource(t, "BalanceSheets.cpp")
	sheets := cryptoPayCode(source)
	if want := "static_assert(std::string_view(urnet::BalanceCodeRedeemOutcomeRedeemedElsewhere)==kBalanceCodeRedeemOutcomeRedeemedElsewhere);"; !strings.Contains(sheets, want) {
		t.Errorf("BalanceSheets.cpp: missing %s", want)
	}
	apply := cryptoPayCode(DefinitionBody(t, "BalanceSheets.cpp", StripComments(source), "void RedeemCodeSheet::ApplyResult("))
	for _, want := range []string{
		`caseBalanceCodeRedeemNotice::RedeemedElsewhere:errorText_.Text(Loc("balance_code_redeemed_elsewhere_message"));break;`,
		`caseBalanceCodeRedeemNotice::Invalid:errorText_.Text(Loc("invalid_balance_code"));break;`,
	} {
		if !strings.Contains(apply, want) {
			t.Errorf("RedeemCodeSheet::ApplyResult: missing %s", want)
		}
	}
	if strings.Contains(StripComments(source), "refusal_message") {
		t.Error("BalanceSheets.cpp shows the server's words for a refused code")
	}

	root := RepositoryRoot(t)
	tagged, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "Strings", "windows-keys.txt"))
	if err != nil {
		t.Fatal(err)
	}
	taggedKeys := readCatalogTaggedKeys(string(tagged))
	for _, key := range []string{"balance_code_redeemed_elsewhere_message", "invalid_balance_code"} {
		if ReswValue(t, root, "en", key) == "" {
			t.Errorf("en/Resources.resw has no %s", key)
		}
		if !taggedKeys[key] {
			t.Errorf("%s is not tagged windows", key)
		}
	}
}
