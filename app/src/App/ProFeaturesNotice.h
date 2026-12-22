// The network's Pro features in use, as the app shows them (owner, 2026-11-11):
// SOCKS and WireGuard hosted proxies are part of Pro (pro.yml), and a network
// without Pro whose proxies hold them is told so before the server's
// enforce_features switch turns on, and what stopped once it is on. Nothing
// disconnects and nothing holds a connect back: HTTP and HTTPS proxies keep
// working, and so does this device.
//
// What to say and when the main window says it are the sdk's decisions, the
// same on every platform: ProFeaturesStatus.Prompt (pro_features_status.go),
// which the device list shows from its snapshot's ProFeatures, and the
// ProFeaturesViewController's MainPrompt, which the main window's notice shows.
// The controller reads GET /network/proxies at its start, hourly and at each
// refresh, alerts once per sign-in and holds a dismissal while the prompt stays
// the same; AppController opens one per sign-in. This header holds only what the
// app does with them: the words for a prompt, whether the device list offers
// Get Pro, and when a balance read is the purchase that reads the proxies again.
// Pure, with no WinRT or sdk header, so tools/pro-features-notice-tests.cpp runs
// it on any host.
//
// Once the server reports hosted proxies as a whole as part of Pro, the notice
// says that instead: until when the network's works, or that it needs Pro (sdk
// hosted_proxies_status.go). The same status says what the Settings row that
// leads to them reads and opens, and which benefits sentence the Get Pro sheet
// shows. ProFeaturesNoticeText.h fills in the date and makes the Embed plan's
// link.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace urnw::profeatures {

// The sdk's spellings (sdk pro_features_status.go), here so this header needs no
// sdk header; tests/pro_features_notice_test.go holds them to urnetwork_sdk.hpp.
inline constexpr const char* kPromptNone = "";
inline constexpr const char* kPromptUpgrade = "upgrade";
inline constexpr const char* kPromptStopped = "stopped";
// SOCKS, WireGuard and OpenVPN stopped, and HTTP and HTTPS work until a date
inline constexpr const char* kPromptStoppedGrace = "stopped_grace";
// hosted proxies are moving to Pro, and the network's works until a date
inline constexpr const char* kPromptHostedGrace = "hosted_proxies_grace";
// hosted proxies are part of Pro
inline constexpr const char* kPromptHostedProRequired = "hosted_proxies_pro_required";
// HostedProxiesStatus.Entry: the Settings row as before the server's word, with
// a note that names no plan, and opening the app's Get Pro
inline constexpr const char* kEntryUnchanged = "";
inline constexpr const char* kEntrySite = "site";
inline constexpr const char* kEntryUpgrade = "upgrade";
// where someone running many proxies asks about the Embed plan
inline constexpr const char* kEmbedAddress = "ur.io/embed";

// The words: a title and a body for each prompt, each looked up here and
// nowhere else. Before enforcement, SOCKS and WireGuard are part of Pro and an
// upgrade keeps them working; after it, they stopped and an upgrade turns them
// back on. The buttons beside them are the store's get_pro, manage_devices and
// close, as the client limit notice's are.
inline constexpr const char* kUpgradeTitleKey = "pro_features_in_use";
inline constexpr const char* kUpgradeMessageKey = "pro_features_upgrade_message";
inline constexpr const char* kStoppedTitleKey = "pro_features_stopped";
inline constexpr const char* kStoppedMessageKey = "pro_features_stopped_message";
inline constexpr const char* kStoppedGraceMessageKey = "pro_features_stopped_grace_message";
inline constexpr const char* kHostedTitleKey = "hosted_proxies";
inline constexpr const char* kHostedGraceMessageKey = "hosted_proxies_grace";
inline constexpr const char* kHostedProRequiredMessageKey = "hosted_proxies_pro_required_message";
// The Settings row's, which also stands where the account never had a proxy: the
// message's first sentence, without the call to upgrade.
inline constexpr const char* kHostedProRequiredNoteKey = "hosted_proxies_pro_required";
// One line under a notice about hosted proxies as a whole: the Embed plan, for
// someone running many, a link to kEmbedAddress. The Microsoft Store lets a PC
// app that is no game sell and link outside it (its policy 10.8.1), so every
// Windows build shows it.
inline constexpr const char* kEmbedPlanKey = "embed_plan_many_proxies";

