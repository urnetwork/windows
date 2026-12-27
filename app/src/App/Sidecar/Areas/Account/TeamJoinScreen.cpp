// Join a Team with an invitation (TM2, A4). It needs the person's sign-in alone, so it
// shows without a sidecar. The invitation is a secret: this page's entry has it, and lets
// go of it once it is used, to the page where this device asks to be let in (TeamAskScreen).
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/Names.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamJoinViewController;
using Snapshot = urnet::SidecarTeamJoinSnapshot;
using kit::hstring;
using pages::Loc;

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
      items.push_back(MessageItem(
          "joined", snapshot->waiting_for_seat ? Loc("team_seat_waiting_self") : Loc("team_join_done")));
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
    hstring addresses;
    for (const std::string& address : ValuesOf(snapshot->addresses)) {
      addresses = addresses.empty() ? NameText(address) : addresses + L"\n" + NameText(address);
    }
    if (!addresses.empty()) {
      items.push_back(
          {.key = "as", .part = kit::Group{{{.key = "as", .title = Loc("team_join_as"), .supporting = addresses}}}});
    }
    column_.Show(std::move(items));
    page().SetMenu({ReportNameAction(context(), snapshot->network_name, urnet::SidecarNameReportPlaceInvite)});
    const bool noAddress = snapshot->sign_in_reason_id == urnet::SidecarTeamJoinNoAddress;
    ShowFoot({.label = Loc("bot_sessions_join"), .run = [this] { Join(); }, .enabled = canJoin_, .busy = sending},
             noAddress ? Loc("team_join_no_address") : RefusalText(snapshot->error_id, snapshot->error_message));
  }

 private:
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
  Snapshot joined = Sample(urnet::SidecarTeamStepDone);
  joined.role_id = urnet::SidecarTeamRoleMember;
  add("team-joined", std::move(joined));
  Snapshot waits = Sample(urnet::SidecarTeamStepDone);
  waits.waiting_for_seat = true;
  add("team-joined-waits", std::move(waits));
}

}  // namespace urnw::sidecar::account
