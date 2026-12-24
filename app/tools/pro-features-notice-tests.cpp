// Executable spec for what the app does with the sdk's Pro features decisions
// (App/ProFeaturesNotice.h): the words for each prompt, the device list's
// notice and its Get Pro, and when a balance read is the purchase that reads the
// network's proxies again. The decisions themselves (the prompt, when the main
// window's notice shows, the dismissal) are the sdk's, tested there. So are
// what the server's word on hosted proxies means; the words, the Settings row
// and the benefits sentence for each are here. Run on any
// host with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App pro-features-notice-tests.cpp -o /tmp/pro-features-notice-tests && /tmp/pro-features-notice-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <optional>
#include <string>

#include "ProFeaturesNotice.h"

using namespace urnw::profeatures;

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

// The keys a prompt reads, as "title/body", or "" for no words.
std::string KeysOf(const std::optional<Words>& words) {
  if (!words) return std::string();
  return std::string(words->titleKey) + "/" + words->messageKey;
}

void TestTheWords() {
  Check(KeysOf(WordsFor(kPromptUpgrade)) == "pro_features_in_use/pro_features_upgrade_message",
        "before enforcement: Pro features in use, and an upgrade keeps them working");
  Check(KeysOf(WordsFor(kPromptStopped)) == "pro_features_stopped/pro_features_stopped_message",
        "after enforcement: SOCKS and WireGuard stopped working, and an upgrade turns them back on");
  Check(!WordsFor(kPromptNone), "no prompt: nothing shows");
  Check(!WordsFor("removed_later"), "a prompt this app has no words for: nothing shows");
  Check(!WordsFor("Upgrade") && !WordsFor(" upgrade"), "the sdk's spelling only");
}

void TestHostedProxiesArePartOfPro() {
  const std::optional<Words> stoppedGrace = WordsFor(kPromptStoppedGrace);
  Check(KeysOf(stoppedGrace) == "pro_features_stopped/pro_features_stopped_grace_message" &&
            stoppedGrace->dated,
        "SOCKS, WireGuard and OpenVPN stopped, and HTTP and HTTPS work until the date");
  const std::optional<Words> grace = WordsFor(kPromptHostedGrace);
  Check(KeysOf(grace) == "hosted_proxies/hosted_proxies_grace" && grace->dated,
        "in grace: the network's works until the date");
  const std::optional<Words> required = WordsFor(kPromptHostedProRequired);
  Check(KeysOf(required) == "hosted_proxies/hosted_proxies_pro_required_message" && !required->dated,
        "after it: hosted proxies are part of Pro, upgrade to use them again, and no date");
  Check(stoppedGrace->namesEmbedPlan && grace->namesEmbedPlan && required->namesEmbedPlan,
        "each names the Embed plan for someone running many");
  Check(!WordsFor(kPromptUpgrade)->namesEmbedPlan && !WordsFor(kPromptStopped)->namesEmbedPlan &&
            !WordsFor(kPromptUpgrade)->dated && !WordsFor(kPromptStopped)->dated,
        "before the server's word: today's words alone");
}

void TestTheNoticeChangesWithItsDate() {
  const Notice shown{kPromptHostedGrace, 1896091200000};
  Check(shown == Notice{kPromptHostedGrace, 1896091200000}, "the same notice is no change");
  Check(!(shown == Notice{kPromptHostedGrace, 1896091201000}), "a later date is one");
  Check(!(shown == Notice{kPromptHostedProRequired, 0}), "the end of grace is one");
  Check(Notice{} == Notice{kPromptNone, 0}, "nothing shows until a prompt comes");
}

void TestTheSettingsRow() {
  Check(std::string(EntryNoteKey(kEntryUnchanged)) == "use_on_tv_console_router_note" &&
            !EntryOpensUpgrade(kEntryUnchanged),
        "an older server, offline or signed out: today's note and the page");
  Check(std::string(EntryNoteKey(kEntrySite)) == "opens_ur_io_in_browser" &&
            !EntryOpensUpgrade(kEntrySite),
        "included or in grace: the page, and no plan named beside the link");
  Check(std::string(EntryNoteKey(kEntryUpgrade)) == "hosted_proxies_pro_required" &&
            EntryOpensUpgrade(kEntryUpgrade),
        "part of Pro and the account has none: the app's Get Pro");
  Check(std::string(EntryNoteKey("added_later")) == "use_on_tv_console_router_note" &&
            !EntryOpensUpgrade("added_later"),
        "an entry this app does not know: as before");
  Check(HostedProxies{} == HostedProxies{kEntryUnchanged, false}, "as before until the first read");
}

void TestTheBenefits() {
  Check(std::string(BenefitsKey(false)) == "pro_benefits_tooltip", "today's sentence");
  Check(std::string(BenefitsKey(true)) == "pro_benefits_with_extension",
        "part of Pro: hosted proxies and the browser extension, not more of them");
}

void TestTheDeviceList() {
  const std::optional<ListNotice> upgrade = ListNoticeFor(kPromptUpgrade, false);
  Check(upgrade && KeysOf(upgrade->words) == "pro_features_in_use/pro_features_upgrade_message" &&
            upgrade->offersUpgrade,
        "the account's list: the same words, with Get Pro");
  const std::optional<ListNotice> stopped = ListNoticeFor(kPromptStopped, false);
  Check(stopped && KeysOf(stopped->words) == "pro_features_stopped/pro_features_stopped_message" &&
            stopped->offersUpgrade,
        "after enforcement too");
  const std::optional<ListNotice> signIn = ListNoticeFor(kPromptUpgrade, true);
  Check(signIn && KeysOf(signIn->words) == "pro_features_in_use/pro_features_upgrade_message" &&
            !signIn->offersUpgrade,
        "a refused sign-in's list says it, with nothing to buy with");
  Check(!ListNoticeFor(kPromptNone, false) && !ListNoticeFor(kPromptNone, true),
        "no prompt: no notice above the list");
  Check(!ListNoticeFor("removed_later", false), "no words: no notice above the list");
  const std::optional<ListNotice> required = ListNoticeFor(kPromptHostedProRequired, false);
  Check(required && KeysOf(required->words) == "hosted_proxies/hosted_proxies_pro_required_message" &&
            required->offersUpgrade && !ListNoticeFor(kPromptHostedProRequired, true)->offersUpgrade,
        "hosted proxies are part of Pro: the same words, with Get Pro for the account's list");
}

void TestAPurchaseReadsTheProxiesAgain() {
  Check(PlanTurnedPro(true, false, true, true), "free, then Pro: read the proxies again");
  Check(!PlanTurnedPro(false, false, true, true),
        "the first read of a sign-in finding Pro: the controller read them at its start");
  Check(!PlanTurnedPro(true, true, true, true), "Pro all along");
  Check(!PlanTurnedPro(true, false, true, false), "still free");
  Check(!PlanTurnedPro(true, true, true, false), "a lapse is no purchase");
  Check(!PlanTurnedPro(true, false, false, true), "a read that did not load says nothing");
}

}  // namespace

int main() {
  TestTheWords();
  TestHostedProxiesArePartOfPro();
  TestTheNoticeChangesWithItsDate();
  TestTheSettingsRow();
  TestTheBenefits();
  TestTheDeviceList();
  TestAPurchaseReadsTheProxiesAgain();
  std::cout << (gCases - gFailures) << "/" << gCases << " pro features notice checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
