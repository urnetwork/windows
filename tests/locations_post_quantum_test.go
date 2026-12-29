// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"testing"
)

// With post-quantum encryption on, the default since 2026-11-24, the location
// list holds only the locations with post-quantum supply, on every app. The
// rule lives in the sdk's LocationsViewController (sdk
// locations_api_post_quantum_test.go). A session's list is that controller on
// the device; the list with no session was a C++ port of its fetch onto the
// in-process Api, without the filter, so it listed every location, the ones a
// post-quantum connect can never use included (owner 2026-12-08: "Fix now,
// through the SDK"). The no-device list is now the same controller, opened on
// the Api and told the stored profile's post-quantum setting. Read with every
// comment blanked.

func TestNoDeviceLocationListIsTheSdkControllerOnTheApi(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	api := functionBody(host, "void SdkHost::EnsureApiLocationsLocked(")
	if api == "" {
		t.Fatal("SdkHost.cpp no longer has EnsureApiLocationsLocked")
	}
	// the stored profile's setting, told before the first request
	quitRequireSequence(t, "SdkHost::EnsureApiLocationsLocked", api,
		regexp.QuoteMeta("PerformanceSettingsFrom(localState_->getPerformanceProfile()).postQuantum"),
		regexp.QuoteMeta("api_->openLocationsViewController()"),
		regexp.QuoteMeta("controller->setPostQuantumEncryption(postQuantum);"),
		regexp.QuoteMeta("controller->addFilteredLocationsListener("),
		regexp.QuoteMeta("controller->setQuery(WantedLocationQuery());"))

	// a change of the Advanced settings, whose switch it is, arms the list
	// again, which tells it
	rebuild := functionBody(host, "void SdkHost::RebuildPerformanceProfile(")
	quitRequireSequence(t, "SdkHost::RebuildPerformanceProfile", rebuild,
		regexp.QuoteMeta("WritePerformanceProfileLocked(PerformanceSettingsFrom(stored));"),
		regexp.QuoteMeta("locationsOpener_.Request();"))

	// a replaced Api takes its controller with it
	bind := functionBody(host, "void SdkHost::BindApiLocked(")
	quitRequireSequence(t, "SdkHost::BindApiLocked", bind, regexp.QuoteMeta("CloseApiLocationsLocked();"))

	// the port of the controller's fetch and buckets is gone
	quitForbid(t, "SdkHost.cpp", host, "the no-device list is the sdk controller's, filter included",
		"getFilteredLocationsFromResult(", "api_->getProviderLocations(", "api_->findProviderLocations(")
}
