// The words of a person's Go apps (DESIGN-UI.md T13, T73 to T77), for the ids the sdk gives
// (sidecar_go_app*.go). An area, an audience or an answer that this build has no words for
// keeps its own name: nothing may hide it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Core/ReadState.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// What a page about Go apps says of a read. Where no core of this device can have them
// yet, that is what it says.
ReadWords GoAppReadWords(const std::optional<urnet::SidecarReadState>& read, const hstring& empty,
                         const hstring& failed, const hstring& unavailable);

// The same of a Go app's log on `deviceName`, looked through for `search`.
ReadWords GoAppLogWords(const std::optional<urnet::SidecarReadState>& read, const std::string& deviceName,
                        const std::string& search);

// ---- what it does ----

hstring GoAppStateWords(const std::string& stateId);
// The mark beside those words. `away`: the state is an old one, of a device that is off.
kit::Dot GoAppDot(const std::string& stateId, bool away);
// What it does on one device. There it waits for the device, not for the person.
hstring GoAppRunWords(const urnet::SidecarGoAppRun& run);
// "This device", or the device's own name.
hstring GoAppDeviceName(const std::string& name, bool thisDevice);
// Names in a sentence, one after the other.
std::wstring NamesInSentence(const std::optional<urnet::StringList>& names);
// "As of 9 min ago", of a device that is off. "" for one that is on.
hstring GoAppSeenWords(int64_t seenAtMillis);
// "Until Dec 29, 07:00". "" for no end.
hstring GoAppUntilWords(int64_t atMillis);
// "Errors (3)"
hstring GoAppErrorsWords(int64_t count);

// ---- what it may do ----

// What a file is able to use, as a sentence.
hstring GoAppAreaWords(const std::optional<urnet::SidecarGoAppArea>& area);
// The connections that the sdk has no ids for yet: it gives their own names under `other`.
inline constexpr const char* kGoAppAreaInternet = "internet";
inline constexpr const char* kGoAppAreaListen = "listen";
inline constexpr const char* kGoAppAreaNet = "net";
// An area's own name, also where the sdk only passes it on.
std::string GoAppAreaName(const std::optional<urnet::SidecarGoAppArea>& area);
hstring GoAppAccessWords(const std::string& accessId);
// What a permission is for, and what it lets the Go app do with that, where and until when.
hstring GoAppPermissionTitle(const urnet::SidecarGoAppPermission& permission);
hstring GoAppPermissionFacts(const urnet::SidecarGoAppPermission& permission);
// Who may open an address.
hstring GoAppAudienceWords(const std::string& audienceId);
// What it asks for, by its name and the thing's.
hstring GoAppAskWords(const std::string& name, const urnet::SidecarGoAppQuestion& question);

// ---- what went wrong, and what a build does ----

// Why the last thing asked for was not done, with the core's own words where the sdk has
// none for it. "" for nothing, and for an amount, which its field says.
hstring GoAppProblemWords(const urnet::SidecarGoAppSnapshot& page);
// Why none was made, for another reason than its name. "" for nothing.
hstring GoAppMakeProblemWords(const urnet::SidecarGoAppMake& make);
// Why the app's compiler wasn't removed. "" for nothing.
hstring GoCompilerProblemWords(const urnet::SidecarGoCompilerSnapshot& compiler);
// What a build does now. "" for none.
hstring GoAppPhaseWords(const urnet::SidecarGoAppBuild& build);

}  // namespace urnw::sidecar::bot
