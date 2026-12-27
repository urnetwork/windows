// Account's sidecar screens: compute balance (T7), team (TM1 on), bridge (BR1 on),
// connected apps (A5) and plans (A6). Its list, A1, is the shell's
// (Shell/AccountList.h).
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/Names.h"
#include "Sidecar/Areas/Compute/Compute.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar {

// Until a page is added its route says it isn't available.
void AddAccount(Areas& areas) {
  account::AddAccountSignIn(areas);
  account::AddConnectedApps(areas);
  account::AddApplications(areas);
  account::AddDeletedNetwork(areas);
  account::AddLeftData(areas);
  account::AddLostKeys(areas);
  account::AddTakeBack(areas);
  account::AddRestore(areas);
  account::AddSetUp(areas);
  account::AddSignOutSamples(areas);
  account::AddTeam(areas);
  account::AddTeamPeople(areas);
  account::AddTeamRepositories(areas);
  account::AddSharedSessions(areas);
  account::AddTeamPlan(areas);
  account::AddTeamAccess(areas);
  account::AddTeamInvites(areas);
  account::AddTeamJoin(areas);
  account::AddTeamAsk(areas);
  account::AddTeamRoles(areas);
  account::AddTeamGroup(areas);
  account::AddTeamOwnRole(areas);
  account::AddTeamRules(areas);
  account::AddTeamWaiting(areas);
  account::AddTeamSignIn(areas);
  account::AddTeamGroupRoles(areas);
  account::AddTeamRepairSamples(areas);
  account::AddTeamDomains(areas);
  account::AddTeamAudit(areas);
  account::AddBridge(areas);
  account::AddBridgeSignIn(areas);
  account::AddFileLinks(areas);
  account::AddNetworkShares(areas);
  account::AddPublicNames(areas);
  account::AddName(areas);
  account::AddNameAddresses(areas);
  account::AddNameCase(areas);
  account::AddNameForms(areas);
  compute::AddBalance(areas);
  compute::AddPlanSamples(areas);
  compute::AddCloudSetup(areas);
  compute::AddCloudMachines(areas);
}

}  // namespace urnw::sidecar
