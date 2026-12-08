// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"testing"
)

// The excluded locations sheet named its places in the server's English, and
// a region's or a city's country caption too, where the location list and the
// other apps name a country in the app's language (the connection region
// picker's name for its code). Its rows now use the list's naming. Read with
// every comment blanked.

func TestExcludedLocationsNameCountriesInTheAppLanguage(t *testing.T) {
	sheets := stripComments(readAppSource(t, "SettingsSheets.cpp"))
	name := functionBody(sheets, "hstring ExcludedLocationName(")
	quitRequireSequence(t, "ExcludedLocationName", name,
		regexp.QuoteMeta("connection_region::LocationDisplayName("),
		regexp.QuoteMeta("location.country_code.value_or(std::string())"),
		regexp.QuoteMeta("RegionDisplayName"))
	note := functionBody(sheets, "hstring ExcludedLocationNote(")
	quitRequireSequence(t, "ExcludedLocationNote", note,
		regexp.QuoteMeta("connection_region::LocationDisplayName("),
		regexp.QuoteMeta("Widen(location.country.value_or(std::string()))"),
		regexp.QuoteMeta("RegionDisplayName"))
	for _, signature := range []string{
		"void ExcludedExitLocationsSheet::RenderExcluded(",
		"void ExcludedExitLocationsSheet::RenderResults(",
	} {
		body := functionBody(sheets, signature)
		quitRequireSequence(t, signature, body,
			regexp.QuoteMeta("ExcludedLocationName(location), ExcludedLocationNote(location)"))
		quitForbid(t, signature, body, "the server's English name is the fallback, not the name",
			"H(location.name")
	}
}
