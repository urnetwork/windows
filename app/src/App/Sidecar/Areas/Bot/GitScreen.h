// Git and sign-ins (DESIGN-UI.md T78 to T84), from Settings, Agents: the name and address
// on the commits of the person's agents, their SSH keys, and the repositories and hosts
// outside URnetwork that agents may use. One key, repository or host is a page beside the
// list or over it; a form, a question and the steps at a host are sheets.
//
// The controller decides everything: what can be changed, what an address is, what is
// asked and in which order. No private key is in anything it says.
//
// The route "T78": "" for the page, or "person" to open it at the name and address.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

inline constexpr char kGitPerson[] = "person";

void AddGit(Areas& areas);

}  // namespace urnw::sidecar::bot
