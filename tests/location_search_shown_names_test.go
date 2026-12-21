// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"testing"
)

// The location searches find a country by the name the rows show (support
// inbox 10804, 10755). The rows name a country in the app's language
// (LocationName, RegionDisplayName), while a search went to the server's
// English index alone, so a name the list showed found nothing. The sdk
// matches the names when the app tells it its lookup (urnet::setCountryNamer),
// which the app does as it starts, with the rows' own lookup. Read with every
// comment blanked.

func TestLocationSearchMatchesTheNamesTheRowsShow(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	initialize := functionBody(host, "bool SdkHost::Initialize(")
	quitRequireSequence(t, "SdkHost::Initialize", initialize,
		regexp.QuoteMeta("urnet::setCountryNamer("),
		regexp.QuoteMeta("RegionDisplayName(connection_region::Lower(countryCode))"),
		regexp.QuoteMeta("urnet::newNetworkSpaceManager("))

	// the rows name a country with the same lookup
	sheets := StripComments(ReadAppSource(t, "LocationSheets.cpp"))
	quitRequireSequence(t, "LocationName", functionBody(sheets, "hstring LocationName("),
		regexp.QuoteMeta("connection_region::LocationDisplayName("),
		regexp.QuoteMeta("RegionDisplayName"))
}
