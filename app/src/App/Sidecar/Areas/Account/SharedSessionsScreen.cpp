// The Team's shared sessions: what its people let others ask for, grouped by the harness and
// the device they are on, the sheet that asks a teammate for one, and a teammate's session
// while the person uses it. It is answered among that person's approvals, and what this
// person shares is set on the session's own page in the Bot. One request is for one session,
// whole, and never for its harness or its device. Nothing here opens by a link, and only a
// press asks, gives a task, stops or gives up.
//
// Names, reasons and answers are other people's words and their agents': text, and nothing
// else.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/SharedSessionWords.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamRepositoryWords.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Core/SharedSessionWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamAgentsViewController;
using Snapshot = urnet::SidecarTeamAgentsSnapshot;
using Session = urnet::SidecarTeamAgent;
using Asking = urnet::SidecarTeamAgentAsk;
using Use = urnet::SidecarTeamAgentUse;
using kit::hstring;
using pages::Loc;

// Where the person stands with it.
hstring StateWords(const Session& session) {
  if (session.state_id == urnet::SidecarTeamAgentWaiting) {
    // while a request for more waits, what they have stands
    return bot::RowLines({Say("repo_access_waiting", InSentence(DateTimeText(session.answer_until_millis))),
                          session.can_open
                              ? SessionAccessText(session.level_id, session.until_millis, session.limit_text)
                              : hstring{}});
  }
  if (session.state_id == urnet::SidecarTeamAgentAllowed) {
    return SessionAccessText(session.level_id, session.until_millis, session.limit_text);
  }
  const char* key = TeamRepositoryStateKey(session.state_id, session.closed);
  return key ? Loc(key) : hstring{};
}

kit::Dot WorkDot(const std::string& work) {
  if (work == urnet::SidecarAgentWorkWorks) return kit::Dot::Working;
  return work == urnet::SidecarAgentWorkAway ? kit::Dot::Offline : kit::Dot::Idle;
}

bool HasText(const std::string& text) { return text.find_first_not_of(" \t\r\n") != std::string::npos; }

class SharedSessionsScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit SharedSessionsScreen(const ScreenContext& context) : ControllerScreen(context, Loc("agent_access_title")) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamAgentsViewController(api); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (snapshot && Leaves(*snapshot)) return;
    DrawList(snapshot);
    ShowAsk(snapshot && snapshot->ask ? &*snapshot->ask : nullptr);
    use_ = snapshot ? snapshot->use : std::nullopt;
    notice_ = snapshot ? snapshot->notice : std::nullopt;
    TakeUse();
    ShowUse();
    ShowGiveUp(snapshot && snapshot->end && snapshot->end->is_own_access ? &*snapshot->end : nullptr);
  }

 private:
  void DrawList(const Snapshot* snapshot) {
    std::vector<kit::Item> items;
    // on the open session, where there is one
    if (snapshot && !snapshot->use) AddNotice(items, snapshot->notice);
    items.push_back(NoteItem("line", Loc("agent_access_line")));
    if (snapshot && snapshot->rules_id == urnet::SidecarTeamAgentRulesClosed) {
      items.push_back(MessageItem(
          "rules", Loc(snapshot->can_change_rules ? "agent_access_rules_closed_admin" : "agent_access_rules_closed")));
    }
    if (snapshot && ((0 < snapshot->agent_count && snapshot->size_id != urnet::SidecarSizeSmall) ||
                     !snapshot->query.empty())) {
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("bot_sessions_search_action"),
                                           .query = winrt::to_hstring(snapshot->query),
                                           .changed = [this](std::string query) {
                                             Act([query = std::move(query)](const Controller& c) { c.setQuery(query); });
                                           }}});
    }
    items.push_back(ReadItem(
        snapshot,
        {.empty = std::wstring(bot::Paragraphs({Loc("agent_access_empty"), Loc("agent_access_empty_line")})),
         .failed = std::wstring(Loc("something_went_wrong"))}));
    if (snapshot) {
      if (!snapshot->query.empty() && snapshot->match_count == 0 && 0 < snapshot->agent_count) {
        items.push_back(NoteItem("no-match", Say("search_none_found", InSentence(snapshot->query))));
      }
      AddSessions(items, ValuesOf(snapshot->agents));
      if (snapshot->more_agents) {
        items.push_back({.key = "more",
                         .part = kit::Actions{{{.label = Loc("bot_run_show_more"),
                                                .run = [this] { Act([](const Controller& c) { c.loadMore(); }); },
                                                .plain = true}}}});
      }
    }
    Show(std::move(items));
  }

  // Not for this person, or not on this network any more: the page goes, and with it what
  // it had.
  bool Leaves(const Snapshot& snapshot) {
    if (!snapshot.read || (snapshot.read->state != urnet::SidecarReadUnavailable &&
                           snapshot.read->state != urnet::SidecarReadNotAllowed)) {
      return false;
    }
    if (!canGoBack()) return false;
    ask_.Close();
    end_.Close();
    if (!std::exchange(left_, true)) context().back();
    return true;
  }

  void AddNotice(std::vector<kit::Item>& items, const std::optional<urnet::SidecarTeamAgentNotice>& notice) {
    AddSharedSessionNotice(items, notice, [this] { Act([](const Controller& c) { c.dismissNotice(); }); });
  }

  // In the order they come: those of one harness stand together under its name and its
  // device's, with whose they are.
  void AddSessions(std::vector<kit::Item>& items, const std::vector<Session>& sessions) {
    for (size_t at = 0; at < sessions.size();) {
      const Session& first = sessions[at];
      const std::string key = "group-" + first.group_key;
      const hstring place = SessionPlaceText(first.harness_name, first.device_name);
      const hstring person = NameText(first.person_name);
      if (!place.empty()) items.push_back({.key = key + "-title", .part = kit::SectionTitle{place}});
      if (!person.empty()) items.push_back(NoteItem(key + "-person", person));
      kit::Group group;
      for (; at < sessions.size() && sessions[at].group_key == first.group_key; ++at) {
        group.rows.push_back(RowOf(sessions[at]));
      }
      items.push_back({.key = key, .part = std::move(group)});
    }
  }

  kit::Row RowOf(const Session& session) {
    kit::Row row{.key = "session-" + session.key,
                 .title = StartOf(session.name),
                 .supporting = StateWords(session)};
    const char* work = SessionWorkKey(session.work_id);
    // what stands can be used, also while a request for more waits
    if (session.can_open) {
      row.press = [this, key = session.key] { Act([key](const Controller& c) { c.openUse(key); }); };
    }
    if (session.can_take_back || session.is_taking_back) {
      row.end = kit::End::Act({.label = Loc("approvals_lasting_take_back"),
                               .run = [this, key = session.key] { Act([key](const Controller& c) { c.takeBack(key); }); },
                               .enabled = session.can_take_back,
                               .busy = session.is_taking_back});
    } else if (session.can_open) {
      row.end = work ? kit::End::Go(WorkDot(session.work_id), Loc(work)) : kit::End::Go();
    } else if (session.state_id == urnet::SidecarTeamAgentOwn) {
      row.end = kit::End::Go();
      row.press = [this, name = session.name] { context().follow(Section::Bot, {{"T8", name}}); };
    } else if (session.can_ask) {
      row.end = kit::End::Act({.label = Loc("agent_access_ask"), .run = [this, key = session.key] { StartAsk(key); }});
    } else if (work) {
      row.end = kit::End::Status(WorkDot(session.work_id), Loc(work));
    }
    return row;
  }

  void StartAsk(const std::string& key) {
    Act([key](const Controller& c) { c.startAsk(key); });
  }

  // ---- the sheet that asks ----

  void ShowAsk(const Asking* ask) {
    if (!ask || !ask->agent) {
      ask_.Close();
      return;
    }
    const Session& session = *ask->agent;
    const int64_t id = ask->id;
    const bool sending = ask->state_id == urnet::SidecarTeamStepSending;
    SheetParts parts{.title = session.person_name.empty()
                                  ? Loc("agent_access_ask_title_unnamed")
                                  : Say("agent_access_ask_title", InSentence(session.person_name))};
    parts.items.push_back(WordsItem("name", StartOf(session.name)));
    if (!session.person_name.empty()) {
      parts.items.push_back(NoteItem("where", Say("agent_access_answered_by", InSentence(session.person_name))));
    }
    parts.items.push_back({.key = "level-title", .part = kit::SectionTitle{Loc("approval_field_access")}});
    AddLevels(parts.items, *ask, sending);
    parts.items.push_back({.key = "hours-title", .part = kit::SectionTitle{Loc("repo_access_how_long")}});
    AddChoices(parts.items, "hours", ValuesOf(ask->hour_choices), ask->hours, sending, AccessHoursText,
               [this, id](int64_t hours) { Act([id, hours](const Controller& c) { c.setAskHours(id, hours); }); });
    if (!ValuesOf(ask->limit_choices).empty()) {
      parts.items.push_back({.key = "limit-title", .part = kit::SectionTitle{Loc("agent_access_limit")}});
      AddChoices(parts.items, "limit", ValuesOf(ask->limit_choices), ask->limit_usd, sending,
                 [](int64_t usd) { return kit::MoneyText(usd * 1'000'000'000, kit::MoneyForm::Exact); },
                 [this, id](int64_t usd) { Act([id, usd](const Controller& c) { c.setAskLimit(id, usd); }); });
      parts.items.push_back(NoteItem("limit-note", Loc("agent_access_limit_note")));
    }
    parts.items.push_back(
        {.key = "reason",
         .part = kit::Field{.label = Loc("repo_access_reason"),
                            .text = winrt::to_hstring(ask->reason),
                            .fill = id,
                            .lines = 3,
                            .enabled = !sending,
                            .line = ask->reason_too_long ? Loc("repo_access_reason_long") : hstring{},
                            .tone = ask->reason_too_long ? kit::Tone::Danger : kit::Tone::Neutral,
                            .edited = [this, id](std::string reason) {
                              Act([id, reason = std::move(reason)](const Controller& c) { c.setAskReason(id, reason); });
                            }}});
    // over the button, in view: what a yes takes from this person, and what it can't do for them
    if (ask->replaces) {
      AddSaid(parts.foot, "replaces",
              Say("agent_access_replaces_yours", InSentence(DateTimeText(ask->replaces_until_millis))),
              kit::Tone::Caution);
    }
    if (ask->level_id == urnet::SidecarAgentLevelPrompt) parts.foot.push_back(CantItem(session));
    AddCopied(parts.foot, session);
    if (ask->state_id == urnet::SidecarTeamStepFailed) {
      AddSaid(parts.foot, "failed", SharedSessionError(ask->error_id, {}), kit::Tone::Danger);
    }
    parts.action = {.label = Loc("send"),
                    .run = [this, id] { Act([id](const Controller& c) { c.sendAsk(id); }); },
                    .enabled = ask->can_send && !sending,
                    .busy = sending};
    parts.canLeave = !sending;
    ask_.Show(root(), context(), std::move(parts), [this] { Act([](const Controller& c) { c.closeAsk(); }); });
  }

  // What the session never does for this person: part of the promise, so always whole.
  static kit::Item CantItem(const Session& session) {
    return NoteItem("cant", Say("agent_access_cant", TeammateIn(session.person_name, session.device_name)));
  }

  // Another maker's harness: this person's tasks are worked on in a copy.
  static void AddCopied(std::vector<kit::Item>& items, const Session& session) {
    if (!session.is_copied) return;
    items.push_back(NoteItem("in-a-copy", Say("agent_access_copy_theirs", TeammateIn(session.person_name, session.device_name),
                                           HarnessIn(session.harness_name))));
  }

  void AddLevels(std::vector<kit::Item>& items, const Asking& ask, bool sending) {
    kit::Group group;
    for (const std::string& level : ValuesOf(ask.level_ids)) {
      const hstring words = SessionLevelText(level);
      // one that this app has no words for isn't offered
      if (words.empty()) continue;
      group.rows.push_back({.key = "level-" + level,
                            .title = words,
                            .whole = true,
                            .end = kit::End::Choice(level == ask.level_id),
                            .enabled = !sending,
                            .press = [this, id = ask.id, level] {
                              Act([id, level](const Controller& c) { c.setAskLevel(id, level); });
                            }});
    }
    if (!group.rows.empty()) items.push_back({.key = "level", .part = std::move(group)});
  }

  static void AddChoices(std::vector<kit::Item>& items, const std::string& key, const std::vector<int64_t>& choices,
                         int64_t chosen, bool sending, const std::function<hstring(int64_t)>& words,
                         const std::function<void(int64_t)>& choose) {
    kit::Group group;
    for (const int64_t choice : choices) {
      group.rows.push_back({.key = key + "-" + std::to_string(choice),
                            .title = words(choice),
                            .whole = true,
                            .end = kit::End::Choice(choice == chosen),
                            .enabled = !sending,
                            .press = [choose, choice] { choose(choice); }});
    }
    if (!group.rows.empty()) items.push_back({.key = key, .part = std::move(group)});
  }

  // ---- a teammate's session ----

  // Another opening starts anew, and only a task that was taken is gone from the field.
  void TakeUse() {
    const int64_t id = use_ ? use_->id : 0;
    const int64_t taken = use_ ? use_->sent_count : 0;
    if (id != useId_ || taken_ < taken) {
      task_.clear();
      ++taskFill_;
    }
    useId_ = id;
    taken_ = taken;
  }

  void ShowUse() {
    if (!use_ || !use_->agent) {
      CloseInner();
      return;
    }
    const Use& use = *use_;
    const Session& session = *use.agent;
    OpenInner("session-" + session.key, NameText(session.name),
              [this] { Act([](const Controller& c) { c.closeUse(); }); });
    std::vector<kit::Item> items;
    AddNotice(items, notice_);
    const hstring whose =
        FactsLine({SessionPlaceText(session.harness_name, session.device_name), NameText(session.person_name)});
    if (!whose.empty()) items.push_back(NoteItem("whose", whose));
    AddCopied(items, session);
    // which one it is stands, and the rest when its device answered
    if (use.state_id == urnet::SidecarAgentUseLoading) {
      items.push_back({.key = "reading", .part = kit::Read{.skeletonRowCount = 1}});
      ShowInner(std::move(items));
      return;
    }
    items.push_back({.key = "state", .part = kit::Group{{UseRow(use, session)}}});
    AddAnswer(items, use, session);
    if (const char* held = SessionHeldKey(use.held_id)) AddSaid(items, "held", Loc(held), kit::Tone::Caution);
    if (session.level_id == urnet::SidecarAgentLevelPrompt) AddTask(items, use, session);
    AddWays(items, use, session);
    ShowInner(std::move(items));
  }

  // What it does now, with what the person may do there. What is left of the limit is its
  // person's to see.
  kit::Row UseRow(const Use& use, const Session& session) {
    const bool ended = use.state_id == urnet::SidecarAgentUseEnded;
    const char* state = SessionUseKey(use.state_id);
    kit::Row row{.key = "state-row",
                 .title = state ? Loc(state) : Loc("sidecar_state_unavailable"),
                 .whole = true,
                 .supporting = ended ? hstring{}
                                     : SessionAccessText(session.level_id, session.until_millis, session.limit_text)};
    if (use.can_stop || use.is_stopping) {
      row.end = kit::End::Act({.label = Loc("bot_run_stop"),
                               .run = [this, id = use.id] { Act([id](const Controller& c) { c.stopTask(id); }); },
                               .enabled = use.can_stop,
                               .busy = use.is_stopping});
    }
    return row;
  }

  // In every state: to ask for more, for a new limit after the last one was spent, or again
  // after the access ended. The sheet says what a yes would replace.
  void AddWays(std::vector<kit::Item>& items, const Use& use, const Session& session) {
    kit::Actions ways;
    if (session.can_ask) {
      ways.actions.push_back({.label = Loc("agent_access_ask"), .run = [this, key = session.key] { StartAsk(key); }});
    }
    if (use.state_id != urnet::SidecarAgentUseEnded) {
      ways.actions.push_back({.label = Loc("agent_access_give_up"),
                              .run = [this, key = session.key] { Act([key](const Controller& c) { c.askGiveUp(key); }); },
                              .danger = true});
    }
    if (!ways.actions.empty()) items.push_back({.key = "ways", .part = std::move(ways)});
  }

  // The newest task's, and no earlier one: there is no list of them.
  void AddAnswer(std::vector<kit::Item>& items, const Use& use, const Session& session) {
    if (!use.answer) return;
    if (use.answer->state_id != urnet::SidecarAgentAnswerSent) {
      const char* words = SessionAnswerKey(use.answer->state_id);
      if (words) items.push_back(WordsItem("answer-state", Say(words, TeammateIn(session.person_name, session.device_name))));
      return;
    }
    // another person's agent wrote it: letters alone, whole
    const hstring text = winrt::to_hstring(use.answer->text);
    items.push_back({.key = "answer-title", .part = kit::SectionTitle{Loc("agent_access_answer")}});
    items.push_back({.key = "answer", .part = kit::Words{text, kit::WordsUse::Code}});
    items.push_back({.key = "answer-copy",
                     .part = kit::Actions{{{.label = Loc("copy"), .run = [this, text] { Copy(text); }, .plain = true}}}});
  }

  void AddTask(std::vector<kit::Item>& items, const Use& use, const Session& session) {
    if (use.state_id == urnet::SidecarAgentUseWorks || use.state_id == urnet::SidecarAgentUseWaits) {
      items.push_back({.key = "task",
                       .part = kit::Field{.label = Say("bot_agent_message", InSentence(session.name)),
                                          .fill = taskFill_,
                                          .lines = 3,
                                          .enabled = use.can_send && !use.is_sending,
                                          .edited = [this](std::string text) {
                                            task_ = std::move(text);
                                            ShowUse();
                                          }}});
      // once: where no answer comes to it, it may have arrived all the same
      items.push_back({.key = "send",
                       .part = kit::Actions{.actions = {{.label = Loc("send"),
                                                         .run =
                                                             [this, id = use.id] {
                                                               Act([id, text = task_](const Controller& c) {
                                                                 c.sendTask(id, text);
                                                               });
                                                             },
                                                         .enabled = use.can_send && !use.is_sending && HasText(task_),
                                                         .busy = use.is_sending}},
                                            .primary = true}});
    }
    items.push_back(CantItem(session));
  }

  // ---- giving it up ----

  void ShowGiveUp(const urnet::SidecarTeamAgentEnd* end) {
    if (!end) {
      end_.Close();
      return;
    }
    SheetParts parts{.title = Loc("agent_access_give_up_title")};
    parts.items.push_back(WordsItem("line", Loc("agent_access_give_up_line")));
    parts.action = {.label = Loc("agent_access_give_up"),
                    .run = [this, id = end->id] { Act([id](const Controller& c) { c.confirmEnd(id); }); },
                    .danger = true};
    end_.Show(root(), context(), std::move(parts), [this] { Act([](const Controller& c) { c.cancelEnd(); }); });
  }

  bool left_ = false;
  // the open session, how many of its tasks were taken, and the next one as it is typed
  std::optional<Use> use_;
  std::optional<urnet::SidecarTeamAgentNotice> notice_;
  int64_t useId_ = 0;
  int64_t taken_ = 0;
  std::string task_;
  int64_t taskFill_ = 0;
  // last, so they close while what they draw still stands
  SheetSlot ask_;
  SheetSlot end_;
};

// ---- to look at with no account ------------------------------------------------

constexpr int64_t kSampleUntil = 1'798'300'000'000;

Session SampleSession(const std::string& name, const char* state, const std::string& group) {
  Session session;
  session.key = "019b5a11-" + name;
  session.agent_id = session.key;
  session.name = name;
  session.group_key = group;
  session.harness_name = "URnetwork";
  session.device_name = group;
  session.member_id = "sam";
  session.person_name = "sam@northwind.example";
  session.state_id = state;
  return session;
}

// One of each state on two devices, and the person's own last.
Snapshot SampleSessions(size_t count) {
  Snapshot snapshot;
  snapshot.read = SampleRead(count == 0 ? "empty" : "content");
  urnet::SidecarTeamAgentList all;
  for (const char* state : {urnet::SidecarTeamAgentNone, urnet::SidecarTeamAgentWaiting, urnet::SidecarTeamAgentApproved,
                            urnet::SidecarTeamAgentAllowed}) {
    all.push_back(SampleSession(std::string("build-") + state, state, "office-desktop"));
  }
  for (const char* state :
       {urnet::SidecarTeamAgentAllowed, urnet::SidecarTeamAgentDenied, urnet::SidecarTeamAgentExpired,
        urnet::SidecarTeamAgentEnded, urnet::SidecarTeamAgentNone}) {
    all.push_back(SampleSession(std::string("site-") + state, state, "render-server"));
  }
  for (const size_t asks : {0, 3, 4, 5, 6, 7}) all[asks].can_ask = true;
  all[1].can_take_back = true;
  all[1].answer_until_millis = all[3].until_millis = all[4].until_millis = kSampleUntil;
  all[3].level_id = urnet::SidecarAgentLevelPrompt;
  all[3].limit_text = "$10";
  all[3].work_id = urnet::SidecarAgentWorkWorks;
  all[4].level_id = urnet::SidecarAgentLevelLook;
  all[4].work_id = urnet::SidecarAgentWorkAway;
  all[3].can_open = all[4].can_open = true;
  // one who may look asked for more
  Session more = SampleSession("site-more", urnet::SidecarTeamAgentWaiting, "render-server");
  more.can_open = more.can_take_back = true;
  more.level_id = urnet::SidecarAgentLevelLook;
  more.work_id = urnet::SidecarAgentWorkWaits;
  more.answer_until_millis = more.until_millis = kSampleUntil;
  // it takes no requests, and nobody has a name for whose it is
  all[8].closed = true;
  all.push_back(std::move(more));
  Session own = SampleSession("release-notes", urnet::SidecarTeamAgentOwn, "this-laptop");
  own.person_name = "dana@northwind.example";
  all.push_back(std::move(own));
  if (count < all.size()) all.resize(count);
  snapshot.agent_count = snapshot.match_count = static_cast<int64_t>(all.size());
  snapshot.size_id = urnet::SidecarSizeSmall;
  snapshot.agents = std::move(all);
  return snapshot;
}

Asking SampleAsk(const Session& session, const char* level) {
  Asking ask;
  ask.id = 1;
  ask.agent = session;
  ask.state_id = urnet::SidecarTeamStepEdit;
  ask.level_ids = urnet::StringList{urnet::SidecarAgentLevelLook, urnet::SidecarAgentLevelPrompt};
  ask.level_id = level;
  ask.hour_choices = urnet::Int64List{1, 24, 168, 720};
  ask.hours = 24;
  if (ask.level_id == urnet::SidecarAgentLevelPrompt) ask.limit_choices = urnet::Int64List{5, 10, 25, 50, 100};
  ask.limit_usd = 10;
  ask.can_send = true;
  return ask;
}

Use SampleUse(const Session& session, const char* state) {
  Use use;
  use.id = 1;
  use.agent = session;
  use.state_id = state;
  const bool prompts = session.level_id == urnet::SidecarAgentLevelPrompt;
  use.can_send = prompts && (use.state_id == urnet::SidecarAgentUseWorks || use.state_id == urnet::SidecarAgentUseWaits);
  use.can_stop = prompts && use.state_id == urnet::SidecarAgentUseWorks;
  return use;
}

urnet::SidecarTeamAgentAnswer SampleAnswer(const char* state, const char* text = "") {
  urnet::SidecarTeamAgentAnswer answer;
  answer.state_id = state;
  answer.text = text;
  return answer;
}

}  // namespace

