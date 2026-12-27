// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Core/AccountSignIn.h"
#include "Sidecar/Shell/Screen.h"

namespace urnw::sidecar::account {
namespace {

using pages::Loc;

// the rule names the pages by their ids
static_assert(AsksAccountSignIn(kTeam) && AsksAccountSignIn(kTeamNetworks) && AsksAccountSignIn(kTeamPeople) &&
              AsksAccountSignIn(kTeamPlan) && AsksAccountSignIn(kTeamAdd) && AsksAccountSignIn(kTeamInvites) &&
              AsksAccountSignIn(kTeamJoin) &&
              AsksAccountSignIn(kTeamAsk) && AsksAccountSignIn(kTeamWaiting) && AsksAccountSignIn(kTeamRoles) &&
              AsksAccountSignIn(kTeamRules) && AsksAccountSignIn(kTeamAuthKeys) &&
              AsksAccountSignIn(kTeamOauthClients) && AsksAccountSignIn(kTeamSignIn) &&
              AsksAccountSignIn(kTeamDomains) && AsksAccountSignIn(kTeamAudit) && AsksAccountSignIn(kTeamWebhooks) &&
              AsksAccountSignIn(kDeviceApproval) && AsksAccountSignIn(kSetUp) && AsksAccountSignIn(kRestore) &&
              AsksAccountSignIn(kTakeBack));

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