// What the main window's notice shows: the sdk's MainPrompt, and the date its
// words name, unix epoch milliseconds as the server sent it, 0 for none.
struct Notice {
  std::string prompt;
  std::int64_t endTimeMillis = 0;
  bool operator==(const Notice&) const = default;
};

struct Words {
  const char* titleKey = nullptr;
  const char* messageKey = nullptr;
  // the message has one placeholder, the day hosted proxies stop
  bool dated = false;
  // the Embed plan's line stands under it
  bool namesEmbedPlan = false;
};

// nullopt for no prompt, and for a prompt this app has no words for: a notice
// it cannot word does not show.
inline std::optional<Words> WordsFor(const std::string& prompt) {
  if (prompt == kPromptUpgrade) return Words{kUpgradeTitleKey, kUpgradeMessageKey, false, false};
  if (prompt == kPromptStopped) return Words{kStoppedTitleKey, kStoppedMessageKey, false, false};
  if (prompt == kPromptStoppedGrace) return Words{kStoppedTitleKey, kStoppedGraceMessageKey, true, true};
  if (prompt == kPromptHostedGrace) return Words{kHostedTitleKey, kHostedGraceMessageKey, true, true};
  if (prompt == kPromptHostedProRequired)
    return Words{kHostedTitleKey, kHostedProRequiredMessageKey, false, true};
  return std::nullopt;
}

// The notice above the device list, from its snapshot's ProFeatures.Prompt. It
// has no close control: the list shows the prompt whatever the main window's
// notice does. Get Pro is offered unless the list is the one of a sign-in the
// client limit refused, which has no signed-in account to buy with (that list
// offers no Get Pro for the limit either).
struct ListNotice {
  Words words;
  bool offersUpgrade = true;
};

inline std::optional<ListNotice> ListNoticeFor(const std::string& prompt, bool forSignIn) {
  const std::optional<Words> words = WordsFor(prompt);
  if (!words) return std::nullopt;
  return ListNotice{*words, !forSignIn};
}

// What the server reports of hosted proxies (the sdk's HostedProxiesStatus), for
// the Settings row that leads to them and the Get Pro sheet. As before the
// server reports it until the first read, and signed out.
struct HostedProxies {
  // kEntryUnchanged, kEntrySite or kEntryUpgrade
  std::string entry;
  // hosted proxies are part of Pro: no text may say the free plan has one
  bool partOfPro = false;
  bool operator==(const HostedProxies&) const = default;
};

// The Settings row's note. Once hosted proxies are part of Pro the page the row
// opens sells it, so the note names no plan beside the link, the same words as
// the store apps'. An entry this app does not know reads as before.
inline const char* EntryNoteKey(const std::string& entry) {
  if (entry == kEntrySite) return "opens_ur_io_in_browser";
  if (entry == kEntryUpgrade) return kHostedProRequiredNoteKey;
  return "use_on_tv_console_router_note";
}

// The row opens the app's Get Pro in place of the page: the account needs Pro
// for a hosted proxy.
inline bool EntryOpensUpgrade(const std::string& entry) { return entry == kEntryUpgrade; }

// The Get Pro sheet's benefits sentence.
inline const char* BenefitsKey(bool hostedProxiesPartOfPro) {
  return hostedProxiesPartOfPro ? "pro_benefits_with_extension" : "pro_benefits_tooltip";
}

// The plan turned Pro in this sign-in (a balance read before it, not Pro, and
// one after it, Pro): a purchase, after which the controller reads the proxies
// again, so the notice goes once the server reads the plan as Pro rather than
// at the next hourly read. Never on the first read of a sign-in: the controller
// read them when it started.
inline bool PlanTurnedPro(bool wasLoaded, bool wasPro, bool isLoaded, bool isPro) {
  return wasLoaded && !wasPro && isLoaded && isPro;
}

}  // namespace urnw::profeatures
