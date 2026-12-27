// Account's sidecar pages, each added by its own file.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Areas.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::account {

// The Team's pages. Those with a DESIGN-UI.md id go by it.
// the applications that may use the account, under Connected apps
inline constexpr const char* kApplications = "applications";
inline constexpr const char* kTeam = "TM1";
// the person's networks; its argument is the one to ask about by itself, or none
inline constexpr const char* kTeamNetworks = "team_networks";
inline constexpr const char* kTeamPeople = "team_people";
// the repositories that the Team's people show, and asking for access to one
inline constexpr const char* kTeamRepositories = "team_repositories";
// The sessions that people let their Team ask for, and a teammate's while it is used.
inline constexpr const char* kSharedSessions = "team_sessions";
// what the plan costs, and its seats once a Team has it
inline constexpr const char* kTeamPlan = "A4";
inline constexpr const char* kTeamAdd = "TM2";
// whom the Team waits for
inline constexpr const char* kTeamInvites = "team_invites";
inline constexpr const char* kTeamJoin = "team_join";
// this device asks to be let in to the Team that the person joined
inline constexpr const char* kTeamAsk = "team_ask";
inline constexpr const char* kTeamWaiting = "TM3";
// the roles; one of them, a group or a tag opens over them (TM6)
inline constexpr const char* kTeamRoles = "TM5";
// who is in one group of the policy; its argument is the group's key among the roles
inline constexpr const char* kTeamGroup = "team_group";
// a role of the Team's own: what it is and gives access to, and what its people may manage.
// Their argument is the role's key; without one the first begins a new role
inline constexpr const char* kTeamOwnRole = "team_role_edit";
inline constexpr const char* kTeamRights = "team_role_rights";
// the access rules; one of them, a change that waits, and the check open over them
inline constexpr const char* kTeamRules = "TM7";
inline constexpr const char* kTeamAuthKeys = "TM4";
inline constexpr const char* kTeamOauthClients = "team_oauth_clients";
inline constexpr const char* kTeamSignIn = "TM8";
// the roles that follow the groups of that provider
inline constexpr const char* kTeamGroupRoles = "team_group_roles";
inline constexpr const char* kTeamDomains = "TM9";
inline constexpr const char* kTeamAudit = "team_audit";
inline constexpr const char* kTeamWebhooks = "team_webhooks";
// a device of the person's own that asks to be let in; its argument is
// "<approval id>/<sidecar id>"
inline constexpr const char* kDeviceApproval = "device_approval";
// the first set-up of Burner, Bot and Storage here, and a device that waits to be let in
inline constexpr const char* kSetUp = "set_up";
inline constexpr const char* kWaiting = "waiting";
// Settings' row for a later recovery code, by the sdk's id
inline constexpr const char* kRecoveryCode = "recovery_code";
// a device that lost its keys, and the way back to an old device that is kept here, whose
// argument is the old device's id, or "" for whichever the code or the pass opens
inline constexpr const char* kLostKeys = "lost_keys";
inline constexpr const char* kTakeBack = "take_back";
// the storage from an export, for a person whose only device is this one
inline constexpr const char* kRestore = "storage_restore";
// Bridge: the devices with what each offers, a device's endpoints and one endpoint.
inline constexpr const char* kBridge = "BR1";
// files shared by link within the network
inline constexpr const char* kFileLinks = "file_links";
// what is shared with another network; its argument is what is shared next, "" for none
inline constexpr const char* kNetworkShares = "network_shares";
// the public names of a computer of the person's; its argument is the device's id, and after
// it the port that a new one is for (Areas/Bot/BotParts.h's ArgumentOf)
inline constexpr const char* kPublicNames = "BR6";
// a public name's sign-in; its argument is "443 app.example"
inline constexpr const char* kBridgeSignIn = "BR5";

// Who gets in at a public name, "" for one that is not known.
kit::hstring BridgeAudience(const std::string& id);

// In the place of a page that changes the account (urnet::sidecarPageAsksAccountSignIn), while the app
// holds no sign-in to it.
std::shared_ptr<Screen> MakeAccountSignIn(const ScreenContext& context, std::function<void()> signIn);

// Where an Owner whom the Team's own provider keeps out repairs its sign-in, shown alone
// over everything (Shell/LonePage.h). `open` runs once, off the UI thread.
std::shared_ptr<Screen> MakeTeamRepair(const ScreenContext& context,
                                       std::function<urnet::TeamRepairViewController()> open);

void AddAccountSignIn(Areas& areas);
void AddConnectedApps(Areas& areas);
void AddApplications(Areas& areas);
void AddDeletedNetwork(Areas& areas);
// What earlier sign-ins left, asked on the sign-in page (LeftDataPane.h): its samples.
void AddLeftData(Areas& areas);
void AddFileLinks(Areas& areas);
void AddLostKeys(Areas& areas);
void AddNetworkShares(Areas& areas);
void AddPublicNames(Areas& areas);
void AddRestore(Areas& areas);
void AddSetUp(Areas& areas);
void AddTakeBack(Areas& areas);
// The question before a sign-out has no page of its own: only its previews.
void AddSignOutSamples(Areas& areas);
void AddTeam(Areas& areas);
void AddTeamPeople(Areas& areas);
void AddTeamRepositories(Areas& areas);
void AddSharedSessions(Areas& areas);
void AddTeamPlan(Areas& areas);
void AddTeamAccess(Areas& areas);
void AddTeamInvites(Areas& areas);
void AddTeamJoin(Areas& areas);
void AddTeamAsk(Areas& areas);
void AddTeamRoles(Areas& areas);
void AddTeamGroup(Areas& areas);
void AddTeamOwnRole(Areas& areas);
void AddTeamRules(Areas& areas);
void AddTeamWaiting(Areas& areas);
void AddTeamSignIn(Areas& areas);
void AddTeamGroupRoles(Areas& areas);
// The page of its repair is in no list: only its previews.
void AddTeamRepairSamples(Areas& areas);
void AddTeamDomains(Areas& areas);
void AddTeamAudit(Areas& areas);
void AddBridge(Areas& areas);
void AddBridgeSignIn(Areas& areas);

}  // namespace urnw::sidecar::account
