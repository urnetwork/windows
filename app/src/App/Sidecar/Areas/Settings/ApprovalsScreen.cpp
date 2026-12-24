// Pending approvals: what waits for this device's decision, and one of them whole.
// What it does stands before its decisions, which stay in view under it, and Approve waits
// until all of it was on the screen.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <optional>

#include "Sidecar/Areas/Compute/PlanCards.h"
#include "Sidecar/Areas/Settings/ApprovalWords.h"
#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Plans.h"

namespace urnw::sidecar::settings {
namespace {

using Controller = urnet::SidecarApprovalsViewController;
using Snapshot = urnet::SidecarApprovalsSnapshot;
using Item = urnet::SidecarApprovalRow;
using Detail = urnet::SidecarApprovalDetail;
using Field = urnet::SidecarApprovalField;
using kit::hstring;

// The ids for support, after all that is asked.
constexpr char kIdsTitle[] = "ids-title";

// The agent read text from outside before it asked.
bool IsTainted(const Field& field) {
  return field.label_id == urnet::SidecarApprovalFieldTainted && field.text == "true";
}

// What the item warns of. What an event warns of stands with the event, too.
std::vector<hstring> WarningsOf(const Detail& detail, bool ofEvents) {
  std::vector<hstring> warnings;
  const auto add = [&warnings](const hstring& text) {
    if (!text.empty() && std::find(warnings.begin(), warnings.end(), text) == warnings.end()) warnings.push_back(text);
  };
  const auto addFlags = [&add](const std::optional<urnet::StringList>& flags) {
    for (const std::string& flag : ValuesOf(flags)) add(winrt::to_hstring(flag));
  };
  const auto& fields = ValuesOf(detail.fields);
  if (std::any_of(fields.begin(), fields.end(), IsTainted)) add(Loc("private_outside"));
  addFlags(detail.flags);
  if (!ofEvents) return warnings;
  for (const auto& event : ValuesOf(detail.events)) {
    addFlags(event.flags);
  }
  return warnings;
}

// The lines, each that changes something with what it replaces. An item's proposal is
// an id, and stands with the other ids.
void AddFields(kit::Facts& facts, const std::optional<urnet::SidecarApprovalFieldList>& fields, bool proposal) {
  for (const Field& field : ValuesOf(fields)) {
    if ((field.label_id == urnet::SidecarApprovalFieldProposal) != proposal) continue;
    // a warning, which stands over all this
    if (IsTainted(field)) continue;
    facts.facts.push_back({ApprovalFieldLabel(field.label_id),
                           ApprovalFieldValue(field.label_id, field.text, field.before, field.changes)});
  }
}

kit::Facts AboutOf(const Detail& detail) {
  kit::Facts about;
  const auto add = [&about](const hstring& label, const hstring& value) {
    if (!value.empty()) about.facts.push_back({label, value});
  };
  add(Loc("device"), NameText(detail.device_name));
  add(Loc("approval_field_raised"), AgoText(detail.at_millis));
  if (detail.template_ || 1 < detail.use_count) {
    add(Loc("settings_approval_uses"), CountText(detail.use_count));
  }
  if (detail.asks_presence) add(Loc("approval_field_confirm"), Loc("other_device_presence_required"));
  AddFields(about, detail.fields, false);
  return about;
}

// An id tells a person nothing, and says to support which item it was. So does the name
// of an act that this build has no words for.
kit::Facts IdsOf(const Detail& detail) {
  kit::Facts ids;
  const auto add = [&ids](const hstring& label, const std::string& id) {
    if (!id.empty()) ids.facts.push_back({label, winrt::to_hstring(id)});
  };
  if (const hstring act = UnnamedApprovalAct(detail.kind_id, detail.action_id); !act.empty()) {
    ids.facts.push_back({Loc("approval_field_act"), act});
  }
  add(Loc("settings_approval_id"), detail.approval_id);
  add(Loc("approval_field_device_id"), detail.device_id);
  add(Loc("team_people_member_id"), detail.member_id);
  AddFields(ids, detail.fields, true);
  return ids;
}

// All that an item asks for. The controller closes one that changed, and this holds where
// it is opened again before the page heard of that. Not whether an event is on, which the
// person says here.
std::string RequestOf(const Detail& detail) {
  std::string request;
  const auto add = [&request](const std::string& text) { request += std::to_string(text.size()) + ":" + text; };
  const auto addFields = [&add](const std::optional<urnet::SidecarApprovalFieldList>& fields) {
    for (const Field& field : ValuesOf(fields)) {
      add(field.label_id);
      add(field.text);
      add(field.changes ? field.before : std::string());
    }
  };
  const auto addAll = [&add](const std::optional<urnet::StringList>& texts) {
    for (const std::string& text : ValuesOf(texts)) add(text);
  };
  for (const std::string& text : {detail.key, detail.kind_id, detail.action_id, detail.device_name, detail.device_id,
                                  detail.text, std::to_string(detail.use_count)}) {
    add(text);
  }
  add(detail.safety_number);
  addFields(detail.fields);
  addAll(detail.flags);
  for (const auto& event : ValuesOf(detail.events)) {
    add(event.title);
    add(event.operation_id);
    addFields(event.fields);
    addAll(event.flags);
  }
  for (const auto& worker : ValuesOf(detail.workers)) add(worker.device_id);
  return request;
}

// "Nothing waits" is said of an answer that just came. An older one, or none for want of a
// connection, shows the line that says so, with its Retry.
std::optional<urnet::SidecarReadState> ReadOf(const Snapshot* snapshot) {
  if (!snapshot || !snapshot->read) return std::nullopt;
  urnet::SidecarReadState read = *snapshot->read;
  const bool offline = read.stale == urnet::SidecarStaleOffline;
  const bool old = offline || read.stale == urnet::SidecarStaleRefreshFailed;
  if ((old && read.state == urnet::SidecarReadEmpty) || (offline && read.state == urnet::SidecarReadFailed)) {
    read.state = urnet::SidecarReadContent;
  }
  return read;
}

class ApprovalsScreen final : public ListScreen<Controller, Snapshot, Item> {
 public:
  explicit ApprovalsScreen(const ScreenContext& context)
      : ListScreen(context, Loc("settings_pending_approvals"), Loc("approvals_failed"),
                   {.row = [this](const Item& item) { return RowOf(item); }},
                   {.atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewest(at); }); }}) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openApprovalsViewController(api); });
    listening_ = context.plans->Listen([this] { ShowList(nullptr, Head()); });
    // a member may have asked since the plans were read
    context.plans->Act([](const Plans::Controller& c) { c.refresh(); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    // the list holds them
    if (shown_) shown_->rows.reset();
    ShowList(snapshot, Head());
    if (snapshot && snapshot->detail) {
      ShowDetail(*snapshot, *snapshot->detail);
    } else {
      CloseInner();
      item_ = nullptr;
      itemKey_.clear();
    }
  }

 private:
  kit::Row RowOf(const Item& item) {
    return {.key = item.key,
            .title = ApprovalTitle(item.kind_id, item.action_id),
            .supporting = FactsLine({NameText(item.device_name), AgoText(item.at_millis),
                                     item.refused ? Loc("approval_refused_here") : hstring{}}),
            .end = kit::End::Go(),
            .press = [this, key = item.key] { Act([key](const Controller& c) { c.open(key); }); }};
  }

  void AddOutcome(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    const hstring outcome = ApprovalOutcome(snapshot.outcome_id, snapshot.outcome_text, snapshot.closed_id);
    if (outcome.empty()) return;
    items.push_back(
        MessageItem("outcome", outcome,
                    kit::Action{.label = Loc("dismiss"),
                                .run = [this] { Act([](const Controller& c) { c.dismissOutcome(); }); }}));
  }

  void ShowDetail(const Snapshot& snapshot, const Detail& detail) {
    const std::string& deciding = snapshot.deciding_id;
    const bool idle = deciding.empty();
    if (!item_ || itemKey_ != detail.key) {
      itemKey_ = detail.key;
      item_ = AskedPage::Make([this](std::vector<kit::Action> foot) { inner().SetFoot(std::move(foot)); });
    }
    OpenInner(detail.key, ApprovalTitle(detail.kind_id, detail.action_id),
              [this] { Act([](const Controller& c) { c.closeDetail(); }); }, item_->root());
    std::vector<kit::Item> items;
    AddOutcome(items, snapshot);
    if (!detail.refused_text.empty()) {
      items.push_back(MessageItem("refused", winrt::to_hstring(detail.refused_text)));
    }
    // before what they are about, so they are read first
    AddWarnings(items, "warning-", WarningsOf(detail, false));
    items.push_back({.key = "about", .part = AboutOf(detail)});
    if (!detail.safety_number.empty()) {
      items.push_back({.key = "safety-title", .part = kit::SectionTitle{Loc("team_wait_number")}});
      items.push_back({.key = "safety",
                       .part = kit::Words{winrt::to_hstring(detail.safety_number), kit::WordsUse::Code}});
    }
    if (detail.asks_compare) {
      items.push_back(
          {.key = "compare",
           .part = kit::Group{{{.key = "compared",
                                .title = Loc("team_wait_compare"),
                                .whole = true,
                                .end = kit::End::Switch(detail.compared,
                                                        [this, version = detail.version](bool on) {
                                                          Act([version, on](const Controller& c) {
                                                            c.setCompared(version, on);
                                                          });
                                                        }),
                                .enabled = idle}}}});
    }
    // what is approved to the letter, so it wraps as a command does
    const hstring text = NameText(detail.text);
    if (!text.empty()) items.push_back({.key = "text", .part = kit::Words{text, kit::WordsUse::Code}});
    AddEvents(items, detail, idle);
    AddWorkers(items, detail);
    kit::Facts ids = IdsOf(detail);
    if (!ids.facts.empty()) {
      items.push_back({.key = kIdsTitle, .part = kit::SectionTitle{Loc("approval_for_support")}});
      items.push_back({.key = "ids", .part = std::move(ids)});
    }
    Asked asked;
    if (detail.offers_approve) asked = {RequestOf(detail), WarningsOf(detail, true), kIdsTitle};
    item_->Show(std::move(items), std::move(asked), DecisionsOf(detail, deciding));
  }

  static void AddWarnings(std::vector<kit::Item>& items, const std::string& key, const std::vector<hstring>& warnings) {
    for (size_t i = 0; i < warnings.size(); ++i) {
      AddSaid(items, key + std::to_string(i), warnings[i], kit::Tone::Caution);
    }
  }

  // A calendar write's events, each with the switch that says whether it goes.
  void AddEvents(std::vector<kit::Item>& items, const Detail& detail, bool idle) {
    const auto& events = ValuesOf(detail.events);
    const bool choose = detail.offers_approve && 1 < events.size();
    for (const auto& event : events) {
      const std::string key = "event-" + std::to_string(event.index);
      kit::Row row{.key = key,
                   .title = event.title.empty() ? Loc("none") : NameText(event.title),
                   .whole = true,
                   .supporting = ApprovalOperation(event.operation_id)};
      if (choose) {
        row.enabled = idle;
        row.end = kit::End::Switch(event.on, [this, index = event.index](bool on) {
          Act([index, on](const Controller& c) { c.setEventOn(index, on); });
        });
      }
      items.push_back({.key = key, .part = kit::Group{{std::move(row)}}});
      std::vector<hstring> warnings;
      for (const std::string& flag : ValuesOf(event.flags)) warnings.push_back(winrt::to_hstring(flag));
      AddWarnings(items, key + "-warning-", warnings);
      kit::Facts facts;
      AddFields(facts, event.fields, false);
      items.push_back({.key = key + "-facts", .part = std::move(facts)});
    }
  }

  void AddWorkers(std::vector<kit::Item>& items, const Detail& detail) {
    std::vector<kit::Row> rows;
    for (const auto& worker : ValuesOf(detail.workers)) {
      rows.push_back({.key = worker.device_id,
                      .title = winrt::to_hstring(worker.device_id),
                      .whole = true,
                      .supporting = FactsLine(
                          {Say("approval_device_added", InSentence(AgoText(worker.admitted_at_millis))),
                           worker.changed_at_millis != 0
                               ? Say("bot_sessions_last_active", InSentence(AgoText(worker.changed_at_millis)))
                               : hstring{}})});
    }
    if (rows.empty()) return;
    items.push_back({.key = "workers-title", .part = kit::SectionTitle{Loc("approval_old_devices")}});
    items.push_back({.key = "workers", .part = kit::Group{std::move(rows)}});
  }

  void Decide(int64_t version, const char* decision) {
    // the version goes with it, so a decision is of what the person read
    Act([version, decision](const Controller& c) { c.decide(version, decision); });
  }

  std::vector<kit::Action> DecisionsOf(const Detail& detail, const std::string& deciding) {
    const bool idle = deciding.empty();
    const int64_t version = detail.version;
    const kit::Action deny{.label = Loc("bot_run_deny"),
                           .run = [this, version] { Decide(version, urnet::SidecarDecisionDeny); },
                           .enabled = detail.can_deny && idle,
                           .busy = deciding == urnet::SidecarDecisionDeny,
                           .plain = true};
    const kit::Action approve{.label = Loc("bot_run_approve"),
                              .run = [this, version] { Decide(version, urnet::SidecarDecisionApprove); },
                              .enabled = detail.can_approve && idle,
                              .busy = deciding == urnet::SidecarDecisionApprove,
                              .agrees = true};
    const kit::Action revoke{.label = Loc("agent_prefs_revoke"),
                             .run = [this, version] { AskRevoke(version); },
                             .danger = true,
                             .enabled = idle,
                             .busy = deciding == urnet::SidecarDecisionRevoke};
    // the first is the page's filled one, and stands last
    std::vector<kit::Action> buttons;
    if (detail.can_revoke) {
      buttons.push_back(revoke);
    } else if (detail.offers_approve) {
      buttons.push_back(approve);
    }
    if (detail.can_deny) {
      buttons.push_back(deny);
    } else if (detail.can_revoke && detail.offers_approve) {
      buttons.push_back(approve);
    }
    return buttons;
  }

  void AskRevoke(int64_t version) {
    Ask({.title = Loc("approval_revoke_title"),
         .text = Loc("other_device_lost_effect"),
         .action = {.label = Loc("agent_prefs_revoke"),
                    .run = [this, version] { Decide(version, urnet::SidecarDecisionRevoke); },
                    .danger = true}});
  }

  // the open item's
  std::vector<kit::Item> Head() {
    const Snapshot* now = shown_ ? &*shown_ : nullptr;
    std::vector<kit::Item> head;
    compute::AddPlanRequests(head, context());
    // on the open item, where there is one
    if (now && !now->detail) AddOutcome(head, *now);
    head.push_back(PartReadItem("read", ReadOf(now),
                                {.empty = std::wstring(Loc("settings_approvals_empty")),
                                 .failed = std::wstring(Loc("approvals_failed"))}));
    return head;
  }

  std::optional<Snapshot> shown_;
  std::string itemKey_;
  std::shared_ptr<AskedPage> item_;
  Plans::Listening listening_;
};

