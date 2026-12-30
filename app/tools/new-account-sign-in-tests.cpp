// Executable spec for a new account's saved sign-in (App/NewAccountSignIn.h,
// owner decision 10): the record SdkHost keeps DPAPI-protected, what each
// event leaves of it, and what the app offers for it: Finish signing in, or
// Show recovery phrase. The values are synthetic. Run on any host with a
// C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App new-account-sign-in-tests.cpp -o /tmp/new-account-sign-in-tests && /tmp/new-account-sign-in-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <optional>
#include <string>

#include "NewAccountSignIn.h"

using namespace urnw::newaccount;
namespace apierror = urnw::apierror;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << std::endl;
  }
}

const std::string kHost = "space.example";
const std::string kNetwork = "synthetic-network-id";
const std::string kJwt = "synthetic.network.token";

// The record as a restart reads it back: written and parsed.
std::optional<Record> Restarted(std::optional<Record> const& record) {
  if (!record) return std::nullopt;
  return Parse(Serialize(*record));
}

// ---- the record's format, as it always is ---------------------------------

void TestTheRecordRoundTrips() {
  const Record record{.hostName = kHost, .networkId = kNetwork, .byJwt = kJwt, .phraseUnconfirmed = true};
  const std::string text = Serialize(record);
  Check(Parse(text) == record, "a record reads back as it was written");
  Check(text.find("phrase=") == std::string::npos && text.find("seedphrase") == std::string::npos,
        "the record has no field for a phrase");
  const Record mark{.hostName = kHost, .networkId = kNetwork, .byJwt = "", .phraseUnconfirmed = true};
  Check(Parse(Serialize(mark)) == mark, "a mark alone, after the token went, reads back");
}

void TestTheRecordRefusesWhatItDidNotWrite() {
  Check(!Parse(""), "nothing");
  Check(!Parse("host=a\nnetwork=b\njwt=c\n"), "a missing field");
  Check(!Parse("host=a\nnetwork=b\njwt=c\nphrase_unconfirmed=1\nphrase_unconfirmed=1\n"),
        "a repeated field");
  Check(!Parse("host=a\nnetwork=b\njwt=c\nphrase_unconfirmed=2\n"), "a mark that is neither 0 nor 1");
  Check(!Parse("host=a\nnetwork=b\njwt=c\nphrase_unconfirmed=1\nseedphrase=x\n"), "an unknown field");
  Check(!Parse("host=a\nnetwork=b\njwt=c\nphrase_unconfirmed=1"), "a last line with no end");
  Check(!Parse("host=a\nnetwork=b\njwt=\nphrase_unconfirmed=0\n"), "a record with nothing to keep");
  Check(Serialize(Record{.hostName = kHost, .networkId = kNetwork, .byJwt = "a\nb", .phraseUnconfirmed = false})
            .empty(),
        "a value with a line break is never written");
  Check(Serialize(Record{.hostName = "", .networkId = kNetwork, .byJwt = kJwt, .phraseUnconfirmed = false})
            .empty(),
        "a record with no space is never written");
}

void TestTheKeys() {
  Check(std::string(kFinishSigningInKey) == "finish_signing_in" &&
            std::string(kFinishSigningInNoticeKey) == "finish_signing_in_notice",
        "Finish signing in and its notice");
  Check(std::string(kPhraseUnconfirmedKey) == "seedphrase_unconfirmed" &&
            std::string(kShowPhraseKey) == "seedphrase_show" &&
            std::string(kShowPhraseWarningKey) == "seedphrase_show_warning",
        "Show recovery phrase, its notice and its warning");
  Check(std::string(kClientFailedKey) == "create_network_client_failed" &&
            std::string(kClientOutcomeUnknownKey) == "login_client_outcome_unknown",
        "the client step's lines");
  Check(std::string(kRegenerateFailedKey) == "seedphrase_regenerate_failed" &&
            std::string(kRegenerateOutcomeUnknownKey) == "seedphrase_regenerate_outcome_unknown",
        "the regenerate's lines");
}

