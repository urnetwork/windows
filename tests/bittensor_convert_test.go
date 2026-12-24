// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// Convert to TAO on Windows: the C++ spec of what the sheet decides
// (App/BittensorConvertPresentation.h, tools/bittensor-convert-tests.cpp), with
// a negative control for each decision it pins; and the WinUI half read on its
// source: one confirmation sends once, over figures that were read, and the
// controller lives as long as the sheet.

const bittensorConvertHeader = "BittensorConvertPresentation.h"

func TestBittensorConvertPresentation(t *testing.T) {
	t.Parallel()
	runOneTapSpec(t, BuildOneTapTests(t, "bittensor-convert-tests", bittensorConvertHeader, nil))
}

func TestBittensorConvertPresentationCatchesEachRegression(t *testing.T) {
	t.Parallel()
	requireOneTapControls(t, "bittensor-convert-tests", bittensorConvertHeader, []oneTapControl{
		{"a limit without its amount is drawn",
			"case Arg::Error: there = !snapshot.errorText.empty(); break;", "case Arg::Error: break;",
			"without its value: bittensor_convert_error_amount_low"},
		{"an unknown action confirms",
			"  if (action == kActionDone) return Action::Done;\n  return Action::None;",
			"  if (action == kActionDone) return Action::Done;\n  return Action::Confirm;",
			"anything else"},
		{"a lower price is confirmed unread",
			"drawn.minimumText == now.minimumText && ", "",
			"a figure changed after it was read"},
		{"a second click sends again",
			"now.actionEnabled && !now.busy &&", "now.actionEnabled &&",
			"it is being sent already"},
		{"an estimate on its way is no row",
			"return snapshot.estimating ? Figure::Placeholder : Figure::Hidden;", "(void)snapshot; return Figure::Hidden;",
			"a new estimate"},
		{"an echo replaces the typing",
			"    if (generation_ && *generation_ == snapshot.amountGeneration) return std::nullopt;\n", "",
			"an echo of the text before never comes back"},
		{"the sheet's own write is told as an edit",
			"    known_ = snapshot.amountText;\n    return known_;", "    return snapshot.amountText;",
			"the sheet's own write is no edit"},
	})
}

func TestBittensorConvertSheetSendsOnce(t *testing.T) {
	sheet := StripComments(ReadAppSource(t, "BittensorConvertSheet.cpp"))
	action := bittensorKeyBody(t, "BittensorConvertSheet.cpp", sheet, "void BittensorConvertSheet::OnAction(")
	requireBittensorKeyOrder(t, "BittensorConvertSheet::OnAction", action,
		"case btconvert::Action::Confirm: {", "field_.Typed(", "controller_->setAmount(*text);", "break;",
		"!btconvert::ConfirmsDrawn(snapshot_, btconvert::From(*now))", "break;",
		"action_.button.IsEnabled(false);", "controller_->confirm();")
	if strings.Count(sheet, "->confirm();") != 1 {
		t.Error("BittensorConvertSheet.cpp confirms in more than one place")
	}
	// the field is written from the sdk's own amount only
	if strings.Count(sheet, "amountBox_.Text(H(") != 1 ||
		!strings.Contains(sheet, "if (const auto text = field_.Read(now)) amountBox_.Text(H(*text));") {
		t.Error("BittensorConvertSheet.cpp writes the amount field past AmountField")
	}
	// the listener's subscription goes before the controller
	requireBittensorKeyOrder(t, "BittensorConvertSheet::CloseController",
		bittensorKeyBody(t, "BittensorConvertSheet.cpp", sheet, "void BittensorConvertSheet::CloseController("),
		"SetBittensorConvertListener(nullptr);", "sub_.reset();", "controller_->close();")
	requireBittensorKey(t, "BittensorConvertSheet::Build", bittensorKeyBody(t, "BittensorConvertSheet.cpp", sheet, "void BittensorConvertSheet::Build("),
		"self->CloseController();")
	// the card offers it only where the sdk does
	views := bittensorKeySources(t)["BittensorKeyViews.cpp"]
	requireBittensorKey(t, "btkeyviews::DrawCard", bittensorKeyBody(t, "BittensorKeyViews.cpp", views, "void DrawCard("),
		`if (card.offers_convert) add(Link(Loc("bittensor_convert_action"), true, actions.convert));`)
	if strings.Count(views, "actions.convert)") != 1 {
		t.Error("BittensorKeyViews.cpp links to the conversion past the sdk's offer")
	}
}
