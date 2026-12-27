// Join a Team with an invitation (TM2, A4). It needs the person's sign-in alone, so it
// shows without a sidecar. The page says what the invitation is for before the person
// joins with it. The invitation is a secret: this page's entry has it, and lets go of it
// once it is used, to the page where this device asks to be let in (TeamAskScreen). It is
// never said, logged or kept.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/Names.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Core/InvitationWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamJoinViewController;
using Snapshot = urnet::SidecarTeamJoinSnapshot;
using kit::hstring;
using pages::Loc;

// Why it can't be used, "" for an id that is none of an invitation's.
hstring InvitationError(const std::string& id) {
  const char* key = InvitationErrorKey(id);
  return key ? Loc(key) : hstring{};
}

class TeamJoinScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TeamJoinScreen(const ScreenContext& context) : ControllerScreen(context, Loc("team_join")) {
    SetBody(column_.root());
    OpenWithoutSidecar([](const urnet::Api& api) { return api.openSidecarTeamJoinViewController(); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    ReadWords words = TeamReadWords(snapshot ? snapshot->read : std::nullopt);
    words.failed = Loc("load_failed");
    std::vector<kit::Item> items;
    items.push_back(ReadItem(snapshot, words));
    canJoin_ = false;
    if (!snapshot || !HasContent(*snapshot)) {
      column_.Show(std::move(items));
      ShowFoot({}, {});
      return;
    }
    if (snapshot->state_id == urnet::SidecarTeamStepDone) {
      if (!invite_.empty()) joinedWith_ = std::exchange(invite_, {});
      items.push_back(MessageItem("joined", snapshot->waiting_for_seat ? Loc("team_seat_waiting_self")
                                            : snapshot->was_member     ? Loc("team_invitation_already_member")
                                                                       : Loc("team_join_done")));
      if (snapshot->not_kept) items.push_back(NoteItem("not-kept", Loc("team_join_not_kept")));
      if (const hstring role = TeamRole(snapshot->role_id); !role.empty()) {
        items.push_back({.key = "role", .part = kit::Facts{{kit::Fact{Loc("team_join_role"), role}}}});
      }
      column_.Show(std::move(items));
      ShowOpen(*snapshot);
      return;
    }
    const bool sending = snapshot->state_id == urnet::SidecarTeamStepSending;
    canJoin_ = !sending && snapshot->can_join;
    const bool wrong = !snapshot->invite_error_id.empty();
    items.push_back({.key = "invite",
                     .part = kit::Field{.label = Loc("team_join_invitation"),
                                        .enabled = !sending,
                                        .line = wrong ? Loc("team_join_invalid") : hstring{},
                                        .tone = wrong ? kit::Tone::Danger : kit::Tone::Neutral,
                                        .edited =
                                            [this](std::string text) {
                                              invite_ = text;
                                              Act([text = std::move(text)](const Controller& c) { c.setInvite(text); });
                                            },
                                        .entered =
                                            [this] {
                                              if (canJoin_) Join();
                                            }}});
    AddInvitation(items, *snapshot);
    column_.Show(std::move(items));
    page().SetMenu({ReportNameAction(context(), snapshot->network_name, urnet::SidecarNameReportPlaceInvite)});
    if (snapshot->error_id == urnet::SidecarTeamErrorInviteHere) {
      ShowFoot({}, Refused(*snapshot));
      return;
    }
    const bool noAddress = snapshot->sign_in_reason_id == urnet::SidecarTeamJoinNoAddress;
    ShowFoot({.label = Loc("bot_sessions_join"), .run = [this] { Join(); }, .enabled = canJoin_, .busy = sending},
             noAddress ? Loc("team_join_no_address") : Refused(*snapshot));
  }

 private:
  // What a join came to: of the invitation in the words that its reading has for the same.
  static hstring Refused(const Snapshot& snapshot) {
    const hstring words = InvitationError(snapshot.error_id);
    return words.empty() ? RefusalText(snapshot.error_id, snapshot.error_message) : words;
  }

  // What the invitation is for: whose Team, as whom, and until when. The names are other
  // people's words. Before one is there, who would join.
  void AddInvitation(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    const urnet::SidecarTeamInvitation* invitation = snapshot.invitation ? &*snapshot.invitation : nullptr;
    const std::string state = invitation ? invitation->state_id : std::string();
    const bool ready = state == urnet::SidecarTeamInvitationReady;
    if (state == urnet::SidecarTeamInvitationReading) {
      AddSaid(items, "reading", Loc("team_invitation_reading"), kit::Tone::Neutral);
    } else if (state == urnet::SidecarTeamInvitationRefused) {
      const hstring words = InvitationError(invitation->error_id);
      AddSaid(items, "refused", words.empty() ? RefusalText(invitation->error_id, {}) : words, kit::Tone::Danger);
    } else if (state == urnet::SidecarTeamInvitationFailed) {
      items.push_back(MessageItem("unread", Loc(InvitationUnreadKey(invitation->error_id)),
                                  kit::Action{.label = Loc("try_again"), .run = [this] {
                                                Act([text = invite_](const Controller& c) { c.setInvite(text); });
                                              }}));
    }
    kit::Group group;
    if (ready) {
      group.rows.push_back({.key = "team",
                            .title = Say("team_invitation_to", InSentence(invitation->team_name)),
                            .whole = true,
                            .supporting = ChangedHands(invitation->name_changed_millis, "team_invitation_name_changed"),
                            .supportingTone = kit::Tone::Caution});
    }
    std::vector<hstring> as{ready ? TeamRole(invitation->role_id) : hstring{}};
    for (const std::string& address : ValuesOf(snapshot.addresses)) as.push_back(NameText(address));
    if (const hstring words = bot::RowLines(as); !words.empty()) {
      group.rows.push_back({.key = "as", .title = Loc("team_join_as"), .supporting = words});
    }
    if (ready) {
      const hstring until = invitation->accepted ? Loc("team_invitation_accepted")
                            : invitation->expires_millis == 0
                                ? hstring{}
                                : Say("team_invitation_until", InSentence(DayText(invitation->expires_millis)));
      const hstring from = invitation->inviter_email.empty()
                               ? hstring{}
                               : Say("team_invitation_from", InSentence(invitation->inviter_email));
      if (!from.empty() || !until.empty()) {
        group.rows.push_back({.key = "from",
                              .title = from.empty() ? until : from,
                              .whole = true,
                              .supporting = from.empty() ? hstring{} : until});
      }
    }
    if (!group.rows.empty()) items.push_back({.key = "invitation", .part = std::move(group)});
  }

  void Join() {
    Act([text = invite_](const Controller& c) { c.join(text); });
  }

  void ShowFoot(kit::Action action, const hstring& words) {
    column_.SetWords(words);
    if (action.label.empty()) {
      page().SetFoot({});
    } else {
      page().SetFoot({std::move(action)});
    }
  }

  // The way into the Team, which signs this app out of the person's own network.
  void ShowOpen(const Snapshot& snapshot) {
    const auto& opening = snapshot.opening;
    // the person stayed, and may open it again
    if (!opening) went_ = false;
    if (opening && !opening->by_jwt.empty() && !went_) {
      went_ = true;
      // the page keeps the invitation, for another try after they stayed
      host().SwitchNetwork(
          opening->by_jwt,
          [this, weak = weak_from_this()] {
            if (weak.lock()) Act([](const Controller& c) { c.stayHere(); });
          },
          joinedWith_);
    }
    const hstring refused = opening ? RefusalText(opening->error_id, opening->error_message) : hstring{};
    ShowFoot({.label = Loc("team_join_open"),
              .run = [this] { Act([](const Controller& c) { c.openTeam(); }); },
              .busy = went_ || (opening && refused.empty())},
             refused.empty() ? Say("team_switch_effect", InSentence(snapshot.network_name)) : refused);
  }

  FootedColumn column_;
  // what stands in the entry
  std::string invite_;
  // what the person joined with, which this device asks to be let in with
  std::string joinedWith_;
  bool canJoin_ = false;
  // to the Team: this network's pages are on their way out
  bool went_ = false;
};

// ---- to look at with no account ------------------------------------------------

Snapshot Sample(const char* step) {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.addresses = urnet::StringList{"sam@northwind.example"};
  snapshot.network_name = "sam";
  snapshot.state_id = step;
  return snapshot;
}

}  // namespace

