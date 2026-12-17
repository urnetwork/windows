// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// "Route locally" with the kill switch on makes the sdk's rule (owner,
// 2026-12-08: "User's choice wins"): the offer's editor creates the rule
// through SdkHost::CreateRouteLocallyRule, which takes its shape from
// urnet::newRouteLocallyOverride (the hosts routed locally AND allowed). The
// offer made a plain split rule, a local route alone, which connect keeps
// blocked under the kill switch. A row tap still makes a plain split rule.
// Read with comments stripped.

func TestRouteLocallyOfferCreatesTheSdksRule(t *testing.T) {
	sheets := stripComments(readAppSource(t, "StatsSheets.cpp"))
	if !strings.Contains(sheets, "self->OpenEditorForAction(target, true);") {
		t.Error("the Route locally button does not open the editor as the offer")
	}
	open := functionBody(sheets, "void SplitRulesSheet::OpenEditor(")
	if !strings.Contains(open, "routeLocally_ = !editing_ && routeLocally;") {
		t.Error("the editor does not remember that the offer opened it")
	}
	apply := functionBody(sheets, "void SplitRulesSheet::ApplyEditor(")
	offer := strings.Index(apply, "routeLocally_")
	routeLocally := strings.Index(apply, "sdk_.CreateRouteLocallyRule(hosts);")
	plain := strings.Index(apply, "sdk_.CreateSplitRule(hosts);")
	if offer < 0 || routeLocally < offer {
		t.Error("ApplyEditor does not create the offer's rule through SdkHost::CreateRouteLocallyRule")
	}
	if plain < 0 {
		t.Error("ApplyEditor no longer creates a plain split rule from a row tap")
	}
}

func TestRouteLocallyRuleTakesTheSdksShape(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	create := functionBody(host, "std::string SdkHost::CreateRouteLocallyRule(")
	if create == "" {
		t.Fatal("SdkHost::CreateRouteLocallyRule is missing")
	}
	if !strings.Contains(create, "urnet::newRouteLocallyOverride(") {
		t.Error("CreateRouteLocallyRule does not take the rule from the sdk (urnet::newRouteLocallyOverride)")
	}
	for _, own := range []string{"BlockOverride", "RouteOverride", ".Local", ".Block"} {
		if strings.Contains(create, own) {
			t.Errorf("CreateRouteLocallyRule shapes the rule itself (%s)", own)
		}
	}
	if !strings.Contains(create, "return PostRuleCreate(") {
		t.Error("CreateRouteLocallyRule does not mint its id and write through PostRuleCreate")
	}
}
