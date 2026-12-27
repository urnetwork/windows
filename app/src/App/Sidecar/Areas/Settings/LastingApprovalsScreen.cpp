// Lasting approvals: everything the person allowed for longer than one time, on any of
// their devices, and Take back. The sdk decides what stands, what can be taken back here,
// and what came of it (sidecar_standing_approvals_view_controller.go).
//
// The names in a row were written by somebody else, an agent among them: they stand as
// they are, never as a link.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <utility>

#include "Sidecar/Areas/Settings/ApprovalWords.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::settings {
namespace {

using Controller = urnet::SidecarStandingApprovalsViewController;
using Snapshot = urnet::SidecarStandingApprovalsSnapshot;
using Approval = urnet::SidecarStandingApproval;
using Ended = urnet::SidecarStandingApprovalEnded;
using kit::hstring;

// What the person allowed. A kind of a newer sdk is access of some sort.
hstring KindWords(const Approval& approval) {
  const std::string& kind = approval.kind_id;
  if (kind == urnet::SidecarStandingKindProgramShare) return Loc("approval_act_program_share");
  if (kind == urnet::SidecarStandingKindProgramSchedule) return Loc("approval_act_program_schedule");
  if (kind == urnet::SidecarStandingKindRepository) return Loc("approval_act_git_repository_use");
  if (kind == urnet::SidecarStandingKindAlwaysFinish) return Loc("agent_prefs_standing");
  if (kind == urnet::SidecarStandingKindTemplate) {
    return FactsLine({ApprovalTitle(urnet::SidecarApprovalKindRequest, approval.action_id),
                      Loc("approvals_lasting_several")});
  }
  if (kind == urnet::SidecarStandingKindListen) return Loc("approval_act_listen");
  if (kind == urnet::SidecarStandingKindPublish) return Loc("approval_act_publish");
  if (kind == urnet::SidecarStandingKindForward) return Loc("approval_act_forward");
  if (kind == urnet::SidecarStandingKindRoute) return Loc("approvals_lasting_route");
  if (kind == urnet::SidecarStandingKindDevice) return Loc("approvals_lasting_shell");
  if (kind == urnet::SidecarStandingKindNetwork) return Loc("approval_act_share");
  if (kind == urnet::SidecarStandingKindExpose) return Loc("approval_act_expose");
  if (kind == urnet::SidecarStandingKindEgress) return Loc("approval_act_egress_change");
  if (kind == urnet::SidecarStandingKindGroupAddress) return Loc("approval_act_alias_create");
  if (kind == urnet::SidecarStandingKindSpendingLimit) return Loc("approval_act_compute_budget_raise");
  if (kind == urnet::SidecarStandingKindMailServer) return Loc("approval_act_mail_tls_unauthenticated");
  return Loc("approval_act_access_request");
}

// How a device reaches the internet by it, or for how long its limit counts; "" for every
// other kind, and for a value that this version doesn't know.
hstring SettingWords(const Approval& approval) {
  if (approval.kind_id == urnet::SidecarStandingKindEgress) {
    if (approval.egress_mode_id == urnet::SidecarStandingEgressExits) return Loc("approval_word_internet_chosen");
    if (approval.egress_mode_id == urnet::SidecarStandingEgressNone) return Loc("approval_word_internet_none");
  }
  if (approval.kind_id == urnet::SidecarStandingKindSpendingLimit) {
    if (approval.period_id == urnet::SidecarStandingPeriodDay) return Loc("approval_word_per_day");
    if (approval.period_id == urnet::SidecarStandingPeriodMonth) return Loc("approval_word_per_month");
  }
  return {};
}

hstring GroupWords(const std::string& id) {
  if (id == urnet::SidecarStandingGroupPrograms) return Loc("bot_programs_title");
  if (id == urnet::SidecarStandingGroupRepositories) return Loc("git_repositories");
  if (id == urnet::SidecarStandingGroupRepeated) return Loc("approvals_lasting_several");
  if (id == urnet::SidecarStandingGroupDevices) return Loc("devices");
  if (id == urnet::SidecarStandingGroupNetworks) return Loc("approvals_lasting_networks");
  return {};
}

// The computer that may: for a device's access, the one it goes to.
const std::string& DeviceOf(const Approval& approval) {
  const bool access = approval.group_id == urnet::SidecarStandingGroupDevices;
  return access && !approval.target_device_name.empty() ? approval.target_device_name : approval.device_name;
}

hstring ForWords(const Approval& approval) {
  const std::string& device = DeviceOf(approval);
  return device.empty() ? hstring{} : Say("approvals_lasting_for", InSentence(device));
}

hstring UsesWords(const Approval& approval) {
  return approval.use_count <= 0 ? hstring{}
                                 : Say("approvals_lasting_uses", approval.use_left_count, approval.use_count);
}

hstring EndWords(const Approval& approval) {
  return approval.expires_at_millis == 0
             ? Loc("approvals_lasting_no_end")
             : Say("bot_thr_until", InSentence(DateTimeText(approval.expires_at_millis)));
}

// What it is called, and under a shared link its host.
hstring NameLines(const Approval& approval) {
  const hstring name = FactsLine({NameText(approval.name), SettingWords(approval)});
  if (approval.host_name.empty()) return name;
  const hstring host = NameText(approval.host_name);
  return name.empty() ? host : name + L"\n" + host;
}

// Why it can't be taken back here, "" where it can.
hstring BlockedWords(const Approval& approval) {
  const std::string& why = approval.blocked_id;
  if (why.empty()) return {};
  if (why == urnet::SidecarStandingBlockedAdmin) return Loc("approvals_lasting_admin");
  // another person of the Team gave it
  if (why == "approver") return Loc("approvals_lasting_approver");
  if (why == urnet::SidecarStandingBlockedElsewhere && !approval.ends_on_device_name.empty()) {
    return Say("approvals_lasting_elsewhere", InSentence(approval.ends_on_device_name));
  }
  return Loc("approvals_lasting_device");
}

// What came of the last Take back. One that isn't known never reads as done.
hstring OutcomeWords(const std::string& id, const Approval* approval) {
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
    const hstring blocked = approval ? BlockedWords(*approval) : hstring{};
    if (!blocked.empty()) return blocked;
  }
  return Loc("approvals_lasting_still");
}

