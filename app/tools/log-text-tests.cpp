// Executable spec for what the log keeps of a text the app did not write
// (App/LogText.h): the words of an sdk's or a wallet's error without the addresses in
// it, and a sign-in provider's error code without its sentence. Run against the same
// header the app compiles, on any host with a C++20 compiler.
//
//   c++ -std=c++20 -I ../src/App log-text-tests.cpp -o /tmp/log-text-tests && /tmp/log-text-tests
//
// Every address below is made up and obviously so (one character repeated).
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>
#include <vector>

#include "LogText.h"

using urnw::LogCode;
using urnw::LogText;

namespace {

int gFailures = 0;
int gCases = 0;

void CheckEq(const std::string& expected, const std::string& actual, const std::string& what) {
  ++gCases;
  if (expected != actual) {
    ++gFailures;
    std::cout << "  FAIL " << what << ": expected \"" << expected << "\", got \"" << actual << "\"\n";
  }
}

const std::string kColdkey = "5" + std::string(47, 'C');
const std::string kGasKey = "0x" + std::string(40, 'a');

void TestAnAddressIsShortenedAndTheWordsStay() {
  CheckEq("needs_gas: the gas key ... has no TAO; send a little TAO to ...",
          LogText("needs_gas: the gas key " + kGasKey + " has no TAO; send a little TAO to " + kColdkey),
          "a claim without gas");
  CheckEq("Get \"https://host.example/sn/ledger/account?coldkey=...&partial=true\": dial tcp: i/o timeout",
          LogText("Get \"https://host.example/sn/ledger/account?coldkey=" + kColdkey +
                  "&partial=true\": dial tcp: i/o timeout"),
          "a request's url");
  CheckEq("coldkey \"...\" is not ...", LogText("coldkey \"" + kGasKey + "\" is not " + kColdkey), "two in one text");
  CheckEq("Unable to retrieve keypair '...'", LogText("Unable to retrieve keypair '" + kColdkey + "'"),
          "a wallet's own words");
  CheckEq("...", LogText(kColdkey), "an address alone");
}

void TestTheShortestAddressIsShortened() {
  CheckEq("...", LogText(std::string(32, 'S')), "32 characters, the shortest Solana address");
  CheckEq(std::string(31, 'S'), LogText(std::string(31, 'S')), "31 characters are a word");
}

void TestATextWithoutAnAddressIsKept() {
  const std::vector<std::string> texts = {
      "",
      "chain_rpc_unreachable: http 502 from https://rpc.example",
      "claims_for_epoch_expired",
      "a win of client 00000000-0000-0000-0000-000000000000",
      "caf\xc3\xa9 :: ()",
  };
  for (const std::string& text : texts) CheckEq(text, LogText(text), "as it came");
}

void TestAProvidersErrorIsItsCode() {
  CheckEq("access_denied", LogCode("access_denied"), "the person backed out");
  CheckEq("not_configured", LogCode("not_configured"), "the server's own code");
  const std::vector<std::string> texts = {
      "Google rejected the sign-in: invalid_grant (someone@example.com is not allowed).",
      "someone@example.com",
      "some_one@example.com",
      "someone",
      "15555550100",
      "access_denied: someone",
      "Access_Denied",
      "access_denied\n[ERROR] forged",
      "",
      std::string(65, '_'),
      kGasKey,
  };
  for (const std::string& text : texts) CheckEq("text not logged", LogCode(text), "\"" + text + "\"");
}

}  // namespace

int main() {
  TestAnAddressIsShortenedAndTheWordsStay();
  TestTheShortestAddressIsShortened();
  TestATextWithoutAnAddressIsKept();
  TestAProvidersErrorIsItsCode();
  if (gFailures > 0) {
    std::cout << gFailures << " of " << gCases << " log text checks failed\n";
    return 1;
  }
  std::cout << gCases << " log text checks passed\n";
  return 0;
}
