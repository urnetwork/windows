// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"testing"
)

// The blocked locations screen is the sdk's BlockedLocationsViewController
// (sdk blocked_locations_view_controller_test.go): the blocked list, the
// countries a block can add (every provider country not blocked yet, matched
// by the search, whatever the location list's search or post-quantum filter),
// and the blocks and unblocks with their errors. Each app kept its own copy,
// and they disagreed (owner 2026-12-08: "Fix now, through the SDK"). Read with
// every comment blanked.

func TestBlockedLocationsSheetDrawsTheSdkController(t *testing.T) {
	sheets := stripComments(readAppSource(t, "SettingsSheets.cpp"))
	open := functionBody(sheets, "void BlockedLocationsSheet::Open(")
	quitRequireSequence(t, "BlockedLocationsSheet::Open", open,
		regexp.QuoteMeta("if (!sdk_.IsLoggedIn()) {"),
		regexp.QuoteMeta("controller_ = sdk_.api().openBlockedLocationsViewController();"),
		regexp.QuoteMeta("controller_->addBlockedLocationsListener("),
		regexp.QuoteMeta("controller_->start();"))
	build := functionBody(sheets, "void BlockedLocationsSheet::Build(")
	quitRequireSequence(t, "BlockedLocationsSheet::Build", build,
		regexp.QuoteMeta("self->controller_->setCandidateQuery("))
	countries := functionBody(sheets, "void BlockedLocationsSheet::RenderCountries(")
	quitRequireSequence(t, "BlockedLocationsSheet::RenderCountries", countries,
		regexp.QuoteMeta("for (auto const& country : *snapshot_->Candidates) {"),
		regexp.QuoteMeta("self->controller_->block(country);"),
		regexp.QuoteMeta("snapshot_->CandidatesNotice == urnet::LocationsFeedNoticeLoading"),
		regexp.QuoteMeta("snapshot_->CandidatesNotice == urnet::LocationsFeedNoticeFailed"),
		regexp.QuoteMeta("snapshot_->CandidatesNotice == urnet::LocationsFeedNoticeNoResults"))
	blocked := functionBody(sheets, "void BlockedLocationsSheet::RenderBlocked(")
	quitRequireSequence(t, "BlockedLocationsSheet::RenderBlocked", blocked,
		regexp.QuoteMeta("blocked = *snapshot_->BlockedLocations;"),
		regexp.QuoteMeta("snapshot_->BlockedState == urnet::BlockedLocationsStateFailed"),
		regexp.QuoteMeta("self->controller_->unblock(location);"))
	publish := functionBody(sheets, "void BlockedLocationsSheet::Publish(")
	quitRequireSequence(t, "BlockedLocationsSheet::Publish", publish,
		regexp.QuoteMeta("snapshot_->Error == urnet::BlockedLocationsErrorBlockFailed"),
		regexp.QuoteMeta("controller_->clearError();"))
	quitRequireSequence(t, "BlockedLocationsSheet::Publish", publish,
		regexp.QuoteMeta("snapshot_->Error == urnet::BlockedLocationsErrorUnblockFailed"))
	// the sheet asks the Api nothing itself
	quitForbid(t, "SettingsSheets.cpp", sheets, "the blocked list, its candidates and its edits are the sdk controller's",
		"getNetworkBlockedLocations(", "networkBlockLocation(", "networkUnblockLocation(", "getProviderLocations(")
}
