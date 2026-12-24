// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/SessionsScreen.h"

#include <chrono>
#include <optional>
#include <utility>

#include <winrt/Microsoft.UI.Dispatching.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Composer.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/SwitchSheet.h"
#include "Sidecar/Areas/Bot/ThreadList.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace dispatching = winrt::Microsoft::UI::Dispatching;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;

namespace {

using Controller = urnet::SidecarSessionsViewController;
using Snapshot = urnet::SidecarSessionsSnapshot;
using Session = urnet::SidecarSessionRow;

// today and the six days before it
constexpr int kPastWeekDays = 6;

// The days of the headings, by the person's clock.
void SetDays(const Controller& controller) {
  controller.setDays(DayStartMillis(0), DayStartMillis(1), DayStartMillis(kPastWeekDays));
}

// A session, and under it the files a search found named in it.
class SessionRow final : public kit::WindowRow {
 public:
  explicit SessionRow(std::function<std::vector<kit::Row>(size_t index)> rowsAt)
      : rowsAt_(std::move(rowsAt)), card_(rows_) {}
  kit::FrameworkElement root() const override { return card_.root(); }
  void Show(const kit::RowPlace& at) override {
    card_.Show(at);
    const std::vector<kit::Row> rows = rowsAt_(at.index);
    while (rows.size() < views_.size()) {
      views_.pop_back();
      rows_.Children().RemoveAtEnd();
    }
    while (views_.size() < rows.size()) {
      views_.push_back(kit::MakeRowView());
      rows_.Children().Append(kit::RootOf(views_.back()));
    }
    for (size_t i = 0; i < rows.size(); ++i) {
      kit::ShowRow(views_[i], rows[i], PlaceOf(at.onCard, i, rows.size()), static_cast<int>(at.index),
                   static_cast<int>(at.count));
    }
  }
  bool Focus() override { return card_.Focus(); }
  hstring Name() const override { return kit::NameOf(views_.front()); }

 private:
  // Where one of a session's rows stands on the card of all of them.
  static kit::Place PlaceOf(kit::Place onCard, size_t at, size_t count) {
    const bool first = at == 0 && (onCard == kit::Place::Only || onCard == kit::Place::First);
    const bool last = at + 1 == count && (onCard == kit::Place::Only || onCard == kit::Place::Last);
    if (first) return last ? kit::Place::Only : kit::Place::First;
    return last ? kit::Place::Last : kit::Place::Middle;
  }

  const std::function<std::vector<kit::Row>(size_t index)> rowsAt_;
  controls::StackPanel rows_;
  std::vector<std::shared_ptr<kit::RowView>> views_;
  kit::CardRow card_;
};

// A session that another device runs, watched from here and prompted: a run's
// conversation, under a bar that names it and leaves it. The session goes on there.
class JoinedSession {
 public:
  JoinedSession(const kit::FrameworkElement& page, AsksSessions ask)
      : ask_(std::move(ask)),
        thread_(Loc("bot_sessions_title"),
                {.loadOlder = [this] { ask_([](const Controller& c) { c.loadOlderJoined(); }); },
                 .loadNewer = [this] { ask_([](const Controller& c) { c.loadNewerJoined(); }); },
                 .atNewest =
                     [this](bool at) {
                       if (!at) Know();
                       ask_([at](const Controller& c) { c.setAtNewestJoined(at); });
                     },
                 .goToNewest = [this] { ask_([](const Controller& c) { c.setAtNewestJoined(true); }); }},
                {}),
        composer_(L"joined-message", {.edited = [this](std::string) { ShowComposer(); }, .send = [this] { Send(); }}),
        talk_(page, thread_.root(), composer_.root(), {}) {
    holder_ = kit::MakeText(L"KitDetailTextStyle");
    talk_.AddOver(holder_);
    plan_ = kit::MakeText(L"KitDetailTextStyle");
    talk_.AddOver(plan_);
  }

  kit::FrameworkElement root() const { return talk_.root(); }

