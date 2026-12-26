// A change of the Team that waits for the signatures of more admins (TM7): what it does,
// who signed it, and when it ends. One that this version of the app has no words for says
// so, and is never guessed.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <vector>

#include "Sdk.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::account {

// Whom or what a thing is about: a person by their address, a device by its name.
kit::hstring SubjectName(const urnet::SidecarTeamAccessSubject& subject);
// Beside it: whose device, and an id where nothing else names it.
kit::hstring SubjectFacts(const urnet::SidecarTeamAccessSubject& subject);

// What the change does, in few words.
kit::hstring ChangeTitle(const urnet::SidecarTeamAccessChange& change);
// Whether this app has words for it. Nobody is asked to sign what they can't read.
bool SaysChange(const urnet::SidecarTeamAccessChange& change);
// "2 of 3 signatures"
kit::hstring SignaturesLine(const urnet::SidecarTeamAccessChange& change);
// In a list: whom it is about, and how far it is.
kit::hstring ChangeLine(const urnet::SidecarTeamAccessChange& change);
// What it changes, all of it.
kit::Facts ChangeFacts(const urnet::SidecarTeamAccessChange& change);
// What to know about it besides.
std::vector<kit::hstring> ChangeNotes(const urnet::SidecarTeamAccessChange& change);
// When it ends by itself, "" where that isn't known.
kit::hstring ChangeEnds(const urnet::SidecarTeamAccessChange& change);
// Who signed it, a row for each.
kit::Group SignerRows(const urnet::SidecarTeamAccessChange& change);
// Why the person can't sign it here, "" where nothing is in the way.
kit::hstring ChangeReason(const urnet::SidecarTeamAccessChange& change);

}  // namespace urnw::sidecar::account
