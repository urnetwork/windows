// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/AccountSignIns.h"

#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Links.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::account {

namespace xaml = winrt::Microsoft::UI::Xaml;
using kit::hstring;
using pages::Loc;

std::shared_ptr<AccountSignInsPart> AccountSignInsPart::Make(const SidecarHost& host, std::function<void()> changed,
                                                             std::function<void()> deleteAnyway) {
  std::shared_ptr<AccountSignInsPart> part(
      new AccountSignInsPart(host.MakeLoops(), std::move(changed), std::move(deleteAnyway)));
  if (const std::shared_ptr<const Attached> attached = host.attached()) {
    part->reads_ = true;
    part->holder_.Open([attached] { return attached->sidecar.openAccountSignInsViewController(*attached->api); });
    part->Draw();
  }
  return part;
}

AccountSignInsPart::AccountSignInsPart(const Loops& loops, std::function<void()> changed,
                                       std::function<void()> deleteAnyway)
    : main_(loops.main),
      changed_(std::move(changed)),
      deleteAnyway_(std::move(deleteAnyway)),
      column_(kit::Column::MakeHead()),
      holder_(loops, [this](const auto& snapshot) {
        gone_ = !snapshot;
        Draw();
        changed_();
      }) {}

kit::FrameworkElement AccountSignInsPart::root() const { return column_->root(); }

// Until they were read nobody can say what would be left standing.
bool AccountSignInsPart::CanDelete() const { return !reads_ || (holder_.snapshot() && holder_.snapshot()->can_delete); }

void AccountSignInsPart::SetArmed(bool armed) {
  if (std::exchange(armed_, armed) != armed) Draw();
}

void AccountSignInsPart::End(bool anyway, std::function<void(bool mayDelete)> then) {
  if (!reads_) return then(true);
  const auto answer = [main = main_, weak = weak_from_this(), then = std::move(then)](bool mayDelete) {
    main([weak, then, mayDelete] {
      if (weak.lock()) then(mayDelete);
    });
  };
  holder_.Act([anyway, answer](const Controller& c) { c.end(anyway, answer); }, [anyway, answer] { answer(anyway); });
}

void AccountSignInsPart::Draw() {
  const std::shared_ptr<const Snapshot> now = holder_.snapshot();
  const std::string state = now     ? now->state_id
                            : gone_ ? std::string(urnet::SidecarAccountSignInsUnread)
                                    : std::string(urnet::SidecarAccountSignInsReading);
  std::vector<kit::Item> items;
  const bool unread = state == urnet::SidecarAccountSignInsUnread;
  const bool stands = state == urnet::SidecarAccountSignInsNotEnded;
  if (!reads_ || state == urnet::SidecarAccountSignInsNone) {
    column_->Show({});
    column_->root().Visibility(xaml::Visibility::Collapsed);
    return;
  }
  if (state == urnet::SidecarAccountSignInsReading) {
    AddSaid(items, "line", Loc("delete_account_connections_checking"), kit::Tone::Neutral);
  } else if (unread || stands) {
    AddSaid(items, "line", Loc(unread ? "delete_account_connections_check_failed" : "delete_account_connections_not_ended"),
            kit::Tone::Danger);
  } else {
    items.push_back({.key = "line", .part = kit::Words{Loc("delete_account_connections")}});
  }
  kit::Group group;
  for (const auto& signIn : ValuesOf(now ? now->sign_ins : std::nullopt)) {
    group.rows.push_back({.key = "sign-in-" + signIn.repo_id,
                          .title = signIn.account.empty() ? NameText(signIn.name)
                                                          : Say("delete_account_connections_row", InSentence(signIn.name),
                                                                InSentence(signIn.account)),
                          .whole = true});
    // the company ends no single sign-in: the person takes the access away there
    if (!signIn.page_url.empty()) {
      group.rows.push_back({.key = "page-" + signIn.repo_id,
                            .title = Say("delete_account_connections_page", InSentence(signIn.name)),
                            .whole = true,
                            .end = kit::End::Go(),
                            .press = [url = signIn.page_url] { OpenLink(url); }});
    }
  }
  if (!group.rows.empty()) items.push_back({.key = "sign-ins", .part = std::move(group)});
  if (now ? now->can_delete_anyway : gone_) {
    items.push_back({.key = "anyway",
                     .part = kit::Actions{.actions = std::vector<kit::Action>{{.label = Loc("delete_account_connections_anyway"),
                                                                               .run = deleteAnyway_,
                                                                               .danger = true,
                                                                               .enabled = armed_}}}});
  }
  column_->Show(std::move(items));
  column_->root().Visibility(xaml::Visibility::Visible);
}

}  // namespace urnw::sidecar::account
