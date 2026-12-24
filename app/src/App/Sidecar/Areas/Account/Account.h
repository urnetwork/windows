// Account's sidecar pages, each added by its own file.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::account {

// The Team's pages. Those with a DESIGN-UI.md id go by it.
inline constexpr const char* kTeam = "TM1";
inline constexpr const char* kTeamNetworks = "team_networks";
inline constexpr const char* kTeamPeople = "team_people";
inline constexpr const char* kTeamAdd = "TM2";
inline constexpr const char* kTeamJoin = "team_join";
inline constexpr const char* kTeamWaiting = "TM3";
inline constexpr const char* kTeamAuthKeys = "TM4";
inline constexpr const char* kTeamOauthClients = "team_oauth_clients";
inline constexpr const char* kTeamSignIn = "TM8";
inline constexpr const char* kTeamDomains = "TM9";
inline constexpr const char* kTeamAudit = "team_audit";
inline constexpr const char* kTeamWebhooks = "team_webhooks";
// a device of the person's own that asks to be let in; its argument is
// "<approval id>/<sidecar id>"
inline constexpr const char* kDeviceApproval = "device_approval";

void AddConnectedApps(Areas& areas);
void AddTeam(Areas& areas);
void AddTeamPeople(Areas& areas);
void AddTeamAccess(Areas& areas);
void AddTeamJoin(Areas& areas);
void AddTeamWaiting(Areas& areas);
void AddTeamSignIn(Areas& areas);
void AddTeamDomains(Areas& areas);
void AddTeamAudit(Areas& areas);

}  // namespace urnw::sidecar::account
