// The words for what waits for an approval: the acts, kinds, fields and outcomes the
// sdk names by id (sidecar_approvals*.go). An id this build has no words for keeps
// its own name.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "Sidecar/Shell/Words.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::settings {

// "" for an act this build has no words for.
kit::hstring ApprovalActWords(std::string_view action);
// What an item is, in a few words: a request's act, or the kind of another.
kit::hstring ApprovalTitle(const std::string& kind, const std::string& action);
// The name of an act without words, "" for one that has them.
kit::hstring UnnamedApprovalAct(const std::string& kind, const std::string& action);
// Whether this build has a name for the line `label`, and the name; without one, the id.
bool HasApprovalFieldLabel(const std::string& label);
kit::hstring ApprovalFieldLabel(const std::string& label);
// A field's value as a person reads it: a yes or no, a time, or its own words.
kit::hstring ApprovalFieldText(const std::string& label, const std::string& text);
// The same as it stands on a page, with what it was before under it where it `changes`
// that. Each keeps its own order: beside Arabic words a date's parts would change places.
kit::hstring ApprovalFieldValue(const std::string& label, const std::string& text, const std::string& before,
                                bool changes);
// The browsers that letting one in also signs out: the only one with the day it was last used,
// or how many there are and for how many days nobody used them.
struct SignedOut {
  kit::hstring device;
  kit::hstring day;
  int64_t count = 0;
  int64_t days = 0;
};
// The sentence that says so, by its id. "" where this build has no words for the id or misses
// what they name: then the core's own sentence has to stand there.
kit::hstring SignsOutWords(const std::string& id, const SignedOut& out);
// What an event of a calendar write does.
kit::hstring ApprovalOperation(const std::string& operation);
// Before Approve where Windows asks for the person's PIN, face or fingerprint: its prompt
// shows the same code, and a second one may ask for their approval key. "" for a request
// that asks for none.
kit::hstring ApprovalPromptWords(const urnet::SidecarApprovalDetail& detail);
// Why nothing was approved, by a SidecarUnlock* id. "" for a prompt that the person closed.
kit::hstring NotUnlocked(const std::string& unlock);
// What came of the last decision, or why the open item is no longer shown. `unlock`: why
// the computer was not unlocked for it. "" for nothing to say, as for a prompt that the
// person closed.
kit::hstring ApprovalOutcome(const std::string& outcome, const std::string& text, const std::string& unlock,
                             const std::string& closed);

}  // namespace urnw::sidecar::settings
