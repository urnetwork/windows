// Ask to be let in to a Team (TM2): a person's first device waits outside the Team's
// network until somebody there lets it in. It asks with the invitation they were sent,
// and shows its safety number, which the two people compare by another way than the
// invitation came. The invitation is a secret: this page's entry has it, and lets go of it
// once it is used.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <optional>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamAskViewController;
using Snapshot = urnet::SidecarTeamAskSnapshot;
using kit::hstring;
using pages::Loc;

// Why the invitation is none that this device can ask with, "" for one that is.
hstring InviteWords(const std::string& id) {
  if (id.empty()) return {};
  if (id == urnet::SidecarTeamAskPartInvite) return Loc("team_ask_part");
  if (id == urnet::SidecarTeamAskOtherTeam) return Loc("team_ask_other_team");
  return Loc("team_join_invalid");
}

class TeamAskScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TeamAskScreen(const ScreenContext& context) : ControllerScreen(context, Loc("team_ask")) {
    SetBody(column_.root());
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamAskViewController(api); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    now_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (now_ && HasContent(*now_)) {
      TakeInvite();
      if (sent_ && now_->state_id == urnet::SidecarTeamStepDone) {
        invite_ = {};
        sent_ = again_ = false;
        ++fill_;
      }
    }
    DrawNow();
  }

 private:
  // The invitation that the person joined this Team with stands in the entry already.
  void TakeInvite() {
    std::string invite = host().TakeJoinedWith();
    if (invite.empty() || now_->device_id == urnet::SidecarTeamAskIn) return;
    invite_ = std::move(invite);
    ++fill_;
    Act([text = invite_](const Controller& c) { c.setInvite(text); });
  }

  void DrawNow() {
    const Snapshot* snapshot = now_ ? &*now_ : nullptr;
    std::vector<kit::Item> items;
    items.push_back(ReadItem(snapshot, TeamReadWords(snapshot ? snapshot->read : std::nullopt)));
    canAsk_ = false;
    if (!snapshot || !HasContent(*snapshot)) {
      column_.Show(std::move(items));
      column_.SetWords({});
      page().SetFoot({});
      return;
    }
    const bool sending = snapshot->state_id == urnet::SidecarTeamStepSending;
    if (snapshot->device_id == urnet::SidecarTeamAskIn) {
      invite_ = {};
      items.push_back(MessageItem("in", Loc("team_ask_in")));
      column_.Show(std::move(items));
      column_.SetWords({});
      page().SetFoot({{.label = Loc("done"), .run = [this] { context().back(); }}});
      return;
    }
    canAsk_ = !sending && snapshot->can_ask;
    if (snapshot->key_refused) items.push_back(MessageItem("key-refused", Loc("device_key_refused")));
    const bool waits = snapshot->device_id == urnet::SidecarTeamAskWaits;
    if (waits) {
      items.push_back(WordsItem("waits", Loc("team_ask_waits")));
      if (const hstring number = NumberLines(snapshot->safety_number); !number.empty()) {
        items.push_back(WordsItem("compare", Loc("team_ask_compare")));
        items.push_back({.key = "number", .part = kit::Words{number, kit::WordsUse::Code}});
      }
      if (!again_) {
        items.push_back({.key = "again",
                         .part = kit::Actions{.actions = {{.label = Loc("team_ask_again"),
                                                           .run =
                                                               [this] {
                                                                 again_ = true;
                                                                 DrawNow();
                                                               },
                                                           .plain = true}}}});
        column_.Show(std::move(items));
        column_.SetWords({});
        page().SetFoot({});
        return;
      }
    } else {
      items.push_back(WordsItem("about", Loc("team_ask_about")));
    }
    items.push_back(InviteField(*snapshot, sending));
    column_.Show(std::move(items));
    column_.SetWords(RefusalText(snapshot->error_id, snapshot->error_message));
    page().SetFoot({{.label = Loc("team_ask"),
                     .run = [this] { AskNow(); },
                     .enabled = canAsk_,
                     .busy = sending}});
  }

  kit::Item InviteField(const Snapshot& snapshot, bool sending) {
    const hstring wrong = InviteWords(snapshot.invite_error_id);
    return {.key = "invite",
            .part = kit::Field{.label = Loc("team_join_invitation"),
                               .text = winrt::to_hstring(invite_),
                               .fill = fill_,
                               .enabled = !sending,
                               .line = wrong,
                               .tone = wrong.empty() ? kit::Tone::Neutral : kit::Tone::Danger,
                               .edited =
                                   [this](std::string text) {
                                     invite_ = text;
                                     Act([text = std::move(text)](const Controller& c) { c.setInvite(text); });
                                   },
                               .entered =
                                   [this] {
                                     if (canAsk_) AskNow();
                                   }}};
  }

  void AskNow() {
    sent_ = true;
    Act([text = invite_](const Controller& c) { c.ask(text); });
  }

  FootedColumn column_;
  std::optional<Snapshot> now_;
  // what stands in the entry, and the entry's fill, which empties it once it was used
  std::string invite_;
  int64_t fill_ = 0;
  bool sent_ = false;
  // a device that waits asks once more: the field is back
  bool again_ = false;
  bool canAsk_ = false;
};

// ---- to look at with no account ------------------------------------------------

Snapshot Sample(const char* device) {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.device_id = device;
  snapshot.state_id = urnet::SidecarTeamStepEdit;
  // written for this preview: no device's
  snapshot.safety_number = urnet::StringList{"12345", "23456", "34567", "45678", "56789", "67890",
                                             "78901", "89012", "90123", "01234", "13579", "24680"};
  return snapshot;
}

}  // namespace

void AddTeamAsk(Areas& areas) {
  areas.AddScreen(kTeamAsk, MakesScreen<TeamAskScreen>());
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<TeamAskScreen>(std::move(sample)),
                            .at = {{kTeam, ""}, {kTeamAsk, ""}}});
  };
  add("team-ask", Sample(urnet::SidecarTeamAskNone));
  Snapshot part = Sample(urnet::SidecarTeamAskNone);
  part.invite_error_id = urnet::SidecarTeamAskPartInvite;
  add("team-ask-part", std::move(part));
  Snapshot other = Sample(urnet::SidecarTeamAskNone);
  other.invite_error_id = urnet::SidecarTeamAskOtherTeam;
  add("team-ask-other-team", std::move(other));
  add("team-ask-waits", Sample(urnet::SidecarTeamAskWaits));
  Snapshot failed = Sample(urnet::SidecarTeamAskNone);
  failed.has_invite = failed.can_ask = true;
  failed.state_id = urnet::SidecarTeamStepFailed;
  failed.error_id = urnet::SidecarTeamErrorFailed;
  add("team-ask-failed", std::move(failed));
  add("team-ask-in", Sample(urnet::SidecarTeamAskIn));
}

}  // namespace urnw::sidecar::account