// What ends with it, for the question.
std::vector<hstring> EffectWords(const Approval& approval) {
  const std::string& kind = approval.kind_id;
  if (kind == urnet::SidecarStandingKindProgramShare) {
    // the device that answers the link
    const std::string& host = approval.host_name.empty() ? approval.device_name : approval.host_name;
    if (host.empty()) return {};
    return {Say("programs_revoke_body", InSentence(host))};
  }
  if (kind == urnet::SidecarStandingKindProgramSchedule) return {Loc("programs_unschedule_body")};
  if (kind == urnet::SidecarStandingKindRepository) {
    return {Loc("git_repository_remove_note"), Loc("git_repository_remove_copies")};
  }
  if (kind == urnet::SidecarStandingKindAlwaysFinish || kind == urnet::SidecarStandingKindTemplate) {
    return {Loc("approvals_lasting_ask_body")};
  }
  if (kind == urnet::SidecarStandingKindNetwork) return {Loc("approvals_lasting_ask_network")};
  if (kind == urnet::SidecarStandingKindExpose) return {Loc("approvals_lasting_ask_expose")};
  if (kind == urnet::SidecarStandingKindEgress) return {Loc("approvals_lasting_ask_egress")};
  if (kind == urnet::SidecarStandingKindGroupAddress) return {Loc("approvals_lasting_ask_address")};
  if (kind == urnet::SidecarStandingKindSpendingLimit) return {Loc("approvals_lasting_ask_limit")};
  if (kind == urnet::SidecarStandingKindMailServer) return {Loc("approvals_lasting_ask_mail_server")};
  // the device that loses it
  const std::string& device =
      approval.device_name.empty() ? approval.target_device_name : approval.device_name;
  // with no name for the device, what the title says is all there is
  if (device.empty()) return {};
  return {Say("approvals_lasting_ask_access", InSentence(device))};
}

class LastingApprovalsScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit LastingApprovalsScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("approvals_lasting_title")) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openStandingApprovalsViewController(api);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    Show(Items(snapshot));
    const Approval* selected = snapshot && snapshot->selected ? &*snapshot->selected : nullptr;
    if (selected && !snapshot->selected_gone) {
      ShowApproval(*selected);
    } else {
      CloseInner();
      // one that has ended, here or on another device, takes its page with it
      if (snapshot && snapshot->selected_gone) Act([](const Controller& c) { c.select(""); });
    }
    ShowQuestion(snapshot && snapshot->review ? &*snapshot->review : nullptr);
  }

 private:
  // ---- the list ----

  std::vector<kit::Item> Items(const Snapshot* snapshot) {
    std::vector<kit::Item> items;
    items.push_back({.key = "note", .part = kit::Note{Loc("approvals_lasting_note")}});
    if (snapshot) AddNotice(items, *snapshot);
    if (snapshot && !ValuesOf(snapshot->unread_kind_ids).empty()) {
      items.push_back(MessageItem("unread", Loc("approvals_lasting_some_unread"),
                                  kit::Action{.label = Loc("retry"), .run = [this] { Refresh(); }}));
    }
    items.push_back(ReadItem(snapshot, {.empty = std::wstring(Loc("approvals_lasting_empty")),
                                        .failed = std::wstring(Loc("approvals_failed"))}));
    if (!snapshot) return items;
    if (HasContent(*snapshot)) AddApprovals(items, *snapshot);
    // they show also where nothing stands any more
    AddEnded(items, *snapshot);
    return items;
  }

  void AddNotice(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    if (!snapshot.notice || snapshot.review) return;
    const Approval* about = snapshot.notice->approval ? &*snapshot.notice->approval : nullptr;
    // its own page says it
    if (about && snapshot.selected && !snapshot.selected_gone && snapshot.selected->key == about->key) return;
    const hstring words = OutcomeWords(snapshot.notice->outcome_id, about);
    if (words.empty()) return;
    items.push_back(MessageItem("notice", words, kit::Action{.label = Loc("got_it"), .run = [this] {
                                                               Act([](const Controller& c) { c.dismissNotice(); });
                                                             }}));
  }

  void AddApprovals(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    const bool large = snapshot.size_id == urnet::SidecarSizeLarge;
    if (large || !snapshot.query.empty() || !snapshot.filter_id.empty()) AddSearch(items, snapshot);
    const auto& approvals = ValuesOf(snapshot.approvals);
    if (approvals.empty() && !snapshot.query.empty()) {
      items.push_back({.key = "none", .part = kit::Note{Say("search_none_found", InSentence(snapshot.query))}});
    }
    // the sdk gives a middle list by group, so a new one begins where the group changes
    const bool grouped = snapshot.size_id == urnet::SidecarSizeMedium;
    kit::Group group;
    std::string groupId;
    const auto close = [&] {
      if (group.rows.empty()) return;
      if (const hstring title = grouped ? GroupWords(groupId) : hstring{}; !title.empty()) {
        items.push_back({.key = "title-" + groupId, .part = kit::SectionTitle{title}});
      }
      items.push_back({.key = "group-" + groupId, .part = std::exchange(group, {})});
    };
    for (const Approval& approval : approvals) {
      if (grouped && approval.group_id != groupId) {
        close();
        groupId = approval.group_id;
      }
      group.rows.push_back(RowOf(approval));
    }
    close();
    if (snapshot.more_approvals) {
      AddMore(items, "more", [this] { Act([](const Controller& c) { c.loadMore(); }); });
    }
    if (snapshot.is_cut) items.push_back({.key = "cut", .part = kit::Note{Loc("approvals_lasting_cut")}});
  }

  void AddSearch(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    items.push_back({.key = "search",
                     .part = kit::Search{.name = Loc("approvals_lasting_search"),
                                         .query = winrt::to_hstring(snapshot.query),
                                         .changed = [this](std::string query) {
                                           Act([query = std::move(query)](const Controller& c) { c.setQuery(query); });
                                         }}});
    kit::Filters filters;
    for (const auto& group : ValuesOf(snapshot.groups)) {
      const hstring title = GroupWords(group.group_id);
      if (title.empty()) continue;
      filters.filters.push_back({.key = group.group_id,
                                 .label = FactsLine({title, CountText(group.count)}),
                                 .on = group.group_id == snapshot.filter_id});
    }
    // one at a time, and none is all of them
    filters.toggled = [this](const std::string& key, bool on) {
      Act([id = on ? key : std::string()](const Controller& c) { c.setFilter(id); });
    };
    if (!filters.filters.empty()) items.push_back({.key = "filters", .part = std::move(filters)});
  }

  static void AddMore(std::vector<kit::Item>& items, const char* key, std::function<void()> more) {
    std::vector<kit::Action> actions{{.label = Loc("bot_run_show_more"), .run = std::move(more)}};
    items.push_back({.key = key, .part = kit::Actions{.actions = std::move(actions)}});
  }

  kit::Row RowOf(const Approval& approval) {
    return {.key = approval.key,
            .title = KindWords(approval),
            .whole = true,
            .supporting = FactsLine({NameText(approval.name), SettingWords(approval), NameText(approval.host_name),
                                     ForWords(approval), UsesWords(approval), EndWords(approval)}),
            .end = approval.is_taking_back ? kit::End::Busy(Loc("approvals_lasting_take_back")) : kit::End::Go(),
            .press = [this, key = approval.key] { Act([key](const Controller& c) { c.select(key); }); }};
  }

  // What was taken back, and where. There is nothing to press.
  void AddEnded(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    kit::Group group;
    for (const Ended& ended : ValuesOf(snapshot.ended)) {
      const hstring on =
          Say("approvals_lasting_ended_on", InSentence(ended.ended_on_name),
              InSentence(DateTimeText(ended.ended_at_millis)));
      const hstring name = ended.approval ? NameLines(*ended.approval) : hstring{};
      group.rows.push_back({.key = "ended-" + ended.key,
                            .title = ended.approval ? KindWords(*ended.approval) : Loc("approvals_lasting_done"),
                            .whole = true,
                            .supporting = name.empty() ? on : name + L"\n" + on});
    }
    if (group.rows.empty()) return;
    items.push_back({.key = "ended-title", .part = kit::SectionTitle{Loc("approvals_lasting_ended")}});
    items.push_back({.key = "ended", .part = std::move(group)});
    if (snapshot.more_ended) {
      AddMore(items, "more-ended", [this] { Act([](const Controller& c) { c.loadMoreEnded(); }); });
    }
  }

  // ---- one of them ----

  void ShowApproval(const Approval& approval) {
    OpenInner(approval.key, KindWords(approval), [this] { Act([](const Controller& c) { c.select(""); }); });
    std::vector<kit::Item> items;
    kit::Group facts;
    const auto add = [&facts](const char* key, const hstring& title, const hstring& line = {}) {
      if (title.empty()) return;
      facts.rows.push_back({.key = key, .title = title, .whole = true, .supporting = line});
    };
    add("name", approval.name.empty() ? NameText(approval.host_name) : NameText(approval.name),
        approval.name.empty() ? hstring{} : NameText(approval.host_name));
    add("setting", SettingWords(approval));
    add("for", ForWords(approval));
    // the device that has the access to that one
    if (approval.group_id == urnet::SidecarStandingGroupDevices && !approval.target_device_name.empty() &&
        !approval.device_name.empty()) {
      facts.rows.push_back({.key = "device",
                            .title = Loc("approval_field_device"),
                            .whole = true,
                            .supporting = NameText(approval.device_name)});
    }
    add("approved", ApprovedWords(approval), DateTimeText(approval.approved_at_millis));
    add("uses", UsesWords(approval));
    add("end", EndWords(approval));
    if (approval.cloud_computers) add("cloud", Loc("approvals_lasting_cloud"));
    // Whose limit it is, else who asked for it. An agent that isn't open here has no name,
    // and its id says nothing.
    const std::string& agent = approval.for_agent_name.empty() ? approval.agent_name : approval.for_agent_name;
    if (!agent.empty()) {
      facts.rows.push_back(
          {.key = "agent", .title = Loc("approval_field_agent"), .end = kit::End::Value(NameText(agent))});
    }
    items.push_back({.key = "facts", .part = std::move(facts)});
    if (approval.tainted) {
      items.push_back({.key = "tainted", .part = kit::Note{Loc("approval_note_request_read_outside")}});
    }
    const hstring outcome = OutcomeWords(approval.outcome_id, &approval);
    if (!outcome.empty()) items.push_back(MessageItem("outcome", outcome));
    if (approval.can_take_back || approval.is_taking_back) {
      std::vector<kit::Action> actions{
          {.label = Loc("approvals_lasting_take_back"),
           .run = [this, key = approval.key] { Act([key](const Controller& c) { c.askTakeBack(key); }); },
           .danger = true,
           .busy = approval.is_taking_back}};
      items.push_back({.key = "take-back", .part = kit::Actions{.actions = std::move(actions)}});
    } else if (const hstring blocked = BlockedWords(approval); !blocked.empty() && blocked != outcome) {
      items.push_back({.key = "blocked", .part = kit::Note{blocked}});
    }
    ShowInner(std::move(items));
  }

  static hstring ApprovedWords(const Approval& approval) {
    // nothing was asked for it: the person set it up themselves
    if (approval.approved_at_millis == 0) return Loc("approvals_lasting_no_record");
    if (approval.approved_on_device_name.empty()) return {};
    const std::wstring device = InSentence(approval.approved_on_device_name);
    return approval.approved_with_own_key ? Say("approvals_lasting_own_key", device)
                                          : Say("approvals_lasting_on", device);
  }

  // Names what it takes back, from the question's own approval: the row may have changed.
  void ShowQuestion(const urnet::SidecarStandingApprovalReview* review) {
    if (!review || !review->approval) {
      question_.Close();
      return;
    }
    const Approval& approval = *review->approval;
    SheetParts parts{.title = Loc("approvals_lasting_ask")};
    parts.action = {.label = Loc("approvals_lasting_take_back"),
                    .run = [this, revision = review->revision] {
                      Act([revision](const Controller& c) { c.confirm(revision); });
                    },
                    .danger = true,
                    .busy = approval.is_taking_back,
                    .agrees = true};
    parts.canLeave = !approval.is_taking_back;
    const hstring name = NameLines(approval);
    kit::Group what;
    what.rows.push_back({.key = "what",
                         .title = KindWords(approval),
                         .whole = true,
                         .supporting = name.empty() ? ForWords(approval) : name + L"\n" + ForWords(approval)});
    parts.items.push_back({.key = "approval", .part = std::move(what)});
    int number = 0;
    for (const hstring& effect : EffectWords(approval)) {
      parts.items.push_back({.key = "effect-" + std::to_string(number++), .part = kit::Words{effect}});
    }
    parts.asked = AskedBy(approval, {"is_taking_back", "outcome_id", "version"});
    question_.Show(root(), context(), std::move(parts),
                   [this] { Act([](const Controller& c) { c.cancelReview(); }); });
  }

  SheetSlot question_;
};

