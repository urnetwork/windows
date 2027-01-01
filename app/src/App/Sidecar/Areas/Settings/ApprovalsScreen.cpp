// Pending approvals: what waits for this device's decision, and one of them whole.
// What it does stands before its decisions, which stay in view under it, and Approve waits
// until all of it was on the screen.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <optional>

#include "Sidecar/Areas/Account/SharedSessionWords.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamRepositoryWords.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Compute/PlanCards.h"
#include "Sidecar/Areas/Settings/ApprovalFiles.h"
#include "Sidecar/Areas/Settings/ApprovalKeys.h"
#include "Sidecar/Areas/Settings/ApprovalParts.h"
#include "Sidecar/Areas/Settings/ApprovalWords.h"
#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Areas/Settings/SettingsToConfirm.h"
#include "Sidecar/Core/RemovalWords.h"
#include "Sidecar/Shell/Links.h"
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

// An id tells a person nothing, and says to support which item it was. So does the name
// of an act that this build has no words for.
kit::Facts IdsOf(const Detail& detail) {
  kit::Facts ids;
  const auto add = [&ids](const hstring& label, const std::string& id) {
    if (!id.empty()) ids.facts.push_back({label, winrt::to_hstring(id), true});
  };
  if (const hstring act = UnnamedApprovalAct(detail.kind_id, detail.action_id); !act.empty()) {
    ids.facts.push_back({Loc("approval_field_act"), act});
  }
  add(Loc("settings_approval_id"), detail.approval_id);
  add(Loc("approval_field_device_id"), detail.device_id);
  add(Loc("team_people_member_id"), detail.member_id);
  for (const Field& field : ValuesOf(detail.fields)) {
    if (field.label_id == urnet::SidecarApprovalFieldProposal) add(ApprovalFieldLabel(field.label_id), field.text);
  }
  return ids;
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
    if (context.settingsWaiting) {
      waiting_ = context.settingsWaiting->Listen([this] { ShowList(nullptr, Head()); });
    }
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    // the list holds them
    if (shown_) shown_->rows.reset();
    if (snapshot && snapshot->outcome_id == urnet::SidecarApprovalsOutcomeLosesFiles) return OpenLoss(*snapshot);
    lossOpened_ = false;
    ShowList(snapshot, Head());
    if (snapshot && snapshot->detail) {
      ShowDetail(*snapshot, *snapshot->detail);
    } else {
      CloseInner();
      files_.Leave();
      item_ = nullptr;
      itemKey_.clear();
    }
  }

 private:
  // To answer the alarm takes files with it: nothing was signed. The page of the other devices
  // shows them and asks again. Told before the page goes, so that coming back doesn't open it.
  void OpenLoss(const Snapshot& snapshot) {
    if (std::exchange(lossOpened_, true)) return;
    Act([](const Controller& c) { c.dismissOutcome(); });
    context().open({"other_devices", bot::ArgumentOf({snapshot.outcome_alarm_id, snapshot.outcome_device_key})});
  }

  kit::Row RowOf(const Item& item) {
    return {.key = item.key,
            .title = ApprovalTitle(item.kind_id, item.action_id),
            .supporting = FactsLine({StartOf(item.subject), NameText(item.device_name), AgoText(item.at_millis),
                                     item.answer_unsent ? Loc("bot_run_approval_unsent") : hstring{},
                                     item.refused ? Loc("approval_refused_here") : hstring{},
                                     item.retired ? Loc("approval_retired") : hstring{}}),
            .end = kit::End::Go(),
            .press = [this, key = item.key] { Act([key](const Controller& c) { c.open(key); }); }};
  }

  void AddOutcome(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    const hstring outcome =
        ApprovalOutcome(snapshot.outcome_id, snapshot.outcome_text, snapshot.outcome_unlock_id, snapshot.closed_id);
    if (outcome.empty()) return;
    items.push_back(
        MessageItem("outcome", outcome,
                    kit::Action{.label = Loc("dismiss"),
                                .run = [this] { Act([](const Controller& c) { c.dismissOutcome(); }); }}));
    AddUnlockWays(items, ValuesOf(snapshot.outcome_unlock_ways));
  }

  // Under it, where this computer couldn't ask for its unlock: what the person can do, in
  // the core's order. The request still waits.
  void AddUnlockWays(std::vector<kit::Item>& items, const std::vector<std::string>& ways) {
    kit::Group group;
    for (const std::string& way : ways) {
      const char* key = UnlockWayKey(way);
      if (!key) continue;
      kit::Row row{.key = way, .title = Loc(key), .whole = true};
      if (way == urnet::SidecarUnlockWayKey) row.press = [this] { context().open({"privacy"}); };
      if (way == urnet::SidecarUnlockWayBrowser) row.press = [] { OpenLink("https://ur.io"); };
      if (row.press) row.end = kit::End::Go();
      group.rows.push_back(std::move(row));
    }
    if (!group.rows.empty()) items.push_back({.key = "unlock-ways", .part = std::move(group)});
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
    // this computer can't sign the answer, so another of the person's devices decides it
    // and there is no button here. What `instead` says is what to do about it.
    // TODO: a key that is gone has a sentence of its own, once the approval keys have
    // their page here (decision 1272)
    if (!detail.elsewhere_id.empty() && !detail.instead) {
      items.push_back(MessageItem("elsewhere", Loc("other_device_no_key_here")));
    }
    AddApprovalRequest(items, detail);
    AddClaims(items, detail);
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
    // the core's own text of it, to the letter, where the lines don't say it all
    if (!ApprovalIsWorded(detail) && !detail.text.empty()) {
      items.push_back({.key = "text", .part = kit::Words{NameText(detail.text), kit::WordsUse::Code}});
    }
    files_.Add(items, detail);
    AddEvents(items, detail, idle);
    AddHours(items, detail, idle);
    AddWorkers(items, detail);
    // where Approve would be
    AddApprovalWarnings(items, "reason", detail.reasons);
    // and what the person can do here in its place
    if (detail.instead) AddApprovalMeanings(items, "instead", urnet::SidecarApprovalNoteList{*detail.instead});
    kit::Facts ids = IdsOf(detail);
    if (!ids.facts.empty() || !ValuesOf(detail.support_fields).empty()) {
      items.push_back({.key = kIdsTitle, .part = kit::SectionTitle{Loc("approval_for_support")}});
      AddApprovalLines(items, "ids", detail.support_fields, std::move(ids));
    }
    Asked asked{.endsBefore = kIdsTitle};
    // its run ended: a yes does nothing any more, a no takes it off the list
    if (detail.retired) asked.said.push_back({.key = "retired", .part = kit::Note{Loc("approval_retired")}});
    if (detail.offers_approve) {
      if (detail.access) AddApprovalReplaces(asked.said, *detail.access);
      if (detail.agent) AddApprovalSessionTerms(asked.said, *detail.agent);
      asked.warnings = ApprovalWarningsOf(detail);
      asked.request = ApprovalAsked(detail);
      if (const hstring prompt = ApprovalPromptWords(detail); !prompt.empty()) {
        asked.said.push_back({.key = "prompt", .part = kit::Note{prompt}});
      }
      // the last over the buttons: the yes is for the person too
      if (const hstring letsIn = account::LetsPersonIn(detail); !letsIn.empty()) {
        asked.said.push_back(account::WordsItem("lets-in", letsIn));
      }
    }
    auto decisions = DecisionsOf(detail, deciding);
    if (detail.mail_session && decisions.size() == 3) {
      // The footer holds two buttons. Keep both send choices under its
      // read check, with Deny at the end of the request itself.
      items.push_back({.key = "mail-deny", .part = kit::Actions{.actions = {std::move(decisions.back())}}});
      decisions.pop_back();
    }
    item_->Show(std::move(items), std::move(asked), std::move(decisions));
  }

  // The name that a new device gave itself, and whose it is said to be.
  static void AddClaims(std::vector<kit::Item>& items, const Detail& detail) {
    kit::Facts claims;
    if (!detail.claimed_device_name.empty()) {
      claims.facts.push_back({Loc("name_label"), NameText(detail.claimed_device_name)});
    }
    if (detail.claimed_member_mine) {
      claims.facts.push_back({Loc("approval_claims_whose"), Loc("approval_claims_yours")});
    } else if (!detail.claimed_member_email.empty()) {
      claims.facts.push_back({Loc("approval_claims_whose"), NameText(detail.claimed_member_email)});
    }
    if (claims.facts.empty()) return;
    items.push_back({.key = "claims-note", .part = kit::Note{Loc("approval_claims_note")}});
    items.push_back({.key = "claims", .part = std::move(claims)});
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
      AddApprovalWarnings(items, key + "-warning", event.warnings);
      AddApprovalLines(items, key + "-facts", event.fields);
    }
  }

  // For how long a teammate gets access: as they asked, or less. More is never offered.
  void AddHours(std::vector<kit::Item>& items, const Detail& detail, bool idle) {
    if (!detail.access) return;
    const int64_t until = detail.access->asked_until_millis;
    const auto& choices = ValuesOf(detail.access->hour_choices);
    const bool choose = detail.offers_approve && !choices.empty();
    kit::Group group;
    const auto add = [&](int64_t hours, const hstring& title) {
      kit::Row row{.key = "hours-" + std::to_string(hours), .title = title, .whole = true};
      if (choose) {
        row.enabled = idle;
        row.end = kit::End::Choice(hours == detail.access->hours);
        row.press = [this, version = detail.version, hours] {
          Act([version, hours](const Controller& c) { c.setAccessHours(version, hours); });
        };
      }
      group.rows.push_back(std::move(row));
    };
    add(0, until == 0 ? account::AccessEndText(0) : Say("repo_access_as_asked", InSentence(DateTimeText(until))));
    if (choose) {
      for (const int64_t hours : choices) add(hours, account::AccessHoursText(hours));
    }
    items.push_back({.key = "hours-title", .part = kit::SectionTitle{Loc("repo_access_how_long")}});
    items.push_back({.key = "hours", .part = std::move(group)});
  }

  void AddWorkers(std::vector<kit::Item>& items, const Detail& detail) {
    std::vector<kit::Row> rows;
    for (const auto& worker : ValuesOf(detail.workers)) {
      rows.push_back({.key = worker.device_id,
                      .title = winrt::to_hstring(worker.device_id),
                      .whole = true,
                      .supporting = Say("approval_device_added", InSentence(AgoText(worker.admitted_at_millis)))});
    }
    if (rows.empty()) return;
    items.push_back({.key = "workers-title", .part = kit::SectionTitle{Loc("approval_old_devices")}});
    items.push_back({.key = "workers", .part = kit::Group{std::move(rows)}});
  }

  // Asked for as the person opens it, and never before.
  void ReadFile(const std::string& approval, int64_t index, std::function<void(const ApprovalFiles::File&)> then) {
    Query<ApprovalFiles::File>(
        [attached = host().attached(), approval, index](const Controller&) -> ApprovalFiles::File {
          try {
            auto file = attached ? attached->sidecar.getApprovals().readFile(approval, index) : std::nullopt;
            return file ? std::make_shared<const urnet::SidecarApprovalFile>(std::move(*file)) : nullptr;
          } catch (const std::exception&) {
            // said on its row
            return nullptr;
          }
        },
        std::move(then));
  }

  // The person has the file in front of them: only then can the message be approved.
  void SayFileDrawn(const std::string& approval, int64_t index) {
    Act([attached = host().attached(), approval, index](const Controller&) {
      if (attached) attached->sidecar.getApprovals().sayFileShown(approval, index);
    });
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
    const kit::Action approve{.label = detail.mail_session ? Loc("approval_mail_send_one") : Loc("bot_run_approve"),
                              .run = [this, version] { Decide(version, urnet::SidecarDecisionApprove); },
                              .enabled = detail.can_approve && idle && !files_.holds(),
                              .busy = deciding == urnet::SidecarDecisionApprove,
                              .agrees = true};
    const kit::Action revoke{.label = Loc("agent_prefs_revoke"),
                             .run = [this, version, hint = detail.sign_out_hint_id] { AskRevoke(version, hint); },
                             .danger = true,
                             .enabled = idle,
                             .busy = deciding == urnet::SidecarDecisionRevoke};
    // the first is the page's filled one, and stands last
    std::vector<kit::Action> buttons;
    if (detail.can_revoke) {
      buttons.push_back(revoke);
    } else if (detail.offers_approve) {
      if (detail.mail_session) {
        auto session = approve;
        session.label = Loc("burner_send");
        session.run = [this, version] { Decide(version, urnet::SidecarDecisionMailSession); };
        session.busy = deciding == urnet::SidecarDecisionMailSession;
        buttons.push_back(std::move(session));
      }
      buttons.push_back(approve);
    }
    if (detail.can_deny) {
      buttons.push_back(deny);
    } else if (detail.can_revoke && detail.offers_approve) {
      buttons.push_back(approve);
    }
    return buttons;
  }

  void AskRevoke(int64_t version, const std::string& signOutHint) {
    const char* hint = SignOutHintKey(signOutHint);
    Ask({.title = Loc("approval_revoke_title"),
         .text = bot::RowLines({Loc("other_device_lost_effect"), hint ? Loc(hint) : hstring{}}),
         .action = {.label = Loc("agent_prefs_revoke"),
                    .run = [this, version] { Decide(version, urnet::SidecarDecisionRevoke); },
                    .danger = true}});
  }

  // Answers of the person's sessions that wait before they go to a teammate. They are read
  // and sent on the session's own page alone.
  void AddAnswers(std::vector<kit::Item>& head, const std::vector<urnet::SidecarTeamAgentWaitingAnswer>& answers) {
    kit::Group group;
    for (const auto& answer : answers) {
      group.rows.push_back({.key = "answer-" + answer.id,
                            .title = Say("agent_access_answer_ready", InSentence(answer.agent_name),
                                         account::TeammateIn(answer.person_name, {})),
                            .whole = true,
                            .end = kit::End::Go(),
                            .press = [this, name = answer.agent_name] {
                              context().follow(Section::Bot, {{"T8", name}});
                            }});
    }
    if (!group.rows.empty()) head.push_back({.key = "answers", .part = std::move(group)});
  }

  // the open item's
  std::vector<kit::Item> Head() {
    const Snapshot* now = shown_ ? &*shown_ : nullptr;
    std::vector<kit::Item> head;
    AddSettingsWaiting(head, context().settingsWaiting.get(), [this] { context().open({kSettingsToConfirm, ""}); });
    compute::AddPlanRequests(head, context());
    if (now) AddAnswers(head, ValuesOf(now->answers));
    // on the open item, where there is one
    if (now && !now->detail) AddOutcome(head, *now);
    head.push_back(PartReadItem("read", ReadOf(now),
                                {.empty = std::wstring(Loc("settings_approvals_empty")),
                                 .failed = std::wstring(Loc("approvals_failed"))}));
    return head;
  }

  std::optional<Snapshot> shown_;
  bool lossOpened_ = false;
  // opened before a message that has them is approved
  SheetSlot fileSheet_;
  ApprovalFiles files_{{
      .read = [this](const std::string& approval, int64_t index,
                     std::function<void(const ApprovalFiles::File&)> then) { ReadFile(approval, index, std::move(then)); },
      .show = [this](SheetParts sheet) { fileSheet_.Show(root(), context(), std::move(sheet), [] {}); },
      .close = [this] { fileSheet_.Close(); },
      .drawn = [this](const std::string& approval, int64_t index) { SayFileDrawn(approval, index); },
      .changed =
          [this] {
            if (shown_ && shown_->detail) ShowDetail(*shown_, *shown_->detail);
          },
  }};
  std::string itemKey_;
  std::shared_ptr<AskedPage> item_;
  Plans::Listening listening_;
  SettingsWaiting::Listening waiting_;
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
    if (i % 5 == 0) item.subject = "Invoice 4417";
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

