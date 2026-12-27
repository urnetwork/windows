// The Team's words: a role, a person, and why a thing can't be done now. The sdk gives
// the ids (sidecar_team_view.go), and decides all that they stand for.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "Sidecar/Core/ReadState.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::account {

// A role; one that no device has verified is said to be unavailable, never guessed.
kit::hstring TeamRole(const std::string& id);
// A role, a group, a tag or a device of the access policy.
kit::hstring AccessChoiceName(const urnet::SidecarTeamAccessChoice& choice);
// What let a device in: the first of the network, another device, a person, or a key that lets
// devices in, on lines of their own. "" where nobody signed it.
kit::hstring LetInWords(const std::optional<urnet::SidecarDeviceLetIn>& letIn);
// A plan's name, "" for one that is not known.
kit::hstring TeamTier(const std::string& id);

// A person's name: their address, else that there is none. It is never an id, which
// stands in the second line.
kit::hstring PersonName(const std::string& email);
// The start of an id, which tells two without an address apart: "ID 1a2b3c4d".
kit::hstring ShortId(const std::string& id);
// The same for a person without an address, "" for one with an address.
kit::hstring PersonId(const std::string& email, const std::string& id);

// Why a thing can't be done now, "" where nothing is in the way.
kit::hstring TeamReason(const std::string& id);
// What a refusal says: the server's words where it gave some, else the app's own. "" for
// none.
kit::hstring RefusalText(const std::string& errorId, const std::string& message);

// The words of a page over the Team's own read, which failed for `errorId`.
ReadWords TeamReadWords(const std::string& errorId, const kit::hstring& empty = {});
template <class Read>
ReadWords TeamReadWords(const std::optional<Read>& read, const kit::hstring& empty = {}) {
  return TeamReadWords(read ? read->error_id : std::string(), empty);
}

// "7 days", in the person's language.
kit::hstring DaysText(int64_t days);

// That a yes to the first device of a person who was invited lets the person into the Team
// too, and as what (decision 1575).
kit::hstring LetsPersonIn(const std::string& email, const std::string& roleId);
// Of a request; "" where the person is in the Team already, and for any other device.
template <class Asked>
kit::hstring LetsPersonIn(const Asked& asked) {
  return asked.invited && !asked.in_team ? LetsPersonIn(asked.invited_email, asked.gives_role_id) : kit::hstring{};
}

}  // namespace urnw::sidecar::account
