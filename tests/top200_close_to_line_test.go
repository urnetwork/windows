// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The Top 200 line (owner, 2026-12-08: "Fix now, through the SDK"): one
// close-to-line rule (sdk SnTopCloseToLine: the borderline label, or an
// estimate within 20% of the line either way) and one Earnings tile (sdk
// SnTopTile: kind, action, close to the line), both decided in the sdk as it
// decodes GET /sn/top and /sn/top/me, with their tests in the sdk. Windows
// kept the rule itself (CloseToLine over kNearLine), decided the tile from the
// row, warned a claimed tile for any margin under 20% whatever its label, and
// had no "close to the line" line on the claim flow. A claimed tile's warning
// that its spot is at risk is the sdk's too (SnTopTile.DemotionWarning: close
// to the line, or 20% or more below it; owner, 2026-12-08: "Show the
// warning"): Windows reckoned it from the margin (kNearLine). The header's
// decisions run in tools/protocol-board-tests.cpp; this reads the wiring.
func TestTop200CloseToLineIsTheSdks(t *testing.T) {
	header := stripComments(readAppSource(t, "ProtocolBoardPresentation.h"))
	for _, want := range []string{
		// read off the sdk's answers
		"out.closeToLine = ValueOr<bool>(r.close_to_line, false);",
		"if (const auto* tile = read::Pointer(result->tile)) read.tile = read::TileFrom(*tile);",
		// the board's claim prompt
		`if (row.closeToLine) prompt.borderline = text.localized("leaderboard_protocol_claim_borderline");`,
		// the tile
		"const SdkTile& sdk = me->tile;",
		"if (sdk.kind == TileKind::None) return tile;",
		"tile.body = sdk.kind == TileKind::Claimed ? TileBody::Claimed : TileBody::Claimable;",
		`if (sdk.closeToLine) tile.nearLine = text.localized("leaderboard_protocol_claim_borderline");`,
		"out.demotionWarning = ValueOr<bool>(t.demotion_warning, false);",
		`if (sdk.demotionWarning) tile.nearLine = text.localized("top200_demotion_warning");`,
	} {
		if !strings.Contains(header, want) {
			t.Errorf("ProtocolBoardPresentation.h does not draw the sdk's answer: %s", want)
		}
	}
	for _, gone := range []string{"inline bool CloseToLine(", "kNearLine", "row.margin <= -", "row.margin < "} {
		if strings.Contains(header, gone) {
			t.Errorf("ProtocolBoardPresentation.h keeps its own close-to-the-line rule: %s", gone)
		}
	}
	wallet := stripComments(readAppSource(t, "WalletPage.cpp"))
	if !strings.Contains(wallet, "kit::SetTextOrCollapse(w_.Top200Warning(), H(tile.nearLine));") {
		t.Error("WalletPage.cpp does not show the tile's close-to-the-line words")
	}
}
