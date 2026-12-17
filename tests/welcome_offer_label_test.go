// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// The welcome offer is 25% off the first year (onboarding25). The offer page
// used to call it "3 months of Pro, free" and its button "Start free trial
// with 3 months free", which read as a three-month trial. The page now states
// the offer itself: the headline is the percent off the first year, under the
// "Welcome offer" eyebrow, and the button starts the trial with that percent
// off. The months count no longer appears in any of it.

func TestWelcomeOfferPageStatesThePercentOff(t *testing.T) {
	root := repositoryRoot(t)
	data, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "Onboarding.cpp"))
	if err != nil {
		t.Fatal(err)
	}
	source := string(data)
	for _, call := range []string{
		`offerEyebrow_.Text(Upper(Loc("welcome_offer_eyebrow")))`,
		`offerHeadline_.Text(hstring{Format("offer_percent_off_first_year", offer.percentOff)})`,
		`Format("offer_cta_start_trial_percent_off", offer.percentOff)`,
	} {
		if !strings.Contains(source, call) {
			t.Errorf("Onboarding.cpp does not call %s", call)
		}
	}
	for _, retired := range []string{`"offer_months_free_headline"`, `"offer_cta_start_trial_months_free"`, "offer.monthsFree"} {
		if strings.Contains(source, retired) {
			t.Errorf("Onboarding.cpp still uses %s", retired)
		}
	}
}

func TestWelcomeOfferCopyCatalog(t *testing.T) {
	root := repositoryRoot(t)
	want := map[string]map[string]string{
		"en": {
			"welcome_offer_eyebrow":             "Welcome offer",
			"offer_percent_off_first_year":      "{}% off your first year",
			"offer_cta_start_trial_percent_off": "Start free trial with {}% off your first year",
		},
		"ru": {
			"offer_cta_start_trial_percent_off": "Начать пробный период со скидкой {}% на первый год",
		},
	}
	for locale, values := range want {
		for name, value := range values {
			if got := reswValue(t, root, locale, name); got != value {
				t.Errorf("%s %s = %q, want %q", locale, name, got, value)
			}
		}
	}
	for _, retired := range []string{"offer_months_free_headline.other", "offer_cta_start_trial_months_free.other"} {
		if got := reswValue(t, root, "en", retired); got != "" {
			t.Errorf("en catalog still carries %s = %q", retired, got)
		}
	}
}
