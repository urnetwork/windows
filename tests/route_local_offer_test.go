// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// "Route locally" on the split rules activity is the sdk's offer (owner,
// 2026-12-08: "Fix now, through the SDK"), read from StatsSheets.cpp,
// SdkHost.cpp and SdkHost.h with their comments stripped:
//   - a row draws the sdk's reading of its action, BlockActionItem's
//     safetyRule and offersRouteLocal, which PublishBlockActions maps from the
//     BlockActionViewController rows' SafetyRule and OffersRouteLocal fields;
//   - the app keeps no rule of its own. BlockActionReason.h offered "Route
//     locally" for an overridable reason with no override, without checking
//     block, so with the kill switch off (the default) it offered to route
//     locally traffic that was routed locally already. It also re-implemented
//     the sdk's IsSecurity and RouteLocalOverridable, which do not cross the
//     c abi.

func TestSplitRulesActivityDrawsTheSdksRouteLocalOffer(t *testing.T) {
	sheets := stripComments(readAppSource(t, "StatsSheets.cpp"))
	render := definitionBody(t, "StatsSheets.cpp", sheets, "void SplitRulesSheet::RenderActivity()")
	if !strings.Contains(render, "if (action.offersRouteLocal)") {
		t.Error("RenderActivity does not offer Route locally by the sdk's reading (action.offersRouteLocal)")
	}
	if !strings.Contains(render, "if (action.safetyRule)") {
		t.Error("RenderActivity does not draw the Safety rule chip by the sdk's reading (action.safetyRule)")
	}
	for _, rule := range []string{"block_action_reason::", "OffersRouteLocal(", "IsSecurity(", "hasOverride", "action.reason"} {
		if strings.Contains(render, rule) {
			t.Errorf("RenderActivity decides the row itself (%s)", rule)
		}
	}
}

func TestBlockActionItemCarriesTheSdksRowReading(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	publish := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::PublishBlockActions()")
	for _, mapping := range []string{
		"item.safetyRule = it->SafetyRule;",
		"item.offersRouteLocal = it->OffersRouteLocal;",
	} {
		if !strings.Contains(publish, mapping) {
			t.Errorf("PublishBlockActions does not map the sdk row's reading (%s)", mapping)
		}
	}
	if strings.Contains(publish, "it->Reason") {
		t.Error("PublishBlockActions still carries the reason for the app to judge")
	}

	header := stripComments(readAppSource(t, "SdkHost.h"))
	start := strings.Index(header, "inline bool operator==(const BlockActionItem& a, const BlockActionItem& b)")
	if start < 0 {
		t.Fatal("SdkHost.h no longer compares BlockActionItem; update this contract")
	}
	equality := header[start:]
	if end := strings.Index(equality, "\n}"); 0 <= end {
		equality = equality[:end]
	}
	// a row whose offer alone changed is a changed list, so it is published
	for _, field := range []string{"a.safetyRule == b.safetyRule", "a.offersRouteLocal == b.offersRouteLocal"} {
		if !strings.Contains(equality, field) {
			t.Errorf("BlockActionItem's operator== does not compare %s", field)
		}
	}
}

func TestNoAppCopyOfTheBlockActionReasonRule(t *testing.T) {
	root := repositoryRoot(t)
	for _, retired := range []string{
		filepath.Join("app", "src", "App", "BlockActionReason.h"),
		filepath.Join("app", "tools", "block-action-reason-tests.cpp"),
	} {
		if _, err := os.Stat(filepath.Join(root, retired)); err == nil {
			t.Errorf("%s still keeps the app's own copy of the sdk's block action rule", retired)
		}
	}
	for name, source := range appSourceFiles(t, ".h", ".cpp", ".vcxproj") {
		code := stripComments(source)
		for _, copy := range []string{"BlockActionReason.h", "block_action_reason::", `"security-encrypted"`, `"security-port"`} {
			if strings.Contains(code, copy) {
				t.Errorf("%s keeps the app's own copy of the sdk's block action rule (%s)", name, copy)
			}
		}
	}
}