// ---- to look at with no account ------------------------------------------------

Approval SampleOf(int number, const char* kind, const char* group, const char* name) {
  Approval approval;
  approval.key = std::to_string(number);
  approval.version = 1;
  approval.kind_id = kind;
  approval.group_id = group;
  approval.name = name;
  approval.device_name = "Studio";
  approval.approved_on_device_name = "Pixel 9";
  approval.approved_at_millis = 1'766'000'000'000 - number * int64_t{86'400'000};
  approval.can_take_back = true;
  return approval;
}

// One of every kind.
std::vector<Approval> SampleKinds() {
  std::vector<Approval> all;
  all.push_back(SampleOf(1, urnet::SidecarStandingKindProgramShare, urnet::SidecarStandingGroupPrograms, "Trip board"));
  all.back().host_name = "trips.example";
  all.push_back(SampleOf(2, urnet::SidecarStandingKindProgramSchedule, urnet::SidecarStandingGroupPrograms,
                         "Weekly report"));
  all.push_back(SampleOf(3, urnet::SidecarStandingKindRepository, urnet::SidecarStandingGroupRepositories,
                         "git.example/northwind/site"));
  all.back().cloud_computers = true;
  all.push_back(SampleOf(4, urnet::SidecarStandingKindAlwaysFinish, urnet::SidecarStandingGroupRepeated, ""));
  all.push_back(SampleOf(5, urnet::SidecarStandingKindTemplate, urnet::SidecarStandingGroupRepeated,
                         "billing@northwind.example"));
  all.back().action_id = "mail_send";
  all.back().agent_name = "Mira";
  all.back().use_count = 20;
  all.back().use_left_count = 12;
  all.back().expires_at_millis = 1'798'000'000'000;
  all.back().tainted = true;
  all.push_back(SampleOf(6, urnet::SidecarStandingKindListen, urnet::SidecarStandingGroupDevices, "tcp 8080"));
  all.push_back(SampleOf(7, urnet::SidecarStandingKindPublish, urnet::SidecarStandingGroupDevices, "tcp 443"));
  all.push_back(SampleOf(8, urnet::SidecarStandingKindForward, urnet::SidecarStandingGroupDevices, "tcp 5000"));
  all.push_back(SampleOf(9, urnet::SidecarStandingKindRoute, urnet::SidecarStandingGroupDevices, "home.example"));
  all.push_back(SampleOf(10, urnet::SidecarStandingKindDevice, urnet::SidecarStandingGroupDevices, ""));
  all.back().target_device_name = "Work laptop";
  all.push_back(SampleOf(11, urnet::SidecarStandingKindNetwork, urnet::SidecarStandingGroupNetworks, "Printer"));
  all.push_back(SampleOf(12, urnet::SidecarStandingKindAccess, urnet::SidecarStandingGroupDevices, "Files"));
  // what the person started themselves
  all.push_back(SampleOf(13, urnet::SidecarStandingKindExpose, urnet::SidecarStandingGroupDevices, "8080, 192.0.2.0/24"));
  all.push_back(SampleOf(14, urnet::SidecarStandingKindEgress, urnet::SidecarStandingGroupDevices, ""));
  all.back().egress_mode_id = urnet::SidecarStandingEgressExits;
  all.push_back(SampleOf(15, urnet::SidecarStandingKindGroupAddress, urnet::SidecarStandingGroupDevices,
                         "billing@northwind.example"));
  all.push_back(SampleOf(16, urnet::SidecarStandingKindSpendingLimit, urnet::SidecarStandingGroupDevices, "$10.00"));
  all.back().period_id = urnet::SidecarStandingPeriodDay;
  all.back().for_agent_name = "Mira";
  all.push_back(SampleOf(17, urnet::SidecarStandingKindMailServer, urnet::SidecarStandingGroupDevices, "old-mail.example"));
  return all;
}

