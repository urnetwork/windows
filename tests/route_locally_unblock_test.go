// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// "Route locally" with the kill switch on makes the sdk's rule (owner,
// 2026-12-08: "User's choice wins"): the offer's editor, like a row tap, makes
// a bypass rule through the sdk's split rules controller, whose bypass shape is
// the hosts routed locally AND allowed (sdk NewSplitHostRule), so connect does
// not keep them blocked under the kill switch. The offer checks every host
// value. Before the shared model the offer had its own rule
// (CreateRouteLocallyRule) and a row tap made a plain local route, which the
// kill switch kept blocked. Read with comments stripped.

func TestRouteLocallyOfferCreatesTheSdksRule(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "StatsSheets.cpp"))
	if !strings.Contains(sheets, "self->OpenEditorForAction(target, true);") {
		t.Error("the Route locally button does not open the editor as the offer")
	}
	action := functionBody(sheets, "void SplitRulesSheet::OpenEditorForAction(")
	ProvideRequire(t, "OpenEditorForAction", action, "sdk_.EditorChoicesFor(action.id)",
		"editMode_ = urnet::SplitModeBypass;",
		"if (routeLocally) selected.insert(choices.hosts.begin(), choices.hosts.end());")
	apply := functionBody(sheets, "void SplitRulesSheet::ApplyEditor(")
	ProvideRequire(t, "ApplyEditor", apply, "sdk_.CreateHostRule(hosts, editMode_);",
		"sdk_.UpdateHostRule(editRuleId_, hosts, editMode_);")
}

func TestRouteLocallyRuleTakesTheSdksShape(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	create := functionBody(host, "void SdkHost::CreateHostRule(")
	if create == "" {
		t.Fatal("SdkHost::CreateHostRule is missing")
	}
	if !strings.Contains(create, "controller->createHostRule(") {
		t.Error("CreateHostRule does not make the rule through the sdk's split rules controller")
	}
	for _, own := range []string{"BlockOverride", "RouteOverride", ".Local", ".Block", "newId"} {
		if strings.Contains(create, own) {
			t.Errorf("CreateHostRule shapes the rule itself (%s)", own)
		}
	}
}