  void Show(const Snapshot& snapshot) {
    const urnet::SidecarSessionJoin& join = *snapshot.join;
    if (join_.key != join.key) {
      // what was typed was for another one
      composer_.SetText({});
      sentText_.clear();
      sentCount_ = join.sent_count;
      known_ = false;
      thread_.Clear();
    }
    join_ = join;
    const bool sent = std::exchange(sentCount_, join.sent_count) < join.sent_count;
    // what was typed since stays
    if (sent && composer_.Text() == sentText_) composer_.SetText({});
    SetWords(holder_, Say("bot_sessions_join_holder", InSentence(DeviceName(join.device_name))));

    std::optional<urnet::SidecarThreadRowList> rows;
    if (snapshot.join_rows) {
      rows.emplace();
      for (const auto& said : *snapshot.join_rows) {
        ThreadRow row;
        row.key = said.key;
        row.version = said.version;
        row.kind = said.person ? urnet::SidecarThreadUser : urnet::SidecarThreadAnswer;
        row.person = said.person;
        rows->push_back(std::move(row));
      }
    }
    thread_.Show(snapshot.join_list, rows, snapshot.join_texts);

    const bool live = join.state == urnet::SidecarSessionJoinLive;
    // the plan stays where the session is, whether there is one or not
    SetWords(plan_, !live                      ? hstring{}
                    : join.device_name.empty() ? Loc("bot_work_on_other_device")
                                               : Say("bot_work_on_device", InSentence(join.device_name)));
    std::vector<kit::Item> head;
    if (join.state == urnet::SidecarSessionJoinEnded) {
      const hstring denied = DeniedWords(join.error_id);
      head.push_back(MessageItem("ended", denied.empty() ? Loc("bot_agents_live_unavailable") : denied));
    } else if (!live) {
      head.push_back({.key = "reading", .part = kit::Read{.view = {.body = ReadBody::Loading}}});
    }
    thread_.ShowHead(std::move(head));
    talk_.ShowComposer(live);
    ShowScope();
    ShowComposer();
  }

 private:
  // What can be done here, over the field, until the person did it once: they sent a
  // prompt, or read back.
  void ShowScope() {
    std::vector<kit::Item> foot;
    if (join_.state == urnet::SidecarSessionJoinLive && join_.sent_count <= 0 && !known_) {
      foot.push_back({.key = "scope", .part = kit::Note{Loc("bot_sessions_join_scope")}});
    }
    if (join_.files_elsewhere) {
      const std::string& device = join_.device_name;
      foot.push_back({.key = "files",
                      .part = kit::Note{device.empty() ? Loc("bot_session_files_elsewhere_unnamed")
                                                       : Say("bot_session_files_elsewhere", InSentence(device))}});
    }
    talk_.ShowFoot(std::move(foot));
  }
  void Know() {
    if (std::exchange(known_, true)) return;
    ShowScope();
  }
  bool CanSend() const {
    return !join_.sending && composer_.Text().find_first_not_of(" \t\r\n") != std::string::npos;
  }
  void ShowComposer() {
    composer_.Show({.name = Say("bot_run_reply_to", InSentence(SessionName(join_.label, join_.key))),
                    .canSend = CanSend(),
                    .sending = join_.sending});
  }
  void Send() {
    if (!CanSend()) return;
    sentText_ = composer_.Text();
    ask_([text = sentText_](const Controller& c) { c.sendToJoined(text); });
  }