void AddTeamJoin(Areas& areas) {
  areas.AddScreen(kTeamJoin, MakesScreen<TeamJoinScreen>());
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<TeamJoinScreen>(std::move(sample)),
                            .at = {{kTeam, ""}, {kTeamJoin, ""}}});
  };
  add("team-join", Sample(urnet::SidecarTeamStepEdit));
  Snapshot wrong = Sample(urnet::SidecarTeamStepEdit);
  wrong.invite_error_id = urnet::SidecarTeamFieldInvalid;
  add("team-join-wrong", std::move(wrong));
  Snapshot none = Sample(urnet::SidecarTeamStepEdit);
  none.addresses.reset();
  none.sign_in_reason_id = urnet::SidecarTeamJoinNoAddress;
  add("team-join-no-address", std::move(none));
  const auto invited = [](const char* state, const char* error = "") {
    Snapshot snapshot = Sample(urnet::SidecarTeamStepEdit);
    snapshot.has_invite = true;
    urnet::SidecarTeamInvitation invitation;
    invitation.state_id = state;
    invitation.error_id = error;
    if (std::string(state) == urnet::SidecarTeamInvitationReady) {
      invitation.team_name = "northwind";
      invitation.role_id = urnet::SidecarTeamRoleMember;
      invitation.inviter_email = "dana@northwind.example";
      invitation.expires_millis = 1'798'000'000'000;
      snapshot.can_join = true;
    }
    snapshot.invitation = std::move(invitation);
    return snapshot;
  };
  add("team-join-reading", invited(urnet::SidecarTeamInvitationReading));
  add("team-join-invited", invited(urnet::SidecarTeamInvitationReady));
  Snapshot changed = invited(urnet::SidecarTeamInvitationReady);
  changed.invitation->name_changed_millis = 1'766'000'000'000;
  changed.invitation->accepted = true;
  add("team-join-name-changed", std::move(changed));
  add("team-join-refused", invited(urnet::SidecarTeamInvitationRefused, urnet::SidecarTeamErrorInviteOtherEmail));
  add("team-join-unread", invited(urnet::SidecarTeamInvitationFailed, urnet::SidecarTeamErrorLimited));
  Snapshot late = invited(urnet::SidecarTeamInvitationReady);
  late.state_id = urnet::SidecarTeamStepFailed;
  late.error_id = urnet::SidecarTeamErrorInviteExpired;
  add("team-join-late", std::move(late));
  Snapshot joined = Sample(urnet::SidecarTeamStepDone);
  joined.role_id = urnet::SidecarTeamRoleMember;
  add("team-joined", std::move(joined));
  Snapshot member = Sample(urnet::SidecarTeamStepDone);
  member.was_member = true;
  member.not_kept = true;
  add("team-joined-before", std::move(member));
  Snapshot here = invited(urnet::SidecarTeamInvitationReady);
  here.state_id = urnet::SidecarTeamStepFailed;
  here.error_id = urnet::SidecarTeamErrorInviteHere;
  add("team-join-here", std::move(here));
  Snapshot waits = Sample(urnet::SidecarTeamStepDone);
  waits.waiting_for_seat = true;
  add("team-joined-waits", std::move(waits));
}

}  // namespace urnw::sidecar::account