// ---- owner decision 10 -----------------------------------------------------

void TestAnInstantAccountSurvivesARestartBeforeItsClientStep() {
  const auto created = AfterCreated(std::nullopt, kHost, kNetwork, kJwt, true);
  Check(created && created->byJwt == kJwt && created->phraseUnconfirmed,
        "an instant account's token is saved as it is created, its phrase marked unconfirmed");
  const auto restarted = Restarted(created);
  Check(OfferFor(restarted, kHost, false, "") == Offer{.finishSigningIn = true, .showPhrase = false},
        "after a restart with no device client, the sign-in page offers Finish signing in");
  const auto signedIn = AfterSignedIn(restarted, kNetwork);
  Check(signedIn && signedIn->byJwt.empty() && signedIn->phraseUnconfirmed,
        "the client step went through: the token goes, the mark stays");
  Check(OfferFor(Restarted(signedIn), kHost, true, kNetwork) ==
            Offer{.finishSigningIn = false, .showPhrase = true},
        "after a restart, the signed-in account offers Show recovery phrase");
  Check(!AfterPhraseConfirmed(signedIn, kNetwork),
        "a phrase confirmed as saved leaves nothing to keep");
}

void TestAConfirmedPhraseKeepsOnlyTheToken() {
  const auto created = AfterCreated(std::nullopt, kHost, kNetwork, kJwt, true);
  const auto confirmed = AfterPhraseConfirmed(created, kNetwork);
  Check(confirmed && !confirmed->phraseUnconfirmed && confirmed->byJwt == kJwt,
        "the instant sheet's confirm before the client step: the token stays for Finish signing in");
  Check(OfferFor(confirmed, kHost, false, "") == Offer{.finishSigningIn = true, .showPhrase = false},
        "and only Finish signing in is offered");
  Check(!AfterSignedIn(confirmed, kNetwork), "then the client step leaves nothing");
  Check(AfterPhraseConfirmed(created, "another-network") == created,
        "another account's confirm leaves the record as it is");
}

void TestAnEmailSignUpKeepsItsTokenUntilItsClientStep() {
  const auto created = AfterCreated(std::nullopt, kHost, kNetwork, kJwt, false);
  Check(created && !created->phraseUnconfirmed, "an email, provider or wallet sign-up saves its token unmarked");
  Check(OfferFor(created, kHost, false, "").finishSigningIn,
        "its client step not yet through: Finish signing in");
  Check(!AfterSignedIn(created, kNetwork), "its client step went through: nothing is kept");
  Check(!AfterCreated(std::nullopt, kHost, kNetwork, "", true) && !AfterCreated(std::nullopt, "", kNetwork, kJwt, true),
        "no token or no space: nothing to save");
}

void TestARecordOfAnotherSpaceOrAccountOffersNothing() {
  const auto created = AfterCreated(std::nullopt, kHost, kNetwork, kJwt, true);
  Check(OfferFor(created, "other.example", false, "") == Offer{},
        "a record of another network space offers nothing");
  Check(!AfterSignedIn(created, "another-network"), "another account's sign-in drops the record");
  const auto marked = AfterSignedIn(created, kNetwork);
  Check(!OfferFor(marked, kHost, true, "another-network").showPhrase,
        "signed in to another account: no Show recovery phrase");
  Check(!OfferFor(marked, kHost, false, "").finishSigningIn && !OfferFor(marked, kHost, false, "").showPhrase,
        "a mark alone, signed out: nothing to offer");
  Check(!OfferFor(std::nullopt, kHost, false, "").finishSigningIn, "no record: nothing");
}

// The server ended the old phrase as it made the new one, so the answer is the
// only copy of the way back in.
void TestANewPhraseIsShownAfterASignOutToo() {
  // the network that signed in last, which a sign-out doesn't change
  Check(ShowsNewPhrase(kNetwork, kNetwork), "the network that asked for a new phrase is shown it, signed out too");
  Check(!ShowsNewPhrase(kNetwork, "another-network"),
        "another network signed in since: it would take the phrase for its own, its sign-in failed or not");
  Check(!ShowsNewPhrase(kNetwork, ""), "nor to a sign-in whose token doesn't say who it is");
}

