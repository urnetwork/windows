// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// A paid epoch with a share under 0.01% reads "<0.01%" and its SN25α in the
// epoch history, never 0 or "-" (support inbox 10855). The server rounds a
// settlement v2 epoch's share down to whole basis points, so a network with
// under 0.01% of an epoch has share_bps 0 beside its amount_rao. The history
// read "0.00%" and "-" for its SN25α (a v2 epoch has no v1 claim, and the
// epoch read dropped amount_rao), so a paid epoch read as unpaid. The rules
// are the sdk's (FormatEpochShare, and FormatAlpha, which never reads a
// nonzero amount as zero), with their tests there; the page draws them.

// The epoch read keeps each epoch's amount, and the share is the sdk's
// FormatEpochShare of the share and the amount.
func TestEpochTinyShareHistoryFormatsTheShareWithTheEpochsAmount(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "EarningsSheets.cpp"))
	if !strings.Contains(sheets, "return urnw::Widen(urnet::formatEpochShare(shareBps, amountRao));") {
		t.Error("EarningsSheets.cpp does not format an epoch's share with the sdk's formatEpochShare")
	}
	page := StripComments(ReadAppSource(t, "WalletPage.cpp"))
	if !strings.Contains(functionBody(page, "void WalletPage::LoadEpochs("), "row.amountRao = e.amount_rao;") {
		t.Error("WalletPage::LoadEpochs drops amount_rao, so a share under 0.01% reads as 0")
	}
	history := functionBody(page, "void WalletPage::RebuildHistory(")
	if !strings.Contains(history, "row.cells[3].Text(hstring{FormatEpochShareValue(epoch.shareBps, epoch.amountRao)});") {
		t.Error("the history's share cell does not format the share with the epoch's amount")
	}
	if strings.Contains(page, "FormatShareBpsValue(") {
		t.Error("WalletPage.cpp still formats an epoch's share from its basis points alone")
	}
}

// An epoch without a v1 claim shows its settlement v2 amount, and "-" only
// when it has none.
func TestEpochTinyShareHistoryShowsAV2EpochsAmountWithoutAClaim(t *testing.T) {
	history := functionBody(StripComments(ReadAppSource(t, "WalletPage.cpp")), "void WalletPage::RebuildHistory(")
	amount := strings.Index(history, "} else if (0 < epoch.amountRao) {")
	figure := strings.Index(history, "row.cells[4].Text(hstring{FormatAlphaRao(epoch.amountRao)});")
	dash := strings.Index(history, `row.cells[4].Text(L"-");`)
	if amount < 0 || figure < amount || dash < figure {
		t.Error("the history shows no SN25α for a settlement v2 epoch, which has no v1 claim")
	}
}