  const AsksSessions ask_;
  urnet::SidecarSessionJoin join_;
  int64_t sentCount_ = 0;
  // the prompt that went last, as it was typed
  std::string sentText_;
  // what can be done here was read, for the session that is open
  bool known_ = false;
  controls::TextBlock holder_{nullptr};
  // in the place a run's plan has
  controls::TextBlock plan_{nullptr};
  ThreadList thread_;
  Composer composer_;
  Conversation talk_;
};

class SessionsScreen final : public ListScreen<Controller, Snapshot, Session> {
 public:
  explicit SessionsScreen(const ScreenContext& context, std::shared_ptr<RunLink> link = std::make_shared<RunLink>())
      : ListScreen(context, Loc("bot_sessions_title"), Loc("bot_sessions_list_failed"),
                   {.makeRow =
                        [this] {
                          return std::make_shared<SessionRow>([this](size_t index) { return RowsOf(list().At(index)); });
                        },
                    .group = [](const Session& session) { return session.period; },
                    .title = [this](const Session& session) { return PeriodTitle(session.period); }},
                   {.atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewest(at); }); }}),
        link_(std::move(link)),
        ask_([this](std::function<void(const Controller&)> act) { Act(std::move(act)); }),
        newSession_(page()),
        switch_(root(), context, link_->models(), ask_) {
    LoadLook();
    minute_ = dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
    minute_.Interval(std::chrono::minutes(1));
    ticked_ = minute_.Tick(winrt::auto_revoke, [this](const auto&, const auto&) {
      Act(SetDays);
      list().Redraw();
    });
    minute_.Start();
  }
  ~SessionsScreen() override { minute_.Stop(); }

  void OpenController() {
    // what /open looks for
    query_->Set(route().argument);
    current_ = link_->agentId();
    Open(
        [query = query_, current = current_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          Controller controller = sidecar.openSessionsViewController(api);
          if (controller) {
            controller.setCurrentAgent(current);
            if (const std::string words = query->Get(); !words.empty()) controller.setQuery(words);
          }
          return controller;
        },
        SetDays);
  }

  bool FocusRow(const Route& closed) override {
    return switch_.Return() || ListScreen::FocusRow(closed);
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (!snapshot) {
      shown_.reset();
      joined_.reset();
      CloseInner();
      ShowList(nullptr, {ReadItem(nullptr, Words({}))});
      newSession_.Show({});
      switch_.Show({});
      return;
    }
    shown_ = *snapshot;
    // the list holds the rows
    shown_->rows.reset();
    newSession_.Show({.label = Loc("bot_run_new_session"), .run = [this] {
                        link_->StartNew();
                        GoToRun();
                      }});
    std::vector<kit::Item> head;
    if (HasContent(*snapshot)) AddSearch(head);
    if (const hstring denied = DeniedWords(snapshot->join_denied_by); !denied.empty()) {
      head.push_back({.key = "denied", .part = kit::Note{denied}});
    }
    head.push_back(ReadItem(snapshot, Words(snapshot->read ? snapshot->read->error_id : std::string())));
    ShowList(snapshot, std::move(head));
    ShowJoined(*snapshot);
    switch_.Show(snapshot->switching);
    if (!snapshot->open_agent_id.empty()) {
      Act([](const Controller& c) { c.openTaken(); });
      GoToSession(context(), *link_, snapshot->open_agent_id);
    }
  }

 private:
  static ReadWords Words(const std::string& errorId) {
    return {.empty = std::wstring(Loc("bot_sessions_empty")),
            .failed = std::wstring(Loc("bot_sessions_list_failed")),
            .unavailable = std::wstring(SessionErrorWords(errorId, Loc("bot_sessions_history_unavailable"))),
            .notAllowed = std::wstring(Loc("bot_sessions_refused"))};
  }

  hstring PeriodTitle(const std::string& period) const {
    hstring name;
    if (period == urnet::SidecarSessionPeriodToday) name = Loc("burner_today");
    if (period == urnet::SidecarSessionPeriodYesterday) name = Loc("burner_yesterday");
    if (period == urnet::SidecarSessionPeriodPastWeek) name = Loc("burner_search_past_week");
    if (period == urnet::SidecarSessionPeriodEarlier) name = Loc("bot_sessions_earlier");
    if (name.empty() || !shown_) return name;
    for (const auto& group : ValuesOf(shown_->groups)) {
      if (group.period == period) return Say("bot_sessions_group_count", std::wstring(name), CountIn(group.count));
    }
    return name;
  }

  // ---- the search ----

  void AddSearch(std::vector<kit::Item>& items) {
    const Snapshot& now = *shown_;
    if (0 < now.session_count) {
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("bot_sessions_search_field"),
                                           .query = winrt::to_hstring(now.query),
                                           .changed = [this](std::string query) { SetQuery(query); }}});
    }
    if (now.can_filter) {
      kit::Filters devices;
      for (const auto& device : ValuesOf(now.devices)) {
        const hstring name = device.here && device.name.empty() ? Loc("bot_run_this_device") : DeviceName(device.name);
        devices.filters.push_back({device.device_id, FactsLine({name, hstring{CountIn(device.count)}}),
                                   now.device_id == device.device_id});
      }
      devices.toggled = [this](const std::string& device, bool on) {
        Act([device = on ? device : std::string()](const Controller& c) { c.setDevice(device); });
      };
      items.push_back({.key = "devices", .part = std::move(devices)});
    }
    AddSearchLine(items);
  }

  // What the search came to where its rows alone don't say it.
  void AddSearchLine(std::vector<kit::Item>& items) {
    const Snapshot& now = *shown_;
    const bool none = !now.list || now.list->count == 0;
    hstring line;
    if (now.search == urnet::SidecarSessionSearchFailed) line = Loc("bot_sessions_failed");
    if (now.search == urnet::SidecarSessionSearchUnavailable) line = Loc("bot_sessions_history_unavailable");
    if (now.search == urnet::SidecarSessionSearchPartial) line = Loc("bot_sessions_partial");
    if (now.search == urnet::SidecarSessionSearchComplete && none && !now.query.empty()) {
      line = Loc("bot_sessions_no_matches");
    }
    if (line.empty()) return;
    items.push_back(MessageItem("search-line", line,
                                now.can_retry_search
                                    ? kit::Action{.label = Loc("retry"),
                                                  .run = [this] { Act([](const Controller& c) { c.search(); }); }}
                                    : kit::Action{.label = Loc("clear"), .run = [this] { SetQuery({}); }}));
  }

  void SetQuery(const std::string& query) {
    query_->Set(query);
    Act([query](const Controller& c) { c.setQuery(query); });
  }

  // ---- the rows ----

  // The session with the one thing to do with it, which a press anywhere on the row
  // does, and the files named in it, by their exact paths.
  std::vector<kit::Row> RowsOf(const Session& session) {
    hstring where;
    if (!session.holder_device_id.empty()) {
      where = Say("bot_sessions_join_holder", InSentence(DeviceName(session.holder_name)));
    } else if (session.in_use_here && !session.current) {
      // the current one says so already
      where = Loc("bot_sessions_in_use_here");
    } else {
      where = session.here ? Loc("bot_run_this_device") : DeviceName(session.device_name);
    }
    const std::string& action = session.action;
    // why it can't be joined stands over the list, and trying again changes nothing
    const bool isDenied = !session.holder_device_id.empty() && shown_ && !shown_->join_denied_by.empty();
    const bool isUnknown = action == urnet::SidecarSessionActionUnavailable && !isDenied;
    kit::Row row{.key = session.key,
                 .title = SessionName(session.label, session.key),
                 .supporting = FactsLine(
                     {session.current ? Loc("bot_sessions_current") : hstring{},
                      isUnknown ? Loc("remote_harnesses_state_unknown") : hstring{},
                      where,
                      // how full it is shows once that is a reason to compact
                      session.context_near_full
                          ? Say("bot_sessions_context_used", InSentence(ShareText(session.context_percent)))
                          : hstring{}}),
                 // the device stays where the line has no room for both; under its heading
                 // yesterday needs no day
                 .ifRoom = FactsLine({session.period == urnet::SidecarSessionPeriodYesterday
                                          ? HourText(session.last_millis)
                                          : AgoText(session.last_millis)}),
                 .selected = shown_ && shown_->join && shown_->join->key == session.key};
    const auto choose = [this, key = session.key, version = session.version] {
      Act([key, version](const Controller& c) { c.choose(key, version); });
    };
    if (action == urnet::SidecarSessionActionWorking) {
      row.end = kit::End::Status(kit::Dot::Working, Loc("bot_harnesses_working"));
    } else if (action == urnet::SidecarSessionActionCompact) {
      row.end = kit::End::Act({.label = Loc("bot_run_compact"), .run = [this] {
                                 link_->Compact();
                                 GoToRun();
                               }});
    } else if (action == urnet::SidecarSessionActionJoin) {
      row.end = kit::End::Act({.label = Loc("bot_sessions_join"), .run = choose});
    } else if (action == urnet::SidecarSessionActionOpen || action == urnet::SidecarSessionActionSwitch) {
      row.end = kit::End::Act({.label = Loc("bot_sessions_switch"), .run = choose});
    } else if (isUnknown) {
      row.end = kit::End::Act({.label = Loc("retry"), .run = [this] { Refresh(); }});
    }
    std::vector<kit::Row> rows{std::move(row)};
    for (const auto& file : ValuesOf(session.files)) {
      const size_t slash = file.path.find_last_of("/\\");
      rows.push_back({.key = session.key + "\n" + file.path,
                      .title = NameText(slash == std::string::npos ? file.path : file.path.substr(slash + 1)),
                      .supporting = PathText(file.path),
                      .end = kit::End::Go(),
                      .press = [this, argument = ArgumentOf({file.agent_id, file.path})] {
                        context().open({"T44", argument});
                      }});
    }
    return rows;
  }

  // ---- a session of another device ----

  void ShowJoined(const Snapshot& snapshot) {
    if (!snapshot.join) {
      joined_.reset();
      CloseInner();
      return;
    }
    const urnet::SidecarSessionJoin& join = *snapshot.join;
    const auto leave = [this] { Act([](const Controller& c) { c.leaveJoined(); }); };
    if (!joined_) joined_ = std::make_unique<JoinedSession>(page().root(), ask_);
    OpenInner(join.key, SessionName(join.label, join.key), leave, joined_->root());
    inner().SetAction(kit::Action{.label = Loc("bot_sessions_leave"), .run = leave});
    joined_->Show(snapshot);
  }

  void GoToRun() { context().follow(Section::Bot, {}); }

  const std::shared_ptr<RunLink> link_;
  const AsksSessions ask_;
  std::optional<Snapshot> shown_;  // without its rows
  const std::shared_ptr<KeptText> query_ = std::make_shared<KeptText>();
  std::string current_;
  PageAct newSession_;
  std::unique_ptr<JoinedSession> joined_;
  dispatching::DispatcherQueueTimer minute_{nullptr};
  dispatching::DispatcherQueueTimer::Tick_revoker ticked_;
  SwitchSlot switch_;
};