void AddSharedSessions(Areas& areas) {
  areas.AddScreen(kSharedSessions, MakesScreen<SharedSessionsScreen>());
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<SharedSessionsScreen>(std::move(sample)),
                            .at = {{kTeam, ""}, {kSharedSessions, ""}}});
  };
  add("shared-sessions-none", SampleSessions(0));
  add("shared-sessions-one", SampleSessions(1));
  const Snapshot all = SampleSessions(11);
  add("shared-sessions", all);
  Snapshot offline = all;
  offline.read = SampleRead("content", "offline", true);
  add("shared-sessions-offline", offline);
  Snapshot closed = SampleSessions(0);
  closed.rules_id = urnet::SidecarTeamAgentRulesClosed;
  add("shared-sessions-rules", closed);
  closed.can_change_rules = true;
  add("shared-sessions-rules-admin", closed);

  Snapshot ask = all;
  ask.ask = SampleAsk(all.agents->front(), urnet::SidecarAgentLevelLook);
  add("shared-session-ask", ask);
  ask.ask = SampleAsk(all.agents->front(), urnet::SidecarAgentLevelPrompt);
  ask.ask->replaces = true;
  ask.ask->replaces_until_millis = kSampleUntil;
  add("shared-session-ask-tasks", ask);
  ask.ask->replaces = false;
  ask.ask->state_id = urnet::SidecarTeamStepFailed;
  ask.ask->error_id = urnet::SidecarTeamProjectErrorUnsure;
  add("shared-session-ask-unsure", ask);

  const Session& tasks = all.agents->at(3);
  const auto use = [&](const char* name, const char* state, const char* held,
                       std::optional<urnet::SidecarTeamAgentAnswer> answer) {
    Snapshot open = all;
    open.use = SampleUse(tasks, state);
    open.use->held_id = held;
    open.use->answer = std::move(answer);
    open.use->agent->can_ask = true;
    add(name, open);
  };
  use("shared-session-works", urnet::SidecarAgentUseWorks, "", SampleAnswer(urnet::SidecarAgentAnswerWorking));
  use("shared-session-waits", urnet::SidecarAgentUseWaits, "", std::nullopt);
  use("shared-session-answer-waits", urnet::SidecarAgentUseWaits, "", SampleAnswer(urnet::SidecarAgentAnswerWaiting));
  use("shared-session-answer", urnet::SidecarAgentUseWaits, "",
      SampleAnswer(urnet::SidecarAgentAnswerSent,
                   "The picture on the first page is made twice, once for each size.\n\nI changed build/pictures.go so "
                   "that the small one is cut from the large one. The whole build takes 40 seconds less.\n\n"
                   "See https://example.com/ for what the sizes mean."));
  use("shared-session-answer-kept", urnet::SidecarAgentUseWaits, "", SampleAnswer(urnet::SidecarAgentAnswerNotSent));
  use("shared-session-limit", urnet::SidecarAgentUseWaits, urnet::SidecarAgentHeldLimit,
      SampleAnswer(urnet::SidecarAgentAnswerNone));
  use("shared-session-away", urnet::SidecarAgentUseAway, "", std::nullopt);
  use("shared-session-ended", urnet::SidecarAgentUseEnded, urnet::SidecarAgentHeldEnded, std::nullopt);
  Snapshot looks = all;
  looks.use = SampleUse(all.agents->at(4), urnet::SidecarAgentUseWorks);
  looks.use->agent->can_ask = true;
  add("shared-session-look", looks);
  looks.end = urnet::SidecarTeamAgentEnd{};
  looks.end->id = 1;
  looks.end->is_own_access = true;
  add("shared-session-give-up", looks);
}

}  // namespace urnw::sidecar::account
