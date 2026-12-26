// What a removed device may still open: the accounts and the calendars that it held go on
// working at their services, and the person ends each there. Connected services lists them
// and has a page for each; Other devices leads there.
//
// Nothing here says that an old sign-in has ended unless the service said so, and a list
// that couldn't be read is never shown as if there were none.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Core/ReadState.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::settings {

using Replace = urnet::SidecarConnectionReplace;

// Its service, by the id where the network's policy names it no more.
kit::hstring ReplaceService(const Replace& replace);

// What stands where the list couldn't be read.
ReadWords ReplacesWords();
// Whether the section stands by what was read: with its entries, or with why there are none
// to be seen. Not while it is read, and not where there is nothing.
bool ShowsReplaces(const std::optional<urnet::SidecarReadState>& read);
// The section over a list of its own. `state` stands where it couldn't be read, `busyKey` is
// the entry that is acted on.
void AddReplaces(std::vector<kit::Item>& items, const std::optional<urnet::SidecarReadState>& read,
                 const std::vector<Replace>& replaces, kit::Item state, const std::string& busyKey,
                 std::function<void(const std::string& key)> open);
// The same as one row, which counts them.
void AddReplacesRow(std::vector<kit::Item>& items, const std::optional<urnet::SidecarReadState>& read,
                    const std::vector<Replace>& replaces, kit::Item state, std::function<void()> open);

// What the page of one entry says: whose it was, what still opens it and where that ends.
void AddReplaceWords(std::vector<kit::Item>& items, const Replace& replace);

// Whether its page has Replace, which signs in again, or Set up again.
bool ReplacesHere(const Replace& replace);
bool SetsAgain(const Replace& replace);
// What Replace asks first. Whether it ends the old sign-ins is the sdk's to say: a person's
// own service can end none and name no page where the person would.
kit::hstring ReplaceQuestion(const Replace& replace);

}  // namespace urnw::sidecar::settings