// ---- previews ------------------------------------------------------------------

Snapshot Sample(int count) {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  urnet::SidecarApprovalRowList rows;
  const std::pair<const char*, const char*> items[] = {{"request", "mail_send"},
                                                       {"request", "calendar_write"},
                                                       {"admission", ""},
                                                       {"request", "something_new"},
                                                       {"recovery_window", ""}};
  for (int i = 0; i < count; ++i) {
    Item item;
    item.key = std::to_string(i);
    item.kind_id = items[i % 5].first;
    item.action_id = items[i % 5].second;
    item.device_name = i % 2 == 0 ? "studio" : "sam-phone";
    item.at_millis = 1'766'000'000'000;
    item.refused = i % 7 == 3;
    rows.push_back(item);
  }
  SampleRows(snapshot.list, snapshot.rows, std::move(rows));
  return snapshot;
}

// `row`: the one of Sample's rows whose page it is.
Detail SampleDetail(int row, const char* kind, const char* action) {
  Detail detail;
  detail.version = 1;
  detail.key = std::to_string(row);
  detail.kind_id = kind;
  detail.action_id = action;
  detail.approval_id = "0e61c1f2-7f3a-4a53-9a7e-2b8f6f1b6a10";
  detail.device_name = row % 2 == 0 ? "studio" : "sam-phone";
  detail.at_millis = 1'766'000'000'000;
  detail.use_count = 1;
  detail.can_deny = detail.offers_approve = detail.can_approve = true;
  return detail;
}