Snapshot SampleOfAll(std::vector<Approval> approvals, const char* size) {
  Snapshot snapshot;
  snapshot.read = SampleRead(approvals.empty() ? "empty" : "content");
  snapshot.size_id = size;
  snapshot.approval_count = snapshot.match_count = static_cast<int64_t>(approvals.size());
  urnet::SidecarStandingApprovalGroupList groups;
  for (const Approval& approval : approvals) {
    if (groups.empty() || groups.back().group_id != approval.group_id) groups.push_back({approval.group_id, 0});
    ++groups.back().count;
  }
  snapshot.groups = std::move(groups);
  snapshot.approvals = std::move(approvals);
  return snapshot;
}

Snapshot SampleMany(const char* size) {
  std::vector<Approval> all;
  int number = 0;
  for (const char* group : {urnet::SidecarStandingGroupPrograms, urnet::SidecarStandingGroupRepositories,
                            urnet::SidecarStandingGroupDevices}) {
    for (const Approval& approval : SampleKinds()) {
      if (approval.group_id != group) continue;
      for (int i = 0; i < 4; ++i) {
        all.push_back(approval);
        all.back().key = std::to_string(++number);
      }
    }
  }
  return SampleOfAll(std::move(all), size);
}

Snapshot SampleOpen(size_t index) {
  Snapshot snapshot = SampleOfAll(SampleKinds(), urnet::SidecarSizeSmall);
  snapshot.selected = snapshot.approvals->at(index);
  return snapshot;
}