urnet::SidecarApprovalNoteValue SampleValue(const char* kind, const char* id, const char* text, int64_t number = 0) {
  urnet::SidecarApprovalNoteValue value;
  value.kind_id = kind;
  value.id = id;
  value.text = text;
  value.number = number;
  return value;
}

Field SampleLine(const char* label, std::vector<urnet::SidecarApprovalNoteValue> values, int64_t entry = 0,
                 bool outside = false) {
  Field field;
  field.label_id = label;
  field.name = label;
  field.values = urnet::SidecarApprovalNoteValueList(std::move(values));
  field.entry_number = entry;
  field.outside = outside;
  return field;
}

urnet::SidecarApprovalNote SampleNote(const char* id, const char* field = "",
                                      std::vector<urnet::SidecarApprovalNoteValue> values = {},
                                      const char* text = "") {
  urnet::SidecarApprovalNote note;
  note.id = id;
  note.field_id = field;
  note.values = urnet::SidecarApprovalNoteValueList(std::move(values));
  note.text = text;
  return note;
}

// A recovery that somebody started with a code, the first in the list: whose code it was,
// `stands` for what stops it, and from when its device can get in.
Snapshot SampleRecovery(const char* stands, bool mine) {
  constexpr int64_t kAt = 1'735'819'200'000;
  Snapshot snapshot = Sample(5);
  Item recovery = snapshot.rows->back();
  recovery.at_millis = kAt;
  snapshot.rows->pop_back();
  snapshot.rows->insert(snapshot.rows->begin(), std::move(recovery));
  snapshot.detail = SampleDetail(4, urnet::SidecarApprovalKindRecoveryWindow, "");
  Detail& detail = *snapshot.detail;
  detail.device_name.clear();
  detail.claimed_device_name = "Noor\u2019s new phone";
  detail.claimed_member_email = "noor@example.org";
  detail.claimed_member_mine = detail.can_deny = mine;
  detail.at_millis = kAt;
  urnet::SidecarApprovalNoteList says;
  says.push_back(
      SampleNote(mine ? urnet::SidecarApprovalNoteDoesRecoverMine : urnet::SidecarApprovalNoteDoesRecoverAsk));
  says.push_back(SampleNote(stands));
  says.push_back(SampleNote(urnet::SidecarApprovalNoteDoesRecoverFrom, "",
                            {SampleValue(urnet::SidecarApprovalValueTime, "time", "", kAt + 72 * 3'600'000LL)}));
  detail.meanings = std::move(says);
  return snapshot;
}

