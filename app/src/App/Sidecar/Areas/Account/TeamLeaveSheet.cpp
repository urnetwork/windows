// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/TeamLeaveSheet.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/TeamLeaveWords.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;

TeamLeaveSheet::TeamLeaveSheet(kit::FrameworkElement over, const ScreenContext& context)
    : over_(std::move(over)), context_(context), holder_(context_.host.MakeLoops(), [this](const auto& now) {
        if (now) {
          Draw(*now);
        } else {
          Close();
        }
      }) {}

void TeamLeaveSheet::Open() {
  const auto attached = context_.host.attached();
  if (!attached) return;
  // a press has an answer at once
  Snapshot checking;
  checking.state_id = urnet::SidecarTeamStepChecking;
  Draw(checking);
  holder_.Open([attached] { return attached->sidecar.openTeamLeaveViewController(*attached->api); });
  holder_.SetShown(true);
}

void TeamLeaveSheet::Close() {
  holder_.Close();
  sheet_.Close();
}

void TeamLeaveSheet::Draw(const Snapshot& now) {
  const std::string& step = now.state_id;
  const bool sent = step == urnet::SidecarTeamStepSending || step == urnet::SidecarTeamStepDone;
  const std::wstring team = InSentence(now.network_name);
  SheetParts parts{.title = now.network_name.empty() ? Loc("team_leave_action") : Say("team_leave_title", team)};
  if (now.network_id != keyOf_) {
    keyOf_ = now.network_id;
    needsBackup_ = !keyOf_.empty() && context_.host.KeyNeedsBackup(keyOf_);
  }
  const char* why = LeaveErrorKey(now.error_id);
  const auto again = [this](const char* label) {
    return kit::Action{.label = Loc(label), .run = [this] { Act([](const Controller& c) { c.retry(); }); }};
  };
  if (step == urnet::SidecarTeamStepUnknown) {
    // nobody knows yet, and nothing is sent again by itself
    AddSaid(parts.items, "unknown", Loc("team_leave_error_unknown"), kit::Tone::Caution);
    parts.action = again("team_leave_check_again");
    parts.leave = Loc("close");
  } else if (step == urnet::SidecarTeamStepFailed) {
    AddSaid(parts.items, "failed", Loc(why ? why : "team_leave_error_failed"), kit::Tone::Danger);
    // the server's own words
    if (!now.error_message.empty()) parts.items.push_back(NoteItem("said", NameText(now.error_message)));
    parts.action = again("try_again");
    parts.leave = Loc("close");
  } else if (step == urnet::SidecarTeamStepConfirm || sent) {
    parts.items.push_back(WordsItem("access", Loc("team_leave_access")));
    parts.items.push_back(WordsItem("keeps", Loc("team_leave_keeps")));
    parts.items.push_back(WordsItem("keys", Loc("team_leave_keys_change")));
    parts.items.push_back(WordsItem("return", Loc("team_leave_return")));
    if (now.signs_for_admins) parts.items.push_back(WordsItem("signs", Loc("team_leave_signs")));
    if (0 < now.waiting_count) {
      parts.items.push_back(
          WordsItem("waiting", SayCount("team_leave_waiting", now.waiting_count, now.waiting_count)));
    }
    if (needsBackup_ && !sent) {
      parts.items.push_back(WordsItem("key", Loc("team_leave_key_warning")));
      std::vector<kit::Action> actions{{.label = Loc("bittensor_key_back_up_first"), .run = [this] {
                                          holder_.Close();
                                          // its page has a dialog of its own
                                          sheet_.Close([&host = context_.host] { host.BackUpKey(); });
                                        }}};
      parts.items.push_back({.key = "back-up", .part = kit::Actions{.actions = std::move(actions)}});
    }
    if (why) AddSaid(parts.items, "why", Loc(why), kit::Tone::Danger);
    parts.action = {.label = Loc("team_leave_action"),
                    .run =
                        [this, id = now.id, network = now.network_id, name = now.network_name] {
                          Act([id, left = context_.host.LeavingTeam(network, name)](const Controller& c) {
                            c.confirm(id, left);
                          });
                        },
                    .danger = true,
                    .enabled = now.can_confirm || sent,
                    .busy = sent};
    parts.canLeave = !sent;
  } else {
    parts.items.push_back({.key = "checking", .part = kit::Read{.skeletonRowCount = 3}});
  }
  sheet_.Show(over_, context_, std::move(parts), [this] { holder_.Close(); });
}

}  // namespace urnw::sidecar::account
