// The words for git outside URnetwork (DESIGN-UI.md T78 to T85): why something was
// refused, what the last act came to, and a key's name, line and fingerprint.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// A SidecarGitRefused* id. The host of one that shows another key than the confirmed one
// is named, with the key it shows. A later sdk's id has the words of a failure.
kit::hstring GitRefusalWords(const std::string& refusalId, const std::string& hostName = {},
                             const std::optional<urnet::SidecarGitFingerprint>& shown = {});

// Whether a SidecarGitNotice* id says that a change was made, or that there was none to
// make: the form that asked for it closes.
bool GitNoticeIsDone(const std::string& noticeId);
// What the last act came to, "" where another part of the page says it.
kit::hstring GitNoticeWords(const urnet::SidecarGitSnapshot& now);

// A key's kind and fingerprint, whole and left to right.
kit::hstring GitFingerprintText(const urnet::SidecarGitFingerprint& fingerprint);
// What the person calls a key, else its kind.
kit::hstring GitKeyName(const urnet::SidecarGitKey& key);
// What there is to know of a key before its facts, "" for nothing.
kit::hstring GitKeyLine(const urnet::SidecarGitKey& key);

}  // namespace urnw::sidecar::bot
