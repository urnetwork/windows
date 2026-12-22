// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The network's own leaderboard flags, the "Show my network name" opt-in and
// the emoji tag, change through the sdk's PointsLeaderboardViewController
// (SetPublic, SetEmojiTag; owner 2026-12-08: "Fix now, through the SDK").
// WalletPage called the api itself, then refreshed, and guarded the old `me`
// the refresh's first event still carried with its own edit clock
// (ownFlagsClock_, ownFlagsEditedAt_, ownFlagsAppliedAt_); the Protocol card's
// switch was also fed from the ranking read, behind the same clock. The
// controller's `me` is now the one source of both switches, and it opens on
// the session's Api, so the switches work from sign-in with no session. The
// sources are read with their comments blanked, so prose can neither satisfy
// nor fail a check.

func leaderboardFlagsBody(t *testing.T, signature string) string {
	t.Helper()
	return cryptoPayCode(definitionBody(t, "WalletPage.cpp", stripComments(readAppSource(t, "WalletPage.cpp")), signature))
}

// The switch changes through the controller, which holds the new value until
// a page asked after it lands, refreshes the rows itself and puts the
// server's value back on failure; the answer only words a failure.
func TestPointsNameSwitchIsTheSdksSetPublic(t *testing.T) {
	requireCryptoPayOrder(t, "WalletPage::RequestNamePublic",
		leaderboardFlagsBody(t, "void WalletPage::RequestNamePublic("),
		"EnsurePointsBoard();",
		"pointsVc_->setPublic(requested,[queue,weak,alive](std::optional<urnet::SetPointsLeaderboardPublicResult>result,",
		"self->wallet().ApplyPointsPublicResult(ok,error);",
		"ReadPointsBoard();")
	result := leaderboardFlagsBody(t, "void WalletPage::ApplyPointsPublicResult(")
	requireCryptoPay(t, "WalletPage::ApplyPointsPublicResult", result, "protocol_->ReloadAfterNameChange();")
	for _, own := range []string{"pointsVc_->refresh()", "pointsPublic_=", "settingPointsPublic_="} {
		if strings.Contains(result, own) {
			t.Errorf("ApplyPointsPublicResult keeps its own copy of the switch's change (%s): the controller holds it", own)
		}
	}
}

// The emoji tag saves through the controller the same way.
func TestEmojiTagIsTheSdksSetEmojiTag(t *testing.T) {
	save := leaderboardFlagsBody(t, "void WalletPage::SaveEmojiTag(")
	requireCryptoPayOrder(t, "WalletPage::SaveEmojiTag", save,
		"EnsurePointsBoard();",
		"pointsVc_->setEmojiTag(tag,[queue,alive,done](std::optional<urnet::SetEmojiTagResult>result,",
		"if(done)done(error);",
		"ReadPointsBoard();")
	for _, own := range []string{"emojiTag_=", "savingEmojiTag_=", "pointsVc_->refresh()"} {
		if strings.Contains(save, own) {
			t.Errorf("SaveEmojiTag keeps its own copy of the tag's change (%s): the controller holds it", own)
		}
	}
}

// Both switches and the tag read the controller's `me` and its busy states on
// every change; the page keeps no edit clock and no second source.
func TestPointsFlagsAreTheControllersMe(t *testing.T) {
	requireCryptoPayOrder(t, "WalletPage::ReadPointsBoard", leaderboardFlagsBody(t, "void WalletPage::ReadPointsBoard("),
		"if(autome=pointsVc_->getMe()){",
		"pointsPublic_=me->PointsLeaderboardPublic;",
		"emojiTag_=pointsMe_?pointsMe_->emojiTag:std::string();",
		"settingPointsPublic_=pointsVc_->isSettingPublic();",
		"savingEmojiTag_=pointsVc_->isSavingEmojiTag();")
	page := cryptoPayCode(readAppSource(t, "WalletPage.cpp"))
	header := cryptoPayCode(readAppSource(t, "WalletPage.h"))
	for _, own := range []string{"ownFlagsClock_", "ownFlagsEditedAt_", "ownFlagsAppliedAt_", "ApplyRankingNamePublic(",
		"pointsPublicFlow_", "api().setPointsLeaderboardPublic(", "api().setEmojiTag("} {
		if strings.Contains(page, own) || strings.Contains(header, own) {
			t.Errorf("WalletPage keeps its own copy of the leaderboard flags (%s)", own)
		}
	}
	// the ranking read no longer feeds the switch
	if load := leaderboardFlagsBody(t, "void WalletPage::LoadLeaderboard("); strings.Contains(load, "points_leaderboard_public") {
		t.Error("LoadLeaderboard feeds the name switch from the ranking: the points controller's me is its one source")
	}
}

// The controller opens on the session's Api, once per sign-in, on every board
// (the Protocol card's switch reads it too), and closes on its own handle.
func TestPointsControllerOpensOnTheApi(t *testing.T) {
	ensure := leaderboardFlagsBody(t, "void WalletPage::EnsurePointsBoard(")
	requireCryptoPayOrder(t, "WalletPage::EnsurePointsBoard", ensure,
		"if(!Sdk().IsLoggedIn()||!Sdk().apiReady()){",
		"if(pointsVc_)return;",
		"pointsVc_.emplace(Sdk().api().openPointsLeaderboardViewController());",
		"pointsVc_->start();")
	if strings.Contains(ensure, "Sdk().device()") || strings.Contains(ensure, "hasDevice()") {
		t.Error("EnsurePointsBoard still needs a device: the switches must work from sign-in with no session")
	}
	requireCryptoPay(t, "WalletPage::ClosePointsBoard", leaderboardFlagsBody(t, "void WalletPage::ClosePointsBoard("),
		"pointsVc_->close();")
	load := leaderboardFlagsBody(t, "void WalletPage::LoadLeaderboard(")
	requireCryptoPayOrder(t, "WalletPage::LoadLeaderboard", load,
		"if(!Sdk().IsLoggedIn())return;", "EnsurePointsBoard();")
	if strings.Contains(load, "if(pointsBoardShowing_)EnsurePointsBoard();") {
		t.Error("LoadLeaderboard opens the points controller only for the Points board: the Protocol card's switch reads it too")
	}
}
