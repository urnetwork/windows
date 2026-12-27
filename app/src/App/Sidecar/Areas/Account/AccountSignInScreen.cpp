// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string_view>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Shell/Screen.h"

namespace urnw::sidecar::account {
namespace {

using pages::Loc;

// the shared rule names the pages by these ids (urnet::sidecarPageAsksAccountSignIn)
constexpr bool Same(std::string_view page, std::string_view shared) { return page == shared; }
static_assert(Same(kTeam, urnet::SidecarPageTeam) && Same(kTeamNetworks, urnet::SidecarPageTeamNetworks) &&
              Same(kTeamPeople, urnet::SidecarPageTeamPeople) && Same(kTeamPlan, urnet::SidecarPageTeamPlan) &&
              Same(kTeamAdd, urnet::SidecarPageTeamAdd) && Same(kTeamInvites, urnet::SidecarPageTeamInvites) &&
              Same(kTeamJoin, urnet::SidecarPageTeamJoin) && Same(kTeamAsk, urnet::SidecarPageTeamAsk) &&
              Same(kTeamWaiting, urnet::SidecarPageTeamWaiting) && Same(kTeamRoles, urnet::SidecarPageTeamRoles) &&
              Same(kTeamGroup, urnet::SidecarPageTeamGroup) && Same(kTeamOwnRole, urnet::SidecarPageTeamRoleEdit) &&
              Same(kTeamRights, urnet::SidecarPageTeamRoleRights) && Same(kTeamRules, urnet::SidecarPageTeamRules) &&
              Same(kTeamAuthKeys, urnet::SidecarPageTeamAuthKeys) &&
              Same(kTeamOauthClients, urnet::SidecarPageTeamOauthClients) &&
              Same(kTeamSignIn, urnet::SidecarPageTeamSignIn) && Same(kTeamDomains, urnet::SidecarPageTeamDomains) &&
              Same(kTeamAudit, urnet::SidecarPageTeamAudit) && Same(kTeamWebhooks, urnet::SidecarPageTeamWebhooks) &&
              Same(kDeviceApproval, urnet::SidecarPageDeviceApproval) && Same(kSetUp, urnet::SidecarPageSetUp) &&
              Same(kRestore, urnet::SidecarPageStorageRestore) && Same(kTakeBack, urnet::SidecarPageTakeBack));

class AccountSignInScreen final : public Screen {
 public:
  AccountSignInScreen(const ScreenContext& context, std::function<void()> signIn)
      : Screen(context, Loc("account_sign_in_title")) {
    ShowsWithoutSidecar();
    kit::Read ask;
    ask.view.body = ReadBody::Message;
    ask.view.message = Localized("account_sign_in_body");
    ask.action = kit::Action{.label = Loc("sign_in"), .run = std::move(signIn)};
    Show({{.key = "sign-in", .part = std::move(ask)}});
  }
};

}  // namespace

std::shared_ptr<Screen> MakeAccountSignIn(const ScreenContext& context, std::function<void()> signIn) {
  return std::make_shared<AccountSignInScreen>(context, std::move(signIn));
}

void AddAccountSignIn(Areas& areas) {
  areas.AddPreview("account-sign-in", {.section = Section::Account, .detail = [](const ScreenContext& context) {
                     return MakeAccountSignIn(context, [] {});
                   }});
}

}  // namespace urnw::sidecar::account
