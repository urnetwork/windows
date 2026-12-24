// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"path/filepath"
	"regexp"
	"testing"
)

// The location picker came up blank or empty after a search (owner report
// 2026-11-02). The SDK filter is shared and outlives a sheet, so a new sheet's
// empty box sat over the last search's buckets; a failed load was never retried
// while its view controller stayed open; and a cache hit on the api path pushed
// nothing after a closing device feed had emptied the consumers. What the list
// says when it is loading, failed or found nothing, and its retry, are the
// sdk's now (LocationsViewController's GetSnapshot and SetQuery; owner
// 2026-12-08: "Fix now, through the SDK"). A C++ spec of the query trim, and
// the wiring read with every comment blanked.

// Compile and execute the spec of App/LocationFeed.h.
func TestLocationFeedDecisions(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("location feed tests require a C++20 compiler: ", err)
	}
	appDir := filepath.Join(RepositoryRoot(t), "app")
	program := filepath.Join(t.TempDir(), "location-feed-tests")
	if output, err := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+filepath.Join(appDir, "src", "App"),
		filepath.Join(appDir, "tools", "location-feed-tests.cpp"),
		"-o", program).CombinedOutput(); err != nil {
		t.Fatalf("build location feed tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("location feed: %v\n%s", err, output)
	}
}

// Opening the sheet resets the shared filter, and each push hands the sheet
// the snapshot: the rows that show with the notice that describes them.
func TestLocationSheetOpensOnTheIdleFilter(t *testing.T) {
	page := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	show := functionBody(page, "winrt::fire_and_forget ConnectPage::ShowLocationChooserSheet(")
	quitRequireSequence(t, "ConnectPage::ShowLocationChooserSheet", show,
		regexp.QuoteMeta("Sdk().SetLocationFilter(std::string());"),
		regexp.QuoteMeta("locationSheet_->Update(locationsSnapshot_, peers_);"))
	feeds := functionBody(page, "void ConnectPage::WireDrawerFeeds(")
	locations := handlerSource(t, "ConnectPage.cpp", feeds, "sdk.SetLocationsHandler(")
	quitRequireSequence(t, "the locations push", locations,
		regexp.QuoteMeta("page.locationsSnapshot_ = snapshot;"),
		regexp.QuoteMeta("page.locationSheet_->Update(snapshot, page.peers_);"))
}

// The Network destination reclaims the filter with what its own box holds.
func TestNetworkPageReappliesItsQuery(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "LocationSheets.cpp"))
	reconcile := functionBody(sheets, "void NetworkPage::ReconcileFeeds(")
	quitRequireSequence(t, "NetworkPage::ReconcileFeeds", reconcile,
		regexp.QuoteMeta("Sdk().SetLocationFilter(query_);"),
		regexp.QuoteMeta("Sdk().EnsureLocations();"))
}

// The filter is set off the UI thread, an open controller retries through the
// same arming (setQuery asks when the query moved or the last answer failed),
// a new controller asks for the held query at once, and the api path pushes
// its snapshot.
func TestLocationFilterRunsOnTheFeedWorker(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))
	set := functionBody(host, "void SdkHost::SetLocationFilter(")
	quitRequireSequence(t, "SdkHost::SetLocationFilter", set, regexp.QuoteMeta("locationsOpener_.Request();"))
	quitForbid(t, "SdkHost::SetLocationFilter", set,
		"it runs per keystroke on the UI thread, and mutex_ is held through a whole connect",
		"lock(mutex_)", "filterLocations", "setQuery", "EnsureApiLocationsLocked")
	ensure := functionBody(host, "void SdkHost::EnsureLocationsLocked(")
	quitRequireSequence(t, "SdkHost::EnsureLocationsLocked", ensure,
		regexp.QuoteMeta("locationsVc_->setQuery(WantedLocationQuery());"),
		regexp.QuoteMeta("device_->openLocationsViewController()"),
		regexp.QuoteMeta("deviceFeedOpen_.store(true, std::memory_order_release);"),
		regexp.QuoteMeta("PublishLocationsSnapshot(*vc);"))
	if count := len(regexp.MustCompile(regexp.QuoteMeta("locationsVc_->setQuery(WantedLocationQuery());")).FindAllString(ensure, -1)); count != 2 {
		t.Errorf("SdkHost::EnsureLocationsLocked asks the held query %d times, want 2 (an open controller, a new one)", count)
	}
	api := functionBody(host, "void SdkHost::EnsureApiLocationsLocked(")
	quitRequireSequence(t, "SdkHost::EnsureApiLocationsLocked", api,
		regexp.QuoteMeta("controller->setQuery(WantedLocationQuery());"),
		regexp.QuoteMeta("PublishLocationsSnapshot(*controller);"))
}

// What the list says over its rows is the sdk's: the sheet and the Network
// page draw the snapshot's notice and show its rows only when it says they
// show, and no app copy of the rule is left.
func TestLocationViewsDrawTheSdkNotice(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "LocationSheets.cpp"))
	for _, signature := range []string{
		"void LocationChooserSheet::Update(",
		"void NetworkPage::OnLocations(",
	} {
		body := functionBody(sheets, signature)
		quitRequireSequence(t, signature, body,
			regexp.QuoteMeta("if (snapshot->ShowLocations) locations_ = std::move(snapshot->Locations);"),
			regexp.QuoteMeta("feedNotice_ = std::move(snapshot->FeedNotice);"))
	}
	render := functionBody(sheets, "void LocationChooserSheet::Render(")
	quitRequireSequence(t, "LocationChooserSheet::Render", render,
		regexp.QuoteMeta("feedNotice_ == urnet::LocationsFeedNoticeLoading"),
		regexp.QuoteMeta("feedNotice_ == urnet::LocationsFeedNoticeFailed"),
		regexp.QuoteMeta("feedNotice_ == urnet::LocationsFeedNoticeNoResults"))
	page := functionBody(sheets, "void NetworkPage::Render(")
	quitRequireSequence(t, "NetworkPage::Render", page,
		regexp.QuoteMeta("feedNotice_ != urnet::LocationsFeedNoticeNone"),
		regexp.QuoteMeta("feedNotice_ == urnet::LocationsFeedNoticeLoading"),
		regexp.QuoteMeta("feedNotice_ == urnet::LocationsFeedNoticeFailed"))
	for _, name := range []string{"LocationSheets.cpp", "LocationSheets.h", "SdkHost.cpp", "SdkHost.h", "LocationFeed.h"} {
		quitForbid(t, name, StripComments(ReadAppSource(t, name)), "the list's notice and retry are the sdk's",
			"ChooserFeedNotice", "LocationFilterRunNeeded", "CurrentFeedState", "LOCATIONS_ERROR")
	}
}
