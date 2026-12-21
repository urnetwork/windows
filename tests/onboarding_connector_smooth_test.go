// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// The onboarding's connector mark moves with the step bubbles' bar (owner
// 2026-12-18: "On the ios onboarding screen, the movement of the connector
// icon on the progress bar is messed up. it isn't a smooth movement."; the
// same design is fixed on every app).
//
// The root cause: after page 1 the flyer, an overlay on the flight canvas,
// drew the mark at rest too, not the bar. The bar's slot was an empty Border,
// and the flyer was parked on it only on a page change or a resize of the
// host (ParkFlyer). Anything else that moved the bar left the mark behind:
// when the balance takes the holdout out of the offer page on page 2 or
// later, the bubbles lose one and the centred slot moves, and the mark stayed
// where the slot was. Now the bar's slot draws the mark (headerConnector_)
// whenever it rests in the header, so it moves with the bar; the flyer only
// carries it between page 1's route and the bar.
//
// UR_ONBOARDING_CONNECTOR_SOURCE_ROOT runs the same checks against another
// copy of the windows sources, such as a pre-fix export.

// The C++ of Onboarding.cpp or .h with its line comments gone and every run
// of white space one space.
func onboardingConnectorSource(t *testing.T, name string) string {
	t.Helper()
	root := RepositoryRoot(t)
	if alternate := os.Getenv("UR_ONBOARDING_CONNECTOR_SOURCE_ROOT"); alternate != "" {
		root = alternate
	}
	data, err := os.ReadFile(filepath.Join(root, "app", "src", "App", name))
	if err != nil {
		t.Fatal(err)
	}
	var lines []string
	for _, line := range strings.Split(string(data), "\n") {
		if i := strings.Index(line, "//"); i >= 0 {
			line = line[:i]
		}
		lines = append(lines, line)
	}
	return strings.Join(strings.Fields(strings.Join(lines, "\n")), " ")
}

// The body of the function that starts with head, to its closing brace.
func onboardingConnectorFunction(t *testing.T, source string, head string) string {
	t.Helper()
	start := strings.Index(source, head)
	if start < 0 {
		t.Fatalf("missing %q", head)
	}
	depth := 0
	for i := start; i < len(source); i++ {
		switch source[i] {
		case '{':
			depth++
		case '}':
			depth--
			if depth == 0 {
				return source[start : i+1]
			}
		}
	}
	t.Fatalf("unterminated %q", head)
	return ""
}

// The bar's slot holds its own mark, and at rest the mark is drawn by the
// slot it belongs to: the bar's after page 1, the route's on page 1. Before,
// the slot was an empty Border and the flyer was parked over it.
func TestOnboardingConnectorRestsInTheBar(t *testing.T) {
	source := onboardingConnectorSource(t, "Onboarding.cpp")
	for _, want := range []string{
		"headerConnector_ = Image(); headerConnector_.Source(BitmapImage{Uri{kConnector}}); headerConnector_.Width(kHeaderConnectorDip); headerConnector_.Height(kHeaderConnectorDip); headerConnector_.Visibility(Visibility::Collapsed); headerSlot_.Child(headerConnector_);",
		"} else { connectorInHeader_ = step_ != 1; LandConnector(); }",
	} {
		if !strings.Contains(source, want) {
			t.Errorf("Onboarding.cpp lacks %q", want)
		}
	}
	for _, retired := range []string{"ParkFlyer", "flying_"} {
		if strings.Contains(source, retired) {
			t.Errorf("Onboarding.cpp still has %q", retired)
		}
	}

	land := onboardingConnectorFunction(t, source, "void Onboarding::LandConnector() {")
	for _, want := range []string{
		"inFlight_ = false; flyer_.Visibility(Visibility::Collapsed);",
		"headerConnector_.Visibility(connectorInHeader_ ? Visibility::Visible : Visibility::Collapsed);",
		"routeConnector_.Visibility(connectorInHeader_ ? Visibility::Collapsed : Visibility::Visible);",
	} {
		if !strings.Contains(land, want) {
			t.Errorf("LandConnector lacks %q:\n%s", want, land)
		}
	}
	if strings.Contains(land, "PlaceFlyer") {
		t.Errorf("LandConnector places the flyer:\n%s", land)
	}
}

// The flyer carries the mark only during a flight: a resize lands a flight
// at once instead of re-placing the flyer, and a replaced flight's Completed
// lands nothing.
func TestOnboardingConnectorFlyerOnlyFlies(t *testing.T) {
	source := onboardingConnectorSource(t, "Onboarding.cpp")
	if !strings.Contains(source, "host_.SizeChanged([weak = weak_from_this()](auto const&, auto const&) { if (auto self = weak.lock(); self && self->inFlight_) self->LandConnector(); });") {
		t.Errorf("a resize does not just land a flight")
	}
	fly := onboardingConnectorFunction(t, source, "void Onboarding::FlyConnector(bool toHeader) {")
	for _, want := range []string{
		"connectorInHeader_ = toHeader;",
		"if (headerConnector_) headerConnector_.Visibility(Visibility::Collapsed);",
		"if (target.Width <= 0 || !animations_) { LandConnector(); return; }",
		"inFlight_ = true; const int flight = ++flightCount_;",
		"if (!self || self->flightCount_ != flight) return; self->LandConnector();",
	} {
		if !strings.Contains(fly, want) {
			t.Errorf("FlyConnector lacks %q:\n%s", want, fly)
		}
	}

	header := onboardingConnectorSource(t, "Onboarding.h")
	for _, want := range []string{
		"winrt::Microsoft::UI::Xaml::Controls::Image headerConnector_{nullptr};",
		"bool connectorInHeader_ = false;",
		"bool inFlight_ = false;",
		"int flightCount_ = 0;",
		"void LandConnector();",
	} {
		if !strings.Contains(header, want) {
			t.Errorf("Onboarding.h lacks %q", want)
		}
	}
}
