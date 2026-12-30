// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/GitWords.h"

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

using kit::hstring;
using pages::Loc;

hstring GitRefusalWords(const std::string& id, const std::string& hostName,
                        const std::optional<urnet::SidecarGitFingerprint>& shown) {
  if (id == urnet::SidecarGitRefusedHostChanged) {
    const hstring changed = Say("git_refused_host_changed", InSentence(PathText(hostName)));
    return shown ? Paragraphs({changed, GitFingerprintText(*shown)}) : changed;
  }
  if (id == urnet::SidecarGitRefusedAddress) return Loc("git_refused_address");
  if (id == urnet::SidecarGitRefusedAddressNotSsh) return Loc("git_refused_address_not_ssh");
  if (id == urnet::SidecarGitRefusedCantRead) return Loc("git_refused_cant_read");
  if (id == urnet::SidecarGitRefusedDevice) return Loc("git_refused_device");
  if (id == urnet::SidecarGitRefusedHostKnown) return Loc("git_refused_host_known");
  if (id == urnet::SidecarGitRefusedHostUnknown) return Loc("git_refused_host_unknown");
  if (id == urnet::SidecarGitRefusedKeyNotPrivate) return Loc("git_refused_key_not_private");
  if (id == urnet::SidecarGitRefusedKeyPassphrase) return Loc("git_refused_key_passphrase");
  if (id == urnet::SidecarGitRefusedKeyPublic) return Loc("git_refused_key_public");
  if (id == urnet::SidecarGitRefusedKeyWaiting) return Loc("git_refused_key_waiting");
  if (id == urnet::SidecarGitRefusedKeyWeak) return Loc("git_refused_key_weak");
  if (id == urnet::SidecarGitRefusedMaxCount) return Loc("git_refused_max_count");
  if (id == urnet::SidecarGitRefusedName) return Loc("git_refused_name");
  if (id == urnet::SidecarGitRefusedNetwork) return Loc("git_refused_network");
  if (id == urnet::SidecarGitRefusedNoKey) return Loc("git_refused_no_key");
  if (id == urnet::SidecarGitRefusedNotEnrolled) return Loc("git_refused_not_enrolled");
  if (id == urnet::SidecarGitRefusedNotFound) return Loc("git_refused_not_found");
  if (id == urnet::SidecarGitRefusedOff) return Loc("git_refused_off");
  if (id == urnet::SidecarGitRefusedOwnConnection) return Loc("git_refused_own_connection");
  if (id == urnet::SidecarGitRefusedOwnOff) return Loc("git_refused_own_off");
  if (id == urnet::SidecarGitRefusedOwnUnneeded) return Loc("git_refused_own_unneeded");
  if (id == urnet::SidecarGitRefusedPolicyUnread) return Loc("git_refused_policy_unread");
  if (id == urnet::SidecarGitRefusedUnavailable) return Loc("git_refused_unavailable");
  if (id == urnet::SidecarGitRefusedUnreachable) return Loc("git_refused_unreachable");
  if (id == urnet::SidecarGitRefusedWhichKey) return Loc("git_key_choose");
  if (id == urnet::SidecarGitRefusedWrongPassphrase) return Loc("git_refused_wrong_passphrase");
  if (id == urnet::SidecarViewUpdateRequired) return Loc("ur_older_than_app");
  return Loc("something_went_wrong");
}

bool GitNoticeIsDone(const std::string& id) {
  return !id.empty() && id != urnet::SidecarGitNoticeRefused && id != urnet::SidecarGitNoticeCheck;
}

hstring GitNoticeWords(const urnet::SidecarGitSnapshot& now) {
  const std::string& id = now.notice_id;
  const std::wstring name = InSentence(PathText(now.notice_name));
  if (id == urnet::SidecarGitNoticePersonSaved || id == urnet::SidecarGitNoticeRepositoryKey) {
    return Loc("agent_prefs_saved");
  }
  if (id == urnet::SidecarGitNoticePersonNoAddress) return Loc("git_address_not_made");
  if (id == urnet::SidecarGitNoticeKeyRemoved) return Loc("git_key_removed");
  if (id == urnet::SidecarGitNoticeHostAdded || id == urnet::SidecarGitNoticeRepositoryAdded) {
    return Say("git_added", name);
  }
  if (id == urnet::SidecarGitNoticeHostIsThere) return Say("git_is_there", name);
  if (id == urnet::SidecarGitNoticeHostRemoved || id == urnet::SidecarGitNoticeRepositoryRemoved) {
    return Say("git_removed", name);
  }
  if (id == urnet::SidecarGitNoticeRefused) {
    const std::string& host = now.notice_host_name.empty() ? now.notice_name : now.notice_host_name;
    return GitRefusalWords(now.refusal_id, host, now.notice_fingerprint);
  }
  if (id == urnet::SidecarGitNoticeCheck) return Loc("git_check");
  return {};
}

hstring GitFingerprintText(const urnet::SidecarGitFingerprint& fingerprint) {
  return PathText(fingerprint.type_name + " " + fingerprint.text);
}

hstring GitKeyName(const urnet::SidecarGitKey& key) {
  if (!key.name.empty()) return NameText(key.name);
  if (key.fingerprint && !key.fingerprint->type_name.empty()) return NameText(key.fingerprint->type_name);
  return Loc("git_key");
}

hstring GitKeyLine(const urnet::SidecarGitKey& key) {
  if (key.unread) return Loc("git_refused_cant_read");
  if (const auto& former = ValuesOf(key.former_device_names); !former.empty()) {
    return former.front().empty() ? Loc("git_key_former_unnamed") : Say("git_key_former", InSentence(former.front()));
  }
  return key.here ? hstring{} : Loc("git_refused_key_waiting");
}

}  // namespace urnw::sidecar::bot
