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

}  // namespace

int main() {
  TestTheRecordRoundTrips();
  TestTheRecordRefusesWhatItDidNotWrite();
  TestTheKeys();
  std::cout << (gCases - gFailures) << "/" << gCases << " new account sign-in checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
