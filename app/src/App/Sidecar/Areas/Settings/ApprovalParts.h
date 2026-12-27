// What an approval says by ids (decision 1161), as items of a page or of a card in a run:
// what a yes means, what to look out for, why this device takes none, and the lines of
// what is asked. A note, a line or a value this build has no words for shows the core's
// English, and none is left out.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::settings {

using ApprovalNotes = std::optional<urnet::SidecarApprovalNoteList>;
using ApprovalFields = std::optional<urnet::SidecarApprovalFieldList>;

// A note's sentence, without what the request itself holds.
kit::hstring ApprovalNoteText(const urnet::SidecarApprovalNote& note);
std::vector<kit::hstring> ApprovalNoteTexts(const ApprovalNotes& notes);

// The sentences in the page's own voice, and those that warn. What a sentence is about,
// a link or an address, stands under it with its name.
void AddApprovalMeanings(std::vector<kit::Item>& items, const std::string& key, const ApprovalNotes& notes);
void AddApprovalWarnings(std::vector<kit::Item>& items, const std::string& key, const ApprovalNotes& notes);

// One line. A line that changes something says what it was before.
kit::Fact ApprovalFact(const urnet::SidecarApprovalField& field);
// The lines after `facts`, which begin their first card. A text of several lines, and one
// that an agent or a stranger wrote, stands by itself under its name.
void AddApprovalLines(std::vector<kit::Item>& items, const std::string& key, const ApprovalFields& fields,
                      kit::Facts facts = {});

// What a yes means, what to look out for and the lines, each item's key with `key` before
// it. `outsideSaid`: that the agent read text from outside stands over them already.
void AddApprovalAsked(std::vector<kit::Item>& items, const std::string& key, const ApprovalNotes& meanings,
                      const ApprovalNotes& warnings, const ApprovalFields& fields, bool outsideSaid,
                      kit::Facts facts = {});
// What is asked, from what a yes means to its last line, as it is read before a decision.
void AddApprovalRequest(std::vector<kit::Item>& items, const urnet::SidecarApprovalDetail& detail);
// What a teammate asks for in one of the person's repositories, by its names. Whether they
// say it all: the request's own lines have ids, and stay where they don't.
bool ApprovalIsNamed(const urnet::SidecarApprovalDetail& detail);
// What a yes takes from the teammate, who has access already, and that they would have less.
// It stands directly over the buttons.
void AddApprovalReplaces(std::vector<kit::Item>& items, const urnet::SidecarApprovalAccess& access);
// The same for one of the person's sessions, and what it can't and can do for the teammate.
void AddApprovalSessionTerms(std::vector<kit::Item>& items, const urnet::SidecarApprovalAgent& session);
// What stands over the buttons while some of the page is out of sight: why there is no
// Approve, or all that the item and its events warn of.
std::vector<kit::hstring> ApprovalWarningsOf(const urnet::SidecarApprovalDetail& detail);

// Whether the lines and notes say all that is asked. Where they don't, the text the core
// made of it is shown too: an older `ur`, or a kind that is not in words yet.
template <class T>
bool ApprovalIsWorded(const T& approval) {
  if constexpr (requires { approval.worded; }) {
    return approval.worded;
  } else {
    return false;
  }
}

// All that a person decides by: with another word in it, it is another request. Not what
// they set on the page, and not what passes by itself, such as when a device was last seen.
std::string ApprovalAsked(const urnet::SidecarApprovalDetail& detail);

}  // namespace urnw::sidecar::settings