void SetWorded(auto& detail) {
  if constexpr (requires { detail.worded; }) detail.worded = true;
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
  Snapshot retired = mail;
  retired.rows->front().retired = retired.detail->retired = true;
  add("approval-retired", retired);
  retired.outcome_id = urnet::SidecarApprovalsOutcomeEnded;
  add("approval-ended", retired);

  // the parts by their ids, which say all of it
  Snapshot record = Sample(5);
  record.detail = SampleDetail(0, "request", "dns_set");
  record.detail->meanings = urnet::SidecarApprovalNoteList{SampleNote(urnet::SidecarApprovalNoteDoesSetRecord)};
  record.detail->warnings = urnet::SidecarApprovalNoteList{
      SampleNote(urnet::SidecarApprovalNoteRequestHighRisk),
      SampleNote(urnet::SidecarApprovalNoteHostInternational, "",
                 {SampleValue("content", urnet::SidecarApprovalFieldHost, "xn--mnchen-3ya.example")})};
  record.detail->fields = urnet::SidecarApprovalFieldList{
      SampleLine(urnet::SidecarApprovalFieldRecordName, {SampleValue("content", "", "www.example.com")}),
      SampleLine(urnet::SidecarApprovalFieldRecordType, {SampleValue("content", "", "TXT")}),
      SampleLine(urnet::SidecarApprovalFieldRecordValue,
                 {SampleValue("content", "", "v=spf1 include:mail.example.com -all")}),
      SampleLine(urnet::SidecarApprovalFieldBudget,
                 {SampleValue(urnet::SidecarApprovalValueAmount, "", "USD", 12'500'000'000)}),
      SampleLine(urnet::SidecarApprovalFieldReadOnly, {SampleValue("word", urnet::SidecarApprovalWordYes, "true")}),
      SampleLine(urnet::SidecarApprovalFieldAgentReason,
                 {SampleValue("content", "", "The mail provider asks for this record.")}, 0, true),
      SampleLine(urnet::SidecarApprovalFieldAnswerBy, {SampleValue("time", "", "", 1'766'003'600'000)})};
  record.detail->support_fields = urnet::SidecarApprovalFieldList{
      SampleLine(urnet::SidecarApprovalFieldRunId, {SampleValue("code", "", "5b1f0a34-99c1-4b1e-8a57-0f6b7f2f1c11")}),
      SampleLine(urnet::SidecarApprovalFieldContentHash,
                 {SampleValue("code", "", "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08")})};
  SetWorded(*record.detail);
  add("approval-record", record);

  // several entries, each with a long text
  Snapshot files = Sample(5);
  files.detail = SampleDetail(0, "request", "program_share");
  files.detail->meanings = urnet::SidecarApprovalNoteList{SampleNote(urnet::SidecarApprovalNoteDoesShareProgram)};
  urnet::SidecarApprovalFieldList lines;
  for (int64_t i = 1; i <= 2; ++i) {
    lines.push_back(SampleLine(urnet::SidecarApprovalFieldFile,
                               {SampleValue("content", "", i == 1 ? "/plans/weekly.md" : "/plans/notes.md")}, i));
    lines.push_back(SampleLine(urnet::SidecarApprovalFieldVersion, {SampleValue("count", "", "", 1200 + i)}, i));
    lines.push_back(SampleLine(urnet::SidecarApprovalFieldFileText,
                               {SampleValue("content", "", "# Every week\n\n- Read the open requests\n- Answer them")},
                               i, i == 2));
  }
  files.detail->fields = std::move(lines);
  SetWorded(*files.detail);
  add("approval-files", files);

  // a push to a git host: what becomes of each branch, and the files that the host runs
  Snapshot push = Sample(5);
  push.detail = SampleDetail(0, "request", "git_push");
  push.detail->meanings = urnet::SidecarApprovalNoteList{SampleNote("does_push")};
  push.detail->warnings = urnet::SidecarApprovalNoteList{SampleNote("does_replace_commits"), SampleNote("does_host_runs")};
  push.detail->fields = urnet::SidecarApprovalFieldList{
      SampleLine("repository", {SampleValue("content", "", "git@git.example.com:sam/site.git")}),
      SampleLine("branch", {SampleValue("content", "", "main")}, 1),
      SampleLine("ref_change", {SampleValue("word", "ref_replaces", "replaces")}, 1),
      SampleLine("replaced_commits_at_least", {SampleValue("count", "", "", 200)}, 1),
      SampleLine("commit_now", {SampleValue("content", "", "3f9c2ab17d40")}, 1),
      SampleLine("commit_after", {SampleValue("content", "", "90be44d1c5a7")}, 1),
      SampleLine("new_commits", {SampleValue("count", "", "", 1)}, 1),
      SampleLine("commits", {SampleValue("content", "", "Read the prices from the new file")}, 1, true),
      // two letters of this name aren't Latin ones
      SampleLine("branch", {SampleValue("content", "", "f\u0456x-pr\u0456ces")}, 2),
      SampleLine("plain_letters", {SampleValue("content", "", "\"f\\u0456x-pr\\u0456ces\"")}, 2),
      SampleLine("ref_change", {SampleValue("word", "ref_new", "new")}, 2),
      SampleLine("new_commits", {SampleValue("count", "", "", 14)}, 2),
      SampleLine("commits", {SampleValue("content", "", "Build the page again"), SampleValue("content", "", "Prices by country")},
                 2, true),
      SampleLine("older_commits", {SampleValue("count", "", "", 12)}, 2),
      SampleLine("host_runs", {SampleValue("content", "", ".github/workflows/build.yml")}, 0, true),
      SampleLine("also_read", {SampleValue("content", "", "git@git.example.com:sam/notes.git")})};
  SetWorded(*push.detail);
  add("approval-push", push);

  // a repository that this device takes no approval for: the person's own list has it
  Snapshot use = Sample(5);
  use.detail = SampleDetail(0, "request", "git_repository_use");
  use.detail->meanings = urnet::SidecarApprovalNoteList{SampleNote("does_git_use")};
  use.detail->fields = urnet::SidecarApprovalFieldList{
      SampleLine("repository", {SampleValue("content", "", "git@git.example.com:sam/site.git")})};
  use.detail->offers_approve = use.detail->can_approve = false;
  use.detail->instead = SampleNote(urnet::SidecarApprovalNoteInsteadGitList);
  SetWorded(*use.detail);
  add("approval-repository", use);

  // an assistant from outside, whose code the person compares
  Snapshot assistant = Sample(5);
  assistant.detail = SampleDetail(0, "request", "assistant_use");
  assistant.detail->meanings = urnet::SidecarApprovalNoteList{SampleNote("does_assistant_read")};
  assistant.detail->fields = urnet::SidecarApprovalFieldList{
      SampleLine("assistant", {SampleValue("content", "", "Claude")}, 0, true),
      SampleLine("assistant_site", {SampleValue("content", "", "https://assistant.example/back")}, 0, true),
      SampleLine("assistant_code", {SampleValue("content", "", "K7QF-2M9D")}),
      SampleLine("assistant_reads",
                 {SampleValue("word", "assistant_files", ""), SampleValue("word", "assistant_sessions", "")}),
      SampleLine("assistant_changes", {SampleValue("word", "assistant_reads_only", "")})};
  SetWorded(*assistant.detail);
  add("approval-assistant", assistant);

  // a teammate asks for access to one of the person's repositories
  Snapshot access = Sample(5);
  access.detail = SampleDetail(0, "access_request", "");
  access.detail->access = urnet::SidecarApprovalAccess{};
  auto& asks = *access.detail->access;
  asks.person_name = "dana@northwind.example";
  asks.device_name = access.detail->device_name = "dana-laptop";
  asks.project_name = "website";
  asks.access_id = urnet::SidecarAccessReader;
  asks.reason = "I fix the build there.\nSee https://example.com/ first.";
  asks.asked_until_millis = 1'798'300'000'000;
  asks.hour_choices = urnet::Int64List{1, 24};
  add("approval-access", access);
  asks.hours = 1;
  asks.replaces = asks.replaces_more = asks.one_device = true;
  asks.replaces_access_id = urnet::SidecarAccessWriter;
  add("approval-access-replaces", access);

  // a teammate asks to use one of the person's sessions
  Snapshot session = Sample(5);
  session.detail = SampleDetail(0, urnet::SidecarApprovalKindAgentRequest, "");
  session.detail->agent = urnet::SidecarApprovalAgent{};
  auto& wants = *session.detail->agent;
  wants.person_name = "sam@northwind.example";
  wants.device_name = session.detail->device_name = "render-server";
  wants.agent_name = "release-notes";
  wants.level_id = urnet::SidecarAgentLevelLook;
  wants.until_millis = 1'798'300'000'000;
  wants.reason = "I wait for the notes.\nSee https://example.com/ first.";
  add("approval-session", session);
  wants.level_id = urnet::SidecarAgentLevelPrompt;
  wants.limit_text = "$10";
  wants.replaces = true;
  wants.replaces_until_millis = 1'798'200'000'000;
  add("approval-session-tasks", session);
  wants.agent_name.clear();
  add("approval-session-unknown", session);

  // an answer of one waits before it goes to who asked, with and without requests
  urnet::SidecarTeamAgentWaitingAnswer answer;
  answer.id = "a1";
  answer.agent_name = "release-notes";
  answer.person_name = "sam@northwind.example";
  Snapshot answers = Sample(5);
  answers.answers = urnet::SidecarTeamAgentWaitingAnswerList{answer};
  add("approvals-answer", answers);
  answers = Sample(0);
  answers.read = SampleRead("empty");
  answers.answers = urnet::SidecarTeamAgentWaitingAnswerList{answer};
  add("approvals-answer-alone", answers);

  // this computer has no key to answer with
  Snapshot elsewhere = push;
  elsewhere.detail->elsewhere_id = urnet::SidecarPresenceKeyNone;
  elsewhere.detail->can_deny = elsewhere.detail->offers_approve = elsewhere.detail->can_approve = false;
  add("approval-elsewhere", elsewhere);

  // what this computer's own agent asks: the code before the press, no unlock that came,
  // and one that the unlock can't approve
  Snapshot unlock = mail;
  unlock.detail->asks_unlock = true;
  unlock.detail->unlock_code = "4F7K9D";
  add("approval-unlock", unlock);
  unlock.outcome_id = urnet::SidecarApprovalsOutcomeUnlock;
  unlock.outcome_unlock_id = urnet::SidecarUnlockNotSetUp;
  add("approval-not-unlocked", unlock);
  // a message to support with files, one of which this computer can't show
  Snapshot message = mail;
  urnet::SidecarApprovalFiles sent;
  sent.files = urnet::SidecarApprovalFileCardList{
      {.index = 0, .name = "report.txt", .type = "text/plain", .byte_count = 1'800, .in_text = true},
      {.index = 1, .name = "the-whole-window-as-it-was-when-it-stopped.png", .type = "image/png", .byte_count = 412'000}};
  message.detail->files = std::move(sent);
  message.outcome_id = urnet::SidecarApprovalsOutcomeFiles;
  add("approval-message-files", message);
  Snapshot ways = unlock;
  ways.outcome_unlock_ways = urnet::StringList{urnet::SidecarUnlockWayDevice, urnet::SidecarUnlockWayKey,
                                               urnet::SidecarUnlockWayBrowser};
  add("approval-unlock-ways", ways);
  // what lasts, which the approval key approves after the unlock
  Snapshot key = Sample(5);
  key.detail = SampleDetail(0, "request", "share");
  key.detail->meanings = urnet::SidecarApprovalNoteList{SampleNote(urnet::SidecarApprovalNoteKeyLasting)};
  key.detail->asks_unlock = key.detail->asks_key = true;
  key.detail->unlock_code = "4F7K9D";
  key.detail->text = "Share a folder\nFolder: /plans\nWith: sam@example.com";
  add("approval-unlock-key", key);
  Snapshot lasting = Sample(5);
  lasting.detail = SampleDetail(0, "request", "share");
  lasting.detail->offers_approve = lasting.detail->can_approve = false;
  lasting.detail->reasons =
      urnet::SidecarApprovalNoteList{SampleNote(urnet::SidecarApprovalNoteUnlockLasting)};
  lasting.detail->instead = SampleNote(urnet::SidecarApprovalNoteInsteadDeviceKey);
  lasting.detail->text = "Share a folder\nFolder: /plans\nWith: sam@example.com";
  add("approval-unlock-lasting", lasting);

  add("settings-approval-recovery-mine", SampleRecovery(urnet::SidecarApprovalNoteDoesRecoverOwner, true));
  add("settings-approval-recovery-owner", SampleRecovery(urnet::SidecarApprovalNoteDoesRecoverOwner, false));
  add("settings-approval-recovery-cosign", SampleRecovery(urnet::SidecarApprovalNoteDoesRecoverCosign, false));
  add("settings-approval-recovery-signed", SampleRecovery(urnet::SidecarApprovalNoteDoesRecoverSigned, false));
  // the same code let this device in, so denying doesn't stop it
  add("settings-approval-recovery-same-code", SampleRecovery("does_recover_same_code", true));

  // a later core's ids, and what this device takes no approval of
  Snapshot refused = Sample(5);
  refused.detail = SampleDetail(3, "request", "something_new");
  refused.detail->offers_approve = refused.detail->can_approve = false;
  refused.detail->reasons = urnet::SidecarApprovalNoteList{
      SampleNote(urnet::SidecarApprovalNoteRequestNewer),
      SampleNote("of_a_later_core", "", {}, "A sentence of a later core, in English.")};
  Field later = SampleLine("of_a_later_core", {SampleValue("of_a_later_core", "", "", 3)});
  later.name = "retries";
  later.text = "3 times";
  refused.detail->fields = urnet::SidecarApprovalFieldList{later};
  refused.detail->text = "Something new\nretries: 3 times";
  add("approval-refused", refused);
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
    if (i == 1) {
      event.warnings = urnet::SidecarApprovalNoteList{
          SampleNote(urnet::SidecarApprovalNoteEventHidden, urnet::SidecarApprovalFieldTitle),
          SampleNote(urnet::SidecarApprovalNoteEventLink, "",
                     {SampleValue("content", "url", "https://example.com/a?b=c"),
                      SampleValue("content", "host", "example.com")})};
    }
    events.push_back(event);
  }
  calendar.detail->events = events;
  add("approval-calendar", calendar);

  Snapshot admission = Sample(5);
  admission.detail = SampleDetail(2, "admission", "");
  admission.detail->safety_number = "04271 55830 19962 70418\n88105 32764 90031 45527\n61390 07745 22816 53904";
  admission.detail->asks_compare = true;
  admission.detail->claimed_device_name = "sam-laptop";
  admission.detail->claimed_member_email = "sam@example.com";
  admission.detail->invited = true;
  admission.detail->invited_email = "sam@example.com";
  admission.detail->gives_role_id = urnet::SidecarTeamRoleMember;
  admission.detail->can_approve = false;
  admission.detail->device_id = "a81f27c0-88f1-4a4f-9c5e-4a1f0c6bb0e4";
  add("approval-admission", admission);

  Snapshot browser = Sample(5);
  browser.detail = SampleDetail(2, "admission", "");
  const std::vector<urnet::SidecarApprovalNoteValue> out{
      SampleValue(urnet::SidecarApprovalValueDevice, "device", "Firefox on Linux"),
      SampleValue(urnet::SidecarApprovalValueDay, "day", "4 September 2025", 1'757'000'000'000)};
  browser.detail->meanings =
      urnet::SidecarApprovalNoteList{SampleNote(urnet::SidecarApprovalNoteDoesAdmitBrowser),
                                     SampleNote(urnet::SidecarApprovalNoteSignsOutBrowser, "", out)};
  add("approval-signs-out", browser);
  browser.detail->meanings = urnet::SidecarApprovalNoteList{
      SampleNote(urnet::SidecarApprovalNoteDoesAdmitBrowser),
      SampleNote(urnet::SidecarApprovalNoteSignsOutBrowsers, "",
                 {SampleValue(urnet::SidecarApprovalValueCount, "count", "", 2),
                  SampleValue(urnet::SidecarApprovalValueCount, "days", "", 90)})};
  browser.detail->fields = urnet::SidecarApprovalFieldList{SampleLine(urnet::SidecarApprovalFieldSignsOut, out),
                                                           SampleLine(urnet::SidecarApprovalFieldSignsOut, out)};
  add("approval-signs-out-several", browser);

  Snapshot revoke = Sample(5);
  revoke.detail = SampleDetail(4, "recovery_unseen", "");
  revoke.detail->can_revoke = true;
  revoke.detail->offers_approve = false;
  revoke.outcome_id = "refused";
  add("approval-revoke", revoke);

  areas.AddPreview("settings-to-confirm-needs-you", {.section = Section::Account,
                                                     .detail = MakesSample<ApprovalsScreen>(Sample(2)),
                                                     .at = {{"pending_approvals", ""}},
                                                     .waiting = SampleSettingsToConfirm()});
}

}  // namespace

void AddApprovals(Areas& areas) {
  areas.AddScreen("pending_approvals", MakesScreen<ApprovalsScreen>());
  // the sdk's name for where the menu's and a notification's "Needs you" lands
  areas.AddScreen("needs_you", MakesScreen<ApprovalsScreen>());
  AddSamples(areas);
}

}  // namespace urnw::sidecar::settings