void TestFinishSigningInIsOfferedWhileATokenWaitsSignedOut() {
  Check(OffersFinishSigningIn(true, false), "a kept token while signed out: Finish signing in");
  Check(!OffersFinishSigningIn(true, true) && !OffersFinishSigningIn(false, false),
        "signed in, or no token: nothing");
}

void TestTheLinesGoByKind() {
  Check(std::string(FinishLineKey(apierror::kOutcomeUnknown)) == kClientOutcomeUnknownKey &&
            std::string(FinishLineKey(apierror::kInProgress)) == kClientOutcomeUnknownKey,
        "Finish signing in unknown: couldn't confirm this device signed in");
  Check(std::string(FinishLineKey(apierror::kRetryShortly)) == apierror::kBusyKey &&
            std::string(FinishLineKey(apierror::kNotSent)) == apierror::kSignInAgainKey,
        "Finish signing in busy or not sent: the shared lines");
  Check(std::string(FinishLineKey(apierror::kFailed)) == kClientFailedKey &&
            std::string(FinishLineKey("")).empty(),
        "Finish signing in failed: the client step's line; a refusal: its words");
  Check(std::string(RegenerateLineKey(apierror::kOutcomeUnknown)) == kRegenerateOutcomeUnknownKey &&
            std::string(RegenerateLineKey(apierror::kInProgress)) == kRegenerateOutcomeUnknownKey,
        "a regenerate whose outcome is unknown says the old phrase may no longer work, and to make a new one");
  Check(std::string(RegenerateLineKey(apierror::kRetryShortly)) == apierror::kBusyKey &&
            std::string(RegenerateLineKey(apierror::kNotSent)) == apierror::kSignInAgainKey,
        "a regenerate that ran nothing: busy, or sign in again");
  Check(std::string(RegenerateLineKey(apierror::kFailed)) == kRegenerateFailedKey &&
            std::string(RegenerateLineKey("")) == kRegenerateFailedKey,
        "a regenerate that failed or was refused: the old phrase still works");
}

}  // namespace

// Decision 10's follow-ups: the account read again after an unknown
// regenerate, onboarding after Finish signing in for a new account only, and
// no saved record for an existing account's verify.
void TestTheFollowUps() {
  Check(RereadBeforeOfferingAgain(apierror::kOutcomeUnknown) &&
            RereadBeforeOfferingAgain(apierror::kInProgress),
        "an unknown regenerate reads the account again before Show recovery phrase is offered again");
  Check(!RereadBeforeOfferingAgain(apierror::kFailed) && !RereadBeforeOfferingAgain(apierror::kRetryShortly) &&
            !RereadBeforeOfferingAgain(apierror::kNotSent) && !RereadBeforeOfferingAgain(""),
        "a regenerate that changed nothing offers Show again at once");
  Check(OnboardsAfterFinish(true), "Finish signing in for a new account goes on to onboarding");
  Check(!OnboardsAfterFinish(false), "Finish signing in for an existing account's sign-in does not");
  Check(SavesOnVerify(true), "a verify after a sign-up saves the new account's sign-in");
  Check(!SavesOnVerify(false), "a verify of an existing unverified account saves nothing");
}

int main() {
  TestTheRecordRoundTrips();
  TestTheRecordRefusesWhatItDidNotWrite();
  TestTheKeys();
  TestAnInstantAccountSurvivesARestartBeforeItsClientStep();
  TestAConfirmedPhraseKeepsOnlyTheToken();
  TestAnEmailSignUpKeepsItsTokenUntilItsClientStep();
  TestARecordOfAnotherSpaceOrAccountOffersNothing();
  TestANewPhraseIsShownAfterASignOutToo();
  TestFinishSigningInIsOfferedWhileATokenWaitsSignedOut();
  TestTheLinesGoByKind();
  TestTheFollowUps();
  std::cout << (gCases - gFailures) << "/" << gCases << " new account sign-in checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
