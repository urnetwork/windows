// The Team's open invitations: whom, as what, until when and by whom, and taking one back.
// The link of one is never here, and can't be seen again.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamInvitesViewController;
using Snapshot = urnet::SidecarTeamInvitesSnapshot;
using Invite = urnet::SidecarTeamInviteRow;
using TakeBack = urnet::SidecarTeamInviteTakeBack;
using kit::hstring;
using pages::Loc;

hstring InvitedBy(const Invite& invite) {
  if (invite.mine) return Loc("team_people_you");
  return invite.inviter_email.empty() ? hstring{} : Say("team_invite_by", InSentence(invite.inviter_email));
}

hstring NotTakenBack(const TakeBack& back) {
  if (back.error_id == urnet::SidecarTeamErrorInviteAccepted) return Loc("team_invite_take_back_accepted");
  if (back.error_id == urnet::SidecarTeamErrorInviteNotOpen) return Loc("team_invite_take_back_ended");
  return RefusalText(back.error_id, back.error_message);
}

class TeamInvitesScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TeamInvitesScreen(const ScreenContext& context) : ControllerScreen(context, Loc("team_invites_open")) {
    SetBody(column_->root());
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamInvitesViewController(api); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    const bool shown = snapshot && HasContent(*snapshot);
    const bool changes = snapshot && snapshot->change_reason_id.empty();
    std::vector<kit::Item> items;
    items.push_back(
        ReadItem(snapshot, TeamReadWords(snapshot ? snapshot->read : std::nullopt, Loc("team_invites_empty"))));
    if (shown && !changes) AddSaid(items, "why", TeamReason(snapshot->change_reason_id), kit::Tone::Neutral);
    std::vector<kit::Row> rows;
    if (shown) {
      for (const Invite& invite : ValuesOf(snapshot->rows)) rows.push_back(RowOf(invite, changes));
    }
    if (!rows.empty()) items.push_back({.key = "invites", .part = kit::Group{std::move(rows)}});
    if (shown && snapshot->has_more) items.push_back(NoteItem("more", Loc("team_invites_more")));
    column_->Show(std::move(items));
    ShowTakeBack(snapshot && snapshot->take_back ? &*snapshot->take_back : nullptr);
  }

 private:
  kit::Row RowOf(const Invite& invite, bool changes) {
    kit::Row row{.key = invite.key,
                 // as somebody typed it: text alone, and never a link
                 .title = NameText(invite.email),
                 .whole = true,
                 .supporting = FactsLine({TeamRole(invite.role_id),
                                          0 < invite.expire_millis
                                              ? Say("bot_thr_until", InSentence(DateTimeText(invite.expire_millis)))
                                              : hstring{},
                                          InvitedBy(invite)})};
    if (changes) {
      row.end = kit::End::Act({.label = Loc("approvals_lasting_take_back"),
                               .run =
                                   [this, key = invite.key] {
                                     Act([key](const Controller& c) { c.openTakeBack(key); });
                                   },
                               .danger = true});
    }
    return row;
  }

  // Asked once. It gives nobody anything, so it takes no unlock and no new sign-in.
  void ShowTakeBack(const TakeBack* back) {
    // one that is taken back has left the list, which says it
    if (!back || back->state_id.empty() || back->state_id == urnet::SidecarTeamStepDone) {
      if (back && back->state_id == urnet::SidecarTeamStepDone && std::exchange(done_, back->id) != back->id) {
        Act([id = back->id](const Controller& c) { c.cancelTakeBack(id); });
      }
      back_.Close();
      return;
    }
    const int64_t id = back->id;
    const bool failed = back->state_id == urnet::SidecarTeamStepFailed;
    kit::Action act;
    if (!failed) {
      act = {.label = Loc("approvals_lasting_take_back"),
             .run = [this, id] { Act([id](const Controller& c) { c.confirmTakeBack(id); }); },
             .danger = true,
             .busy = back->state_id == urnet::SidecarTeamStepSending};
    }
    SheetParts parts = ActParts(Loc("team_invite_take_back_title"), std::move(act));
    if (failed) {
      AddSaid(parts.items, "failed", NotTakenBack(*back), kit::Tone::Danger);
    } else {
      parts.items.push_back(WordsItem("effect", Say("team_invite_take_back_effect", InSentence(back->email))));
    }
    back_.Show(root(), context(), std::move(parts),
               [this, id] { Act([id](const Controller& c) { c.cancelTakeBack(id); }); });
  }

  const std::shared_ptr<kit::Column> column_ = kit::Column::Make();
  int64_t done_ = 0;
  // last, so it closes while what it draws still stands
  SheetSlot back_;
};

// ---- to look at with no account ------------------------------------------------

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  const auto invite = [](const char* key, const char* email, const char* role, bool mine, const char* by) {
    Invite row;
    row.key = key;
    row.email = email;
    row.role_id = role;
    row.mine = mine;
    row.inviter_email = by;
    row.expire_millis = 1'798'761'600'000;
    return row;
  };
  snapshot.rows = urnet::SidecarTeamInviteRowList{
      invite("i1", "dana@northwind.example", urnet::SidecarTeamRoleMember, true, ""),
      invite("i2", "a.very.long.address.of.somebody@engineering.northwind.example", urnet::SidecarTeamRoleAdmin, false,
             "maria@northwind.example"),
      invite("i3", "lee@northwind.example", "one-of-a-later-server", false, "")};
  snapshot.has_more = true;
  return snapshot;
}

Snapshot SampleBack(const char* step, const char* error = "") {
  Snapshot snapshot = Sample();
  TakeBack back;
  back.id = 1;
  back.key = "i1";
  back.email = "dana@northwind.example";
  back.state_id = step;
  back.error_id = error;
  snapshot.take_back = std::move(back);
  return snapshot;
}

}  // namespace

void AddTeamInvites(Areas& areas) {
  areas.AddScreen(kTeamInvites, MakesScreen<TeamInvitesScreen>());
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<TeamInvitesScreen>(std::move(sample)),
                            .at = {{kTeam, ""}, {kTeamAdd, ""}, {kTeamInvites, ""}}});
  };
  add("team-invites", Sample());
  Snapshot offline = Sample();
  offline.change_reason_id = urnet::SidecarTeamNotOffline;
  offline.has_more = false;
  add("team-invites-offline", std::move(offline));
  Snapshot none;
  none.read = SampleRead("empty");
  add("team-invites-empty", std::move(none));
  add("team-invites-take-back", SampleBack(urnet::SidecarTeamStepConfirm));
  add("team-invites-accepted", SampleBack(urnet::SidecarTeamStepFailed, urnet::SidecarTeamErrorInviteAccepted));
}

}  // namespace urnw::sidecar::account
