// Executable spec for what the app does with the sdk's client limit decisions
// (App/ClientLimitNotice.h): when the connect screen's notice shows and what it
// offers, what the tray does for each of the notice tracker's actions, when an
// upgrade ends the hold, and the words a refused sign-in shows: the free plan's
// body names the free plan's limit, through the store's plural rule. The decisions
// themselves (the prompt, the tracker) are the sdk's, tested there. Run on any
// host with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App client-limit-notice-tests.cpp -o /tmp/client-limit-notice-tests && /tmp/client-limit-notice-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include "ClientLimitNotice.h"

// The store's lookups (Localization.h), as the spec reads them: which lookup
// ran, for which key, and with which count. The app's own run MRT and the CLDR
// rule over the generated catalogs.
namespace urnw {
std::wstring Localized(std::string_view key) {
  return L"plain:" + std::wstring(key.begin(), key.end());
}
std::wstring Plural(std::string_view key, int64_t count) {
  return L"plural:" + std::wstring(key.begin(), key.end()) + L":" + std::to_wstring(count);
}
}  // namespace urnw

using namespace urnw::clientlimit;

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

Reading HeldWith(const std::string& prompt) {
  return Reading{.status = kStatusExceeded, .retryTimeMillis = 1, .prompt = prompt};
}

void TestTheNoticeFollowsTheHoldAndTheRequest() {
  Check(!NoticeFor(std::nullopt, true), "no reading: no notice");
  Check(!NoticeFor(Reading{}, true), "a device not held: no notice");
  Check(!NoticeFor(HeldWith(kPromptUpgrade), false), "held with no connection requested: no notice");
  Check(NoticeFor(HeldWith(kPromptUpgrade), true) == Notice{true, true},
        "held while a connection is requested, on a free plan: the notice offers the upgrade, "
        "on the free plan");
  Check(NoticeFor(HeldWith(kPromptRemoveClient), true) == Notice{false, false},
        "on a plan already at its most devices, Pro at its limit among them: no upgrade");
  Check(NoticeFor(HeldWith(""), true) == Notice{true, false},
        "a device process too old to send a prompt reads as free, without saying the plan");
}

void TestTheWords() {
  Check(std::string(kTitleKey) == "client_limit_reached", "the title");
  Check(kFreePlanConcurrentClients == 2,
        "the free plan connects 2 devices at once (config/all/pro.yml free.concurrent_clients)");
  Check(std::string(MessageKey(Notice{true, true})) == "client_limit_upgrade_message_count",
        "the free plan's body names its limit");
  Check(std::string(MessageKey(Notice{true, false})) == "client_limit_upgrade_message",
        "an upgrade for a plan the prompt does not say names no number");
  Check(std::string(MessageKey(Notice{})) == "client_limit_upgrade_message",
        "the tray's words with no notice name no number");
  Check(std::string(MessageKey(Notice{false, false})) == "client_limit_remove_client_message" &&
            std::string(MessageKey(Notice{false, true})) == "client_limit_remove_client_message",
        "the full plan's body");
}

void TestTheBodysText() {
  Check(MessageText(kFreePlanMessageKey) == L"plural:client_limit_upgrade_message_count:2",
        "the free plan's body is the store's plural of the free plan's limit");
  Check(MessageText(MessageKey(NoticeFor(HeldWith(kPromptUpgrade), true).value())) ==
            L"plural:client_limit_upgrade_message_count:2",
        "the connect screen's notice and the tray's, on the free plan, say 2 devices");
  Check(MessageText(MessageKey(NoticeFor(HeldWith(""), true).value())) ==
            L"plain:client_limit_upgrade_message",
        "with no prompt, the old body");
  Check(MessageText(MessageKey(NoticeFor(HeldWith(kPromptRemoveClient), true).value())) ==
            L"plain:client_limit_remove_client_message",
        "a plan at its most devices: free a slot");
  Check(MessageText("sessions_limit_reached_sign_in") == L"plain:sessions_limit_reached_sign_in",
        "any other key, the session cap's refusal among them, is a plain lookup");
}

void TestTheTray() {
  Check(TrayStepFor(kNoticePost, true) == TrayStep::Alert, "a post in the background alerts");
  Check(TrayStepFor(kNoticeUpdate, true) == TrayStep::Quiet,
        "an update in the background replaces it without a sound");
  Check(TrayStepFor(kNoticePost, false) == TrayStep::None &&
            TrayStepFor(kNoticeUpdate, false) == TrayStep::None,
        "with the window in front, its notice says it and the tray shows nothing");
  Check(TrayStepFor(kNoticeRemove, true) == TrayStep::Withdraw &&
            TrayStepFor(kNoticeRemove, false) == TrayStep::Withdraw,
        "a withdrawal always goes through");
  Check(TrayStepFor("", true) == TrayStep::None, "nothing to do");
}

void TestAnUpgradeEndsTheHold() {
  Check(UpgradeEndsHold(true, false, true, true, true), "free, then Pro, while held: dial again now");
  Check(!UpgradeEndsHold(false, false, true, true, true),
        "the first read of a launch finding Pro is not an upgrade");
  Check(!UpgradeEndsHold(true, true, true, true, true), "Pro all along is not an upgrade");
  Check(!UpgradeEndsHold(true, false, true, true, false), "an upgrade with no hold ends nothing");
  Check(!UpgradeEndsHold(true, false, true, false, true), "still free ends nothing");
}

void TestARefusedSignIn() {
  Check(SignInRefusalToken(std::nullopt) == std::nullopt &&
            SignInRefusalToken(std::string()) == std::nullopt &&
            SignInRefusalToken(std::string("other")) == std::nullopt,
        "any other refusal keeps the server's message");
  const auto upgrade = SignInRefusalToken(std::string(kPromptUpgrade));
  const auto removeClient = SignInRefusalToken(std::string(kPromptRemoveClient));
  Check(upgrade &&
            SignInRefusalMessageKey(*upgrade) == std::string("client_limit_upgrade_message_count") &&
            MessageText(SignInRefusalMessageKey(*upgrade)) ==
                L"plural:client_limit_upgrade_message_count:2",
        "a refusal an upgrade lifts says to upgrade, with the free plan's limit");
  Check(removeClient && SignInRefusalMessageKey(*removeClient) ==
                            std::string("client_limit_remove_client_message"),
        "a refusal only a free slot lifts says to free one");
  Check(SignInRefusalMessageKey("402 Payment Required") == nullptr &&
            SignInRefusalMessageKey("") == nullptr,
        "a raw error is not a token");
}

}  // namespace

int main() {
  TestTheNoticeFollowsTheHoldAndTheRequest();
  TestTheWords();
  TestTheBodysText();
  TestTheTray();
  TestAnUpgradeEndsTheHold();
  TestARefusedSignIn();
  std::cout << (gCases - gFailures) << "/" << gCases << " client limit notice checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