urnet::SidecarStandingApprovalEndedList SampleEnded() {
  Ended ended;
  ended.key = "20";
  ended.approval = SampleOf(20, urnet::SidecarStandingKindRepository, urnet::SidecarStandingGroupRepositories,
                            "git.example/northwind/old");
  ended.ended_on_name = "Pixel 9";
  ended.ended_at_millis = 1'766'000'000'000;
  return {std::move(ended)};
}

}  // namespace

void AddLastingApprovals(Areas& areas) {
  areas.AddScreen(kLastingApprovals, MakesScreen<LastingApprovalsScreen>());
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<LastingApprovalsScreen>(std::move(sample)),
                            .at = {{"settings"}, {kLastingApprovals}}});
  };
  add("lasting", SampleOfAll(SampleKinds(), urnet::SidecarSizeSmall));
  add("lasting-groups", SampleMany(urnet::SidecarSizeMedium));
  Snapshot many = SampleMany(urnet::SidecarSizeLarge);
  many.more_approvals = many.is_cut = true;
  add("lasting-many", std::move(many));
  Snapshot none = SampleMany(urnet::SidecarSizeLarge);
  none.query = "bank";
  none.approvals.reset();
  add("lasting-no-match", std::move(none));
  add("lasting-empty", SampleOfAll({}, urnet::SidecarSizeSmall));
  Snapshot ended = SampleOfAll({}, urnet::SidecarSizeSmall);
  ended.ended = SampleEnded();
  ended.ended_count = 1;
  ended.notice.emplace();
  ended.notice->outcome_id = urnet::SidecarStandingOutcomeDoneUntold;
  add("lasting-ended", std::move(ended));
  Snapshot unread = SampleOfAll(SampleKinds(), urnet::SidecarSizeSmall);
  unread.unread_kind_ids = urnet::StringList{urnet::SidecarStandingKindTemplate};
  add("lasting-unread", std::move(unread));
  add("lasting-one", SampleOpen(4));
  Snapshot blocked = SampleOpen(9);
  blocked.selected->can_take_back = false;
  blocked.selected->blocked_id = urnet::SidecarStandingBlockedElsewhere;
  blocked.selected->ends_on_device_name = "Work laptop";
  add("lasting-elsewhere", std::move(blocked));
  Snapshot approver = SampleOpen(5);
  approver.selected->can_take_back = false;
  approver.selected->blocked_id = "approver";
  add("lasting-approver", std::move(approver));
  Snapshot refused = SampleOpen(2);
  refused.selected->outcome_id = urnet::SidecarStandingOutcomeNotConfirmed;
  add("lasting-refused", std::move(refused));
  Snapshot waits = SampleOpen(13);
  waits.selected->outcome_id = urnet::SidecarStandingOutcomeAsks;
  add("lasting-waits", std::move(waits));
  add("lasting-limit", SampleOpen(15));
  Snapshot asks = SampleOpen(2);
  asks.review.emplace();
  asks.review->revision = "1";
  asks.review->approval = asks.selected;
  add("lasting-ask", std::move(asks));
}

}  // namespace urnw::sidecar::settings
