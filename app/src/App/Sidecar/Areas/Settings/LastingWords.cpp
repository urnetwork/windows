// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/LastingWords.h"

#include "PageContext.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::settings {

using kit::hstring;
using pages::Loc;
using Approval = urnet::SidecarStandingApproval;

hstring LastingBlocked(const Approval& approval) {
  const std::string& why = approval.blocked_id;
  if (why.empty()) return {};
  if (why == urnet::SidecarStandingBlockedAdmin) return Loc("approvals_lasting_admin");
  // another person of the Team gave it
  if (why == urnet::SidecarStandingBlockedApprover) return Loc("approvals_lasting_approver");
  if (why == urnet::SidecarStandingBlockedElsewhere && !approval.ends_on_device_name.empty()) {
    return Say("approvals_lasting_elsewhere", InSentence(approval.ends_on_device_name));
  }
  return Loc("approvals_lasting_device");
}

hstring LastingOutcome(const std::string& id, const Approval* approval) {
  if (id.empty()) return {};
  if (id == urnet::SidecarStandingOutcomeDone) return Loc("approvals_lasting_done");
  if (id == urnet::SidecarStandingOutcomeDoneUntold) return Loc("approvals_lasting_done_untold");
  // it stands until the person says yes to one more request
  if (id == urnet::SidecarStandingOutcomeAsks) return Loc("approvals_lasting_asks");
  if (id == urnet::SidecarStandingOutcomeGone) return Loc("approvals_lasting_gone");
  if (id == urnet::SidecarStandingOutcomeUnread) return Loc("approvals_lasting_unread");
  if (id == urnet::SidecarStandingOutcomeOffline) return Loc("bot_thr_offline");
  if (id == urnet::SidecarStandingOutcomeNotConfirmed) return Loc("approvals_lasting_not_confirmed");
  if (id == urnet::SidecarStandingOutcomeNoKey) return Loc("other_device_no_key_here");
  if (id == urnet::SidecarStandingOutcomeUnsure) return Loc("approvals_lasting_unsure");
  if (id == urnet::SidecarStandingOutcomeElsewhere || id == urnet::SidecarStandingOutcomeDevice) {
    const hstring blocked = approval ? LastingBlocked(*approval) : hstring{};
    if (!blocked.empty()) return blocked;
  }
  return Loc("approvals_lasting_still");
}

hstring LastingApproved(const Approval& approval) {
  // nothing was asked for it: the person set it up themselves
  if (approval.approved_at_millis == 0) return Loc("approvals_lasting_no_record");
  if (approval.approved_on_device_name.empty()) return {};
  const std::wstring device = InSentence(approval.approved_on_device_name);
  return approval.approved_with_own_key ? Say("approvals_lasting_own_key", device)
                                        : Say("approvals_lasting_on", device);
}

}  // namespace urnw::sidecar::settings