Field SampleField(const char* label, const char* text, const char* before = "", bool changes = false) {
  Field field;
  field.label_id = label;
  field.text = text;
  field.before = before;
  field.changes = changes;
  return field;
}

void AddSamples(Areas& areas) {
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account, .detail = MakesSample<ApprovalsScreen>(sample)});
  };
  add("approvals", Sample(5));
  add("approvals-many", Sample(400));
  Snapshot none;
  none.read = SampleRead("empty");
  add("approvals-none", none);
  // without a connection: what was read before, that nothing waited then, and nothing read
  Snapshot offline = Sample(5);
  offline.read = SampleRead("content", "offline", true);
  add("approvals-offline", offline);
  none.read = SampleRead("empty", "offline", true);
  add("approvals-offline-none", none);
  none.read = SampleRead("failed", "offline", true);
  none.read->updated_at_millis = 0;
  add("approvals-offline-unread", none);
  none.read = SampleRead("failed", "none", true);
  add("approvals-failed", none);

  Snapshot mail = Sample(5);
  mail.detail = SampleDetail(0, "request", "mail_send");
  mail.detail->text =
      "Send mail\nTo: billing@example.com\nSubject: Invoice 4417\n\nHello, please find the invoice for November "
      "attached. It is due in 30 days.";
  add("approval", mail);

  // what warns of it, though it is at the page's top or with an event far down
  Snapshot outside = mail;
  for (int i = 1; i <= 24; ++i) outside.detail->text += "\nLine " + std::to_string(i) + " of a long message.";
  outside.detail->fields = urnet::SidecarApprovalFieldList{SampleField(urnet::SidecarApprovalFieldTainted, "true")};
  add("approval-outside", outside);

  // an act of a later version, whose name is for support alone
  Snapshot unknown = Sample(5);
  unknown.detail = SampleDetail(3, "request", "something_new");
  unknown.detail->text = "Something new\nretries: 3";
  add("approval-unknown", unknown);

  Snapshot calendar = Sample(5);
  calendar.detail = SampleDetail(1, "request", "calendar_write");
  calendar.detail->asks_presence = true;
  urnet::SidecarApprovalEventList events;
  for (int i = 0; i < 2; ++i) {
    urnet::SidecarApprovalEvent event;
    event.index = i;
    event.on = i == 0;
    event.operation_id = i == 0 ? "add" : "change";
    event.title = i == 0 ? "Planning" : "Dentist";
    event.fields = urnet::SidecarApprovalFieldList{
        SampleField(urnet::SidecarApprovalFieldStart, "2027-01-04 10:00", "2027-01-04 09:00", i == 1),
        SampleField(urnet::SidecarApprovalFieldAllDay, "false"),
        SampleField(urnet::SidecarApprovalFieldAttendees, "")};
    if (i == 1) event.flags = urnet::StringList{"events[1].title holds characters shown escaped as \\u{...}"};
    events.push_back(event);
  }
  calendar.detail->events = events;
  add("approval-calendar", calendar);

  Snapshot admission = Sample(5);
  admission.detail = SampleDetail(2, "admission", "");
  admission.detail->safety_number = "04271 55830 19962 70418\n88105 32764 90031 45527\n61390 07745 22816 53904";
  admission.detail->asks_compare = true;
  admission.detail->can_approve = false;
  admission.detail->device_id = "a81f27c0-88f1-4a4f-9c5e-4a1f0c6bb0e4";
  add("approval-admission", admission);

  Snapshot revoke = Sample(5);
  revoke.detail = SampleDetail(4, "recovery_unseen", "");
  revoke.detail->can_revoke = true;
  revoke.detail->offers_approve = false;
  revoke.outcome_id = "refused";
  add("approval-revoke", revoke);
}

}  // namespace

void AddApprovals(Areas& areas) {
  areas.AddScreen("pending_approvals", MakesScreen<ApprovalsScreen>());
  // the sdk's name for where the menu's and a notification's "Needs you" lands
  areas.AddScreen("needs_you", MakesScreen<ApprovalsScreen>());
  AddSamples(areas);
}

}  // namespace urnw::sidecar::settings