// ---- previews ------------------------------------------------------------------

int64_t Ago(int64_t minutes) {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  return std::chrono::duration_cast<std::chrono::milliseconds>(now).count() - minutes * 60'000;
}

Session SampleSession(std::string label, const char* period, const char* action, int64_t minutes) {
  Session session;
  session.key = "run-" + label;
  session.version = 1;
  session.label = std::move(label);
  session.period = period;
  session.action = action;
  session.last_millis = Ago(minutes);
  session.here = true;
  return session;
}

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  Session current = SampleSession("fix-login", urnet::SidecarSessionPeriodToday, urnet::SidecarSessionActionCompact, 1);
  current.current = current.in_use_here = current.context_near_full = true;
  current.context_percent = 91;
  Session joined = SampleSession("release-notes", urnet::SidecarSessionPeriodToday, urnet::SidecarSessionActionJoin, 4);
  joined.holder_device_id = "d2";
  joined.holder_name = "Dana's laptop";
  Session working =
      SampleSession("nightly-checks", urnet::SidecarSessionPeriodToday, urnet::SidecarSessionActionWorking, 0);
  working.in_use_here = true;
  Session other = SampleSession("migrate-billing", urnet::SidecarSessionPeriodYesterday,
                                urnet::SidecarSessionActionSwitch, 1'500);
  other.here = false;
  other.device_name = "Workstation";
  Session unnamed = SampleSession("", urnet::SidecarSessionPeriodPastWeek, urnet::SidecarSessionActionOpen, 5'000);
  unnamed.key = "6c5d2f43-9a1e-4c0b";
  Session unknown = SampleSession("compare-providers", urnet::SidecarSessionPeriodEarlier,
                                  urnet::SidecarSessionActionUnavailable, 40'000);
  std::vector<Session> rows{current, joined, working, other, unnamed, unknown};
  snapshot.session_count = static_cast<int64_t>(rows.size());
  snapshot.groups = {{urnet::SidecarSessionPeriodToday, 3},
                     {urnet::SidecarSessionPeriodYesterday, 1},
                     {urnet::SidecarSessionPeriodPastWeek, 1},
                     {urnet::SidecarSessionPeriodEarlier, 1}};
  snapshot.can_filter = true;
  snapshot.devices = {{"d1", "", true, 4}, {"d2", "Dana's laptop", false, 1}, {"d3", "Workstation", false, 1}};
  snapshot.search = urnet::SidecarSessionSearchNone;
  SampleRows(snapshot.list, snapshot.rows, urnet::SidecarSessionRowList(std::move(rows)));
  return snapshot;
}

Snapshot SampleSearch() {
  Snapshot snapshot = Sample();
  snapshot.query = "clock";
  snapshot.search = urnet::SidecarSessionSearchPartial;
  snapshot.can_retry_search = true;
  Session found = SampleSession("fix-login", "", urnet::SidecarSessionActionOpen, 1);
  found.files = {{"/home/dana/work/server/session/refresh.go", "a1"}, {"/home/dana/work/server/session/refresh_test.go", "a1"}};
  SampleRows(snapshot.list, snapshot.rows, urnet::SidecarSessionRowList{found});
  snapshot.groups.reset();
  return snapshot;
}

Snapshot SampleNoMatch() {
  Snapshot snapshot = Sample();
  snapshot.query = "invoice from March";
  snapshot.search = urnet::SidecarSessionSearchComplete;
  SampleRows(snapshot.list, snapshot.rows, urnet::SidecarSessionRowList{});
  return snapshot;
}

Snapshot SampleRefused(const char* state, const char* stale = "none") {
  Snapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(state, stale, true);
  return snapshot;
}

Snapshot SampleJoined(const char* state) {
  Snapshot snapshot = Sample();
  urnet::SidecarSessionJoin join;
  join.key = "run-release-notes";
  join.label = "release-notes";
  join.device_name = "Dana's laptop";
  join.state = state;
  join.files_elsewhere = true;
  snapshot.join = join;
  if (join.state != urnet::SidecarSessionJoinLive) return snapshot;
  SampleRows(snapshot.join_list, snapshot.join_rows,
             urnet::SidecarSessionJoinRowList{{"j1", 1, true}, {"j2", 1, false}, {"j3", 1, true}});
  const auto text = [](const char* row, const char* words) {
    urnet::SidecarTextEdit edit;
    edit.key = row;
    edit.text = words;
    return edit;
  };
  snapshot.join_texts = {text("j1", "Write the release notes for 3.2.1 from what was merged since 3.2.0."),
                         text("j2", "I read 14 merged changes. Two are for people who use the app: sessions survive a "
                                    "device's sleep, and the sign-in page says when a clock is wrong."),
                         text("j3", "Leave out the internal ticket numbers.")};
  return snapshot;
}

Snapshot SampleSwitch(const char* state) {
  Snapshot snapshot = Sample();
  urnet::SidecarSessionSwitch switching;
  switching.key = "run-migrate-billing";
  switching.label = "migrate-billing";
  switching.state = state;
  switching.device_name = "Workstation";
  switching.model = "Qwen3 Coder 480B";
  switching.old_model = "Llama 4 Scout on Workstation";
  switching.tainted = switching.private_ = switching.cut = true;
  switching.can_switch = switching.state == urnet::SidecarSessionSwitchPlanned;
  if (switching.state == urnet::SidecarSessionSwitchRefused) switching.error_id = urnet::SidecarSessionErrorLive;
  snapshot.switching = switching;
  return snapshot;
}

}  // namespace

Areas::Factory MakesSessions(std::shared_ptr<RunLink> link) {
  return [link = std::move(link)](const ScreenContext& context) {
    auto screen = std::make_shared<SessionsScreen>(context, link);
    screen->OpenController();
    return screen;
  };
}

void AddSessionSamples(Areas& areas) {
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    AddBotPreview(areas, name, {}, MakesSample<SessionsScreen>(sample));
  };
  add("bot.sessions", Sample());
  add("bot.sessions-search", SampleSearch());
  add("bot.sessions-no-match", SampleNoMatch());
  add("bot.sessions-empty", SampleRefused(urnet::SidecarReadEmpty));
  add("bot.sessions-failed", SampleRefused(urnet::SidecarReadFailed));
  add("bot.sessions-unavailable", SampleRefused("unavailable"));
  Snapshot offline = Sample();
  offline.read = SampleRead(urnet::SidecarReadContent, "offline");
  add("bot.sessions-offline", offline);
  Snapshot denied = Sample();
  denied.join_denied_by = urnet::SidecarHarnessDeniedByPolicy;
  for (Session& session : *denied.rows) {
    if (session.action == urnet::SidecarSessionActionJoin) session.action = urnet::SidecarSessionActionUnavailable;
  }
  add("bot.sessions-denied", denied);
  add("bot.sessions-joined", SampleJoined(urnet::SidecarSessionJoinLive));
  add("bot.sessions-ended", SampleJoined(urnet::SidecarSessionJoinEnded));
  add("bot.sessions-switch", SampleSwitch(urnet::SidecarSessionSwitchPlanned));
  add("bot.sessions-refused", SampleSwitch(urnet::SidecarSessionSwitchRefused));
}

}  // namespace urnw::sidecar::bot
