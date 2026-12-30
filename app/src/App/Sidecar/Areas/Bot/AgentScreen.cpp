// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/AgentScreen.h"

#include <chrono>
#include <optional>
#include <utility>

#include "Sidecar/Areas/Bot/AgentAddress.h"
#include "Sidecar/Areas/Bot/AgentParts.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/SessionAccess.h"
#include "Sidecar/Areas/Bot/SwitchSheet.h"
#include "Sidecar/Areas/Bot/WorkWords.h"
#include "Sidecar/Areas/Settings/SkillLibrary.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarAgentViewController;
using Snapshot = urnet::SidecarAgentSnapshot;

// What of an agent opens on a page of its own.
constexpr char kSummaries[] = "summaries";
constexpr char kThreads[] = "threads";
constexpr char kChildren[] = "children";
constexpr char kRuns[] = "runs";

// "Runs (40)", where not all of them are here.
hstring Counted(const hstring& title, int64_t count, size_t here) {
  return static_cast<int64_t>(here) < count ? Say("bot_sessions_group_count", std::wstring(title), CountIn(count))
                                            : title;
}

class AgentScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  AgentScreen(const ScreenContext& context, std::shared_ptr<RunLink> link, std::shared_ptr<FeedLink> feed)
      : ControllerScreen(context, NameText(context.route.argument)),
        name_(context.route.argument),
        feed_(std::move(feed)),
        message_(page()),
        opener_(root(), context, std::move(link),
                [this](auto open, auto draw) -> RunOpener::Holder& {
                  return Hold<urnet::SidecarSessionsViewController, urnet::SidecarSessionsSnapshot>(std::move(open),
                                                                                                   std::move(draw));
                }),
        thread_([this](const std::string&) { return ThreadParts(); },
                [this](const std::string&) { Act([](const Controller& c) { c.closeThread(); }); }) {}

  void OpenController() {
    Open([name = name_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openAgentViewController(api, name);
    });
    // who may use it, and what waits to go to them
    accessHolder_ = &Hold<AccessController, AccessSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamAgentsViewController(api); },
        [this](const AccessSnapshot* now) { ShowAccess(now); });
  }
  void ShowAccess(const AccessSnapshot* now) {
    access_ = now ? std::optional(*now) : std::nullopt;
    // a new controller, as after the sidecar was attached anew, has no page open
    if (access_ && (!access_->page || access_->page->name != name_)) {
      ActOnAccess([name = name_](const AccessController& c) { c.openPage(name); });
    }
    DrawPage();
  }
  void ShowAddress(const AddressSnapshot* now) {
    address_ = now ? std::optional(*now) : std::nullopt;
    DrawPage();
  }
  bool FocusRow(const Route& closed) override { return opener_.Return() || ControllerScreen::FocusRow(closed); }

  void ShowPart(const std::string& part) {
    part_ = part;
    DrawPart();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    HoldAddress();
    DrawPage();
    message_.Show(shown_ && shown_->can_message
                      ? kit::Action{.label = Say("bot_agent_message", InSentence(name_)),
                                    .run = [this] { Message(); }}
                      : kit::Action{});
    DrawPart();
    thread_.Show(root(), context(), shown_ ? shown_->open_thread_key : std::string());
  }

 private:
  void ActOnAccess(std::function<void(const AccessController&)> act) {
    if (accessHolder_) accessHolder_->Act(std::move(act));
  }

  // Its email address is asked for once the page knows whose it is. A preview has no
  // controllers.
  void HoldAddress() {
    if (addressHolder_ || !accessHolder_ || !shown_ || !shown_->facts) return;
    addressHolder_ = &Hold<AddressController, AddressSnapshot>(
        [name = shown_->facts->name](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return sidecar.openAgentMailAddressViewController(api, name);
        },
        [this](const AddressSnapshot* now) { ShowAddress(now); });
  }

  AgentAddressActs AddressActs() {
    return {.act =
                [this](std::function<void(const AddressController&)> run) {
                  if (addressHolder_) addressHolder_->Act(std::move(run));
                },
            .ask = [this](kit::Question question) { Ask(std::move(question)); },
            .copy = [this](const hstring& address) { Copy(address); }};
  }

  void DrawPage() {
    const Snapshot* snapshot = shown_ ? &*shown_ : nullptr;
    const AccessSnapshot* access = access_ ? &*access_ : nullptr;
    const bot::ActOnAccess act = [this](std::function<void(const AccessController&)> run) { ActOnAccess(std::move(run)); };
    const ReadWords words{.empty = std::wstring(Loc("bot_agent_gone")),
                          .failed = std::wstring(Loc("something_went_wrong")),
                          .unavailable = std::wstring(Loc("sidecar_state_unavailable")),
                          .notAllowed = std::wstring(Loc("sidecar_state_unavailable"))};
    std::vector<kit::Item> items{ReadItem(snapshot, words)};
    // first what waits for the person
    AddSessionAnswers(items, access, name_, act);
    if (shown_ && shown_->facts) {
      items.push_back({.key = "facts", .part = FactsOf(*shown_->facts)});
      items.push_back({.key = "parts", .part = PartsOf(*shown_)});
      const bool ended = shown_->facts->retired || shown_->end_outcome == urnet::SidecarAgentEndDone;
      if (address_) AddAgentAddress(items, *address_, ended, AddressActs());
    }
    // also while the rest can't be read: what was given can always end
    AddSessionAccess(items, access, name_, act);
    if (shown_) AddEnd(items, *shown_);
    Show(std::move(items));
    ShowSessionAccessEnd(accessEnd_, root(), context(), access, name_, act);
  }

  void Message() {
    // its own: opening the feed may close this page
    const auto feed = feed_;
    const std::string name = name_;
    context().open({"T5", ""});
    feed->Message(name);
  }

  // What came of ending it, and the button, apart from the rest and red. The sdk says where
  // it can be ended: on the device it works on, by its own person.
  void AddEnd(std::vector<kit::Item>& items, const Snapshot& now) {
    const std::wstring name = InSentence(name_);
    if (now.end_outcome == urnet::SidecarAgentEndDone) {
      items.push_back({.key = "ended", .part = kit::Words{Say("bot_agent_end_done", name)}});
      // the network can't be reached, and the device sees to the rest by itself
      if (!now.end_retired) items.push_back({.key = "ended-later", .part = kit::Note{Loc("bot_agent_end_later")}});
      return;
    }
    if (now.end_outcome == urnet::SidecarAgentEndNotHere) {
      AddSaid(items, "end-said", Say("bot_agent_end_not_here", name), kit::Tone::Caution);
    } else if (now.end_outcome == urnet::SidecarAgentEndFailed) {
      AddSaid(items, "end-said", Say("bot_agent_end_failed", name), kit::Tone::Danger);
    } else if (now.end_outcome == urnet::SidecarAgentEndUnsure) {
      AddSaid(items, "end-said", Say("bot_agent_end_unsure", name), kit::Tone::Caution);
    }
    if (!now.can_end && !now.ending) return;
    items.push_back({.key = "end",
                     .part = kit::Actions{{{.label = Loc("bot_agent_end"),
                                            .run = [this] { AskToEnd(); },
                                            .danger = true,
                                            .busy = now.ending}}}});
  }

  // It can't be undone. Nothing but this question's yes ends an agent.
  void AskToEnd() {
    Ask({.title = Say("bot_agent_end_title", InSentence(name_)),
         .text = Loc("bot_agent_end_body"),
         .action = {.label = Loc("bot_agent_end"),
                    .run = [this] { Act([](const Controller& c) { c.end(); }); },
                    .danger = true}});
  }

  static kit::Facts FactsOf(const urnet::SidecarAgentFacts& facts) {
    kit::Facts all;
    const auto add = [&all](std::string_view label, const hstring& value) {
      if (!value.empty()) all.facts.push_back({Loc(label), value});
    };
    // what its run did so far, where that reports no plan
    add("bot_agent_status", FactsLine({AgentStateWords(facts.state, facts.retired, facts.stopped), CountsWords(facts.counts),
                                       UnverifiedWords(facts.trusted)}));
    add("bot_agent_task", FactsLine({NameText(facts.task), NameText(facts.activity)}));
    add("bot_agent_runs_on", NameText(facts.host_name));
    add("bot_agent_model", ModelName(facts.model_name, facts.model));
    hstring strength;
    if (facts.strength == "strong") strength = Loc("bot_harness_strong");
    if (facts.strength == "weak") strength = Loc("bot_harness_weak");
    add("bot_agent_harness", FactsLine({NameText(facts.harness), strength}));
    return all;
  }

  // Whether its session uses the skill library, under its model, and who started it. Then a row
  // for each thing it has: how many and the way to them, or that there are none.
  kit::Group PartsOf(const Snapshot& now) {
    const urnet::SidecarAgentFacts& facts = *now.facts;
    kit::Group group;
    AddSkillLibrary(group, now);
    AddStarted(group, facts);

    const std::vector<urnet::SidecarAgentSummary>& summaries = ValuesOf(now.summaries);
    kit::Row latest{.key = kSummaries, .title = Loc("bot_agent_summary")};
    if (summaries.empty()) {
      latest.supporting = Loc("bot_agent_no_summaries");
    } else {
      latest.supporting =
          summaries.front().withheld ? Loc("bot_agent_summary_withheld") : NameText(summaries.front().text);
      latest.supportingLines = 2;
      latest.end = kit::End::Go();
      latest.press = [this] { ShowPart(kSummaries); };
    }
    group.rows.push_back(std::move(latest));

    AddPart(group, kThreads, Loc("bot_agent_threads"), now.thread_count, Loc("bot_agent_no_threads"));
    if (0 < now.child_count) {
      AddPart(group, kChildren, Say("bot_agents_started_by", InSentence(name_)), now.child_count, {});
    }
    AddRuns(group, now);
    if (facts.retired) return group;
    group.rows.push_back({.key = "T69",
                          .title = Loc("delivery_review_title"),
                          .end = kit::End::Go(),
                          .press = [this] { context().open({"T69", name_}); }});
    // its mentor and its memory are chosen on the session that is open here
    if (!facts.open_agent_id.empty()) {
      group.rows.push_back({.key = facts.open_agent_id,
                            .title = Loc("amp_title"),
                            .end = kit::End::Go(),
                            .press = [this, id = facts.open_agent_id] { context().open({"T31", id}); }});
    }
    return group;
  }

  void AddSkillLibrary(kit::Group& group, const Snapshot& now) {
    if (!now.can_set_skill_library) return;
    const hstring problem = settings::SkillLibraryProblem(now.skill_library_error_id, now.skill_library_error_text);
    group.rows.push_back({.key = "skill-library",
                          .title = Loc("skill_library_title"),
                          .supporting = problem,
                          .supportingTone = kit::Tone::Danger,
                          .end = kit::End::Switch(now.skill_library_on,
                                                  [this](bool on) {
                                                    Act([on](const Controller& c) { c.setSkillLibraryOn(on); });
                                                  }),
                          .says = problem});
  }

  void AddStarted(kit::Group& group, const urnet::SidecarAgentFacts& facts) {
    const hstring ago = AgoText(facts.started_at_millis);
    if (!facts.parent_name.empty()) {
      const std::wstring parent = InSentence(facts.parent_name);
      group.rows.push_back({.key = facts.parent_name,
                            .title = ago.empty() ? Say("bot_agents_started_by", parent)
                                                 : Say("bot_agent_started_by_at", parent, std::wstring(ago)),
                            .end = kit::End::Go(),
                            .press = [this, parent = facts.parent_name] { context().open({"T8", parent}); }});
    } else if (!ago.empty()) {
      group.rows.push_back({.key = "started", .title = Say("bot_agent_started_by_you_at", std::wstring(ago))});
    }
  }

  void AddPart(kit::Group& group, const char* part, const hstring& title, int64_t count, const hstring& none) {
    kit::Row row{.key = part, .title = title};
    if (count == 0) {
      row.supporting = none;
    } else {
      row.end = kit::End::Go(hstring{CountIn(count)});
      row.press = [this, part] { ShowPart(part); };
    }
    group.rows.push_back(std::move(row));
  }

  void AddRuns(kit::Group& group, const Snapshot& now) {
    const std::string read = now.runs_read ? now.runs_read->state : std::string(urnet::SidecarReadLoading);
    if (read == urnet::SidecarReadFailed) {
      group.rows.push_back({.key = kRuns,
                            .title = Loc("bot_sessions_title"),
                            .supporting = Loc("something_went_wrong"),
                            .end = kit::End::Act({.label = Loc("retry"), .run = [this] { Refresh(); }})});
      return;
    }
    // where no harness runs on this device there is nothing its runs could be read through
    hstring none = Loc("sidecar_state_unavailable");
    if (read == urnet::SidecarReadLoading) none = Loc("loading");
    if (read == urnet::SidecarReadContent || read == urnet::SidecarReadEmpty) none = Loc("bot_agent_no_runs");
    AddPart(group, kRuns, Loc("bot_sessions_title"), now.run_count, none);
  }

  // ---- the page of one of them ----

  void DrawPart() {
    if (part_.empty() || !shown_ || !shown_->facts) {
      part_.clear();
      CloseInner();
      return;
    }
    const Snapshot& now = *shown_;
    hstring title;
    std::vector<kit::Item> items;
    kit::Group rows;
    if (part_ == kSummaries) {
      title = Loc("bot_agent_summary");
      AddSummaries(items, ValuesOf(now.summaries));
    } else if (part_ == kThreads) {
      const auto& threads = ValuesOf(now.threads);
      title = Counted(Loc("bot_agent_threads"), now.thread_count, threads.size());
      for (const auto& thread : threads) rows.rows.push_back(RowOf(thread));
    } else if (part_ == kChildren) {
      const auto& children = ValuesOf(now.children);
      title = Counted(Say("bot_agents_started_by", InSentence(name_)), now.child_count, children.size());
      for (const auto& child : children) rows.rows.push_back(RowOf(child));
    } else {
      const auto& runs = ValuesOf(now.runs);
      title = Counted(Loc("bot_sessions_title"), now.run_count, runs.size());
      for (const auto& run : runs) rows.rows.push_back(RowOf(run));
    }
    items.push_back({.key = "rows", .part = std::move(rows)});
    OpenInner(part_, title, [this] {
      part_.clear();
      CloseInner();
    });
    ShowInner(std::move(items));
  }

  static void AddSummaries(std::vector<kit::Item>& items, const std::vector<urnet::SidecarAgentSummary>& summaries) {
    for (size_t i = 0; i < summaries.size(); ++i) {
      const urnet::SidecarAgentSummary& summary = summaries[i];
      const std::string key = "summary-" + std::to_string(i);
      items.push_back({.key = key + "-at", .part = kit::SectionTitle{AgoText(summary.at_millis)}});
      items.push_back({.key = key,
                       .part = kit::Words{summary.withheld ? Loc("bot_agent_summary_withheld") : NameText(summary.text)}});
    }
  }

  kit::Row RowOf(const urnet::SidecarAgentThread& thread) {
    std::vector<hstring> names;
    if (thread.person) names.push_back(Loc("bot_agents_you"));
    names.push_back(NamesText(thread.names));
    std::wstring title;
    for (const hstring& name : names) {
      if (name.empty()) continue;
      if (!title.empty()) title += L", ";
      title += name;
    }
    return {.key = thread.key,
            .title = hstring{title},
            .supporting = FactsLine({SayCount("bot_agent_thread_messages", thread.message_count, CountIn(thread.message_count)),
                                     thread.closed ? Loc("bot_agents_closed") : hstring{}}),
            .end = kit::End::Value(AgoText(thread.last_millis)),
            .press = [this, key = thread.key] { Act([key](const Controller& c) { c.openThread(key); }); }};
  }
  kit::Row RowOf(const urnet::SidecarFeedAgent& child) {
    return {.key = child.key,
            .title = NameText(child.key),
            .supporting = FactsLine({NameText(child.host_name), NameText(child.task)}),
            .supportingLines = 1,
            .end = AgentStatus(child.state, child.retired, child.stopped),
            .press = [this, name = child.key] { context().open({"T8", name}); }};
  }
  kit::Row RowOf(const urnet::SidecarAgentRun& run) {
    return {.key = run.key,
            .title = AgoText(run.last_millis),
            .supporting = FactsLine({ModelName(run.model_name, run.model),
                                     SayCount("bot_agent_run_entries", run.entry_count, CountIn(run.entry_count))}),
            .end = run.open ? kit::End::Chip(Loc("bot_agent_run_open"), kit::Tone::Info) : kit::End::Go(),
            .press = [this, id = run.key] { opener_.Open(id, name_); }};
  }

  SheetParts ThreadParts() {
    if (shown_->thread) return ThreadSheet(*shown_->thread);
    SheetParts sheet{.title = Loc("bot_agent_thread")};
    sheet.items.push_back(PartReadItem("thread", shown_->thread_read,
                                       {.empty = std::wstring(Loc("bot_agent_no_threads")),
                                        .failed = std::wstring(Loc("something_went_wrong")),
                                        .unavailable = std::wstring(Loc("sidecar_state_unavailable")),
                                        .notAllowed = std::wstring(Loc("sidecar_state_unavailable"))}));
    return sheet;
  }

  const std::string name_;
  const std::shared_ptr<FeedLink> feed_;
  std::optional<Snapshot> shown_;
  std::optional<AccessSnapshot> access_;
  ControllerHolder<AccessController, AccessSnapshot>* accessHolder_ = nullptr;
  std::optional<AddressSnapshot> address_;
  ControllerHolder<AddressController, AddressSnapshot>* addressHolder_ = nullptr;
  std::string part_;
  PageAct message_;
  RunOpener opener_;
  // last, so they close while what they draw still stands
  OneSheet thread_;
  SheetSlot accessEnd_;
};

// ---- previews ------------------------------------------------------------------

int64_t Ago(int64_t minutes) {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  return std::chrono::duration_cast<std::chrono::milliseconds>(now).count() - minutes * 60'000;
}

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.version = 1;
  snapshot.name = "build1";
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  urnet::SidecarAgentFacts facts;
  facts.name = "build1";
  facts.host_name = "Dana's laptop";
  facts.harness = "ur";
  facts.model = "Qwen3.8 27B";
  facts.strength = "strong";
  facts.open_agent_id = "a1";
  facts.state = urnet::SidecarAgentStateWorking;
  facts.activity = "running go test ./...";
  facts.counts = urnet::SidecarWorkCounts{};
  facts.counts->has_files = true;
  facts.counts->files_read = 12;
  facts.counts->files_written = 3;
  facts.counts->tool_calls = 41;
  facts.task = "Fix the login test that fails when a device wakes from sleep, and prove it with a run of the whole package";
  facts.trusted = true;
  facts.started_at_millis = Ago(130);
  snapshot.facts = facts;
  snapshot.summaries = {
      {"The refresh compares wall-clock time. I replaced it with the monotonic clock and every test of the package "
       "passes; the integration tests are next.",
       Ago(4), true, false},
      {"Read the session package. The failing test expects 401 and gets 200 after a sleep.", Ago(38), true, false},
      {"", Ago(90), false, true}};
  snapshot.summary_count = 3;
  urnet::SidecarAgentThread thread;
  thread.key = "t1";
  thread.names = {"build1", "checker"};
  thread.person = true;
  thread.message_count = 6;
  thread.last_millis = Ago(12);
  urnet::SidecarAgentThread closed = thread;
  closed.key = "t2";
  closed.person = false;
  closed.message_count = 2;
  closed.closed = true;
  closed.last_millis = Ago(95);
  snapshot.threads = {thread, closed};
  snapshot.thread_count = 14;
  urnet::SidecarFeedAgent child;
  child.key = "checker";
  child.host_name = "Dana's laptop";
  child.task = "Review the diff of session/refresh.go";
  child.state = urnet::SidecarAgentStateWaiting;
  child.trusted = true;
  snapshot.children = {child};
  snapshot.child_count = 1;
  snapshot.runs_read = SampleRead(urnet::SidecarReadContent);
  snapshot.runs = urnet::SidecarAgentRunList{
      {.key = "r1", .model = "Qwen3.8 27B", .first_millis = Ago(130), .last_millis = Ago(1), .entry_count = 212, .open = true},
      {.key = "r2", .model = "Qwen3.8 27B", .first_millis = Ago(3'000), .last_millis = Ago(2'900), .entry_count = 41}};
  snapshot.run_count = 2;
  snapshot.can_message = true;
  snapshot.can_end = true;
  snapshot.can_set_skill_library = true;
  return snapshot;
}

urnet::SidecarFeedRow SampleThread() {
  urnet::SidecarFeedRow row;
  row.key = "t1";
  row.kind = urnet::SidecarFeedKindThread;
  row.person = true;
  row.verified = true;
  row.at_millis = Ago(20);
  row.to_names = {"build1", "checker"};
  row.text = "Hold the release until the whole package passes, not only the session tests.";
  const auto reply = [](const char* row, const char* name, const char* text, int64_t minutes, bool verified) {
    urnet::SidecarFeedReply value;
    value.key = row;
    value.agent_name = name;
    value.text = text;
    value.at_millis = Ago(minutes);
    value.verified = verified;
    return value;
  };
  row.replies = {reply("m1", "build1", "Understood. The package has 212 tests; 3 are left.", 16, true),
                 reply("m2", "checker", "I read the diff and found nothing that blocks it.", 12, false)};
  row.reply_count = 5;
  return row;
}

Areas::Factory MakesAgent(Snapshot sample, std::string part = {}, std::optional<AccessSnapshot> access = std::nullopt,
                          std::optional<AddressSnapshot> address = std::nullopt) {
  return [sample = std::move(sample), part, access = std::move(access),
          address = std::move(address)](const ScreenContext& context) {
    ScreenContext named = context;
    named.route = {"T8", "build1"};
    auto screen = std::make_shared<AgentScreen>(named, std::make_shared<RunLink>(), std::make_shared<FeedLink>());
    screen->ShowSample(sample);
    if (!part.empty()) screen->ShowPart(part);
    if (access) screen->ShowAccess(&*access);
    if (address) screen->ShowAddress(&*address);
    return screen;
  };
}

}  // namespace

void AddAgent(Areas& areas, std::shared_ptr<RunLink> link, std::shared_ptr<FeedLink> feed) {
  areas.AddScreen("T8", [link, feed](const ScreenContext& context) {
    auto screen = std::make_shared<AgentScreen>(context, link, feed);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, Areas::Factory detail) {
    AddBotPreview(areas, name, {}, std::move(detail));
  };
  add("bot.agent", MakesAgent(Sample()));
  add("bot.agent-runs", MakesAgent(Sample(), kRuns));
  add("bot.agent-threads", MakesAgent(Sample(), kThreads));
  add("bot.agent-summaries", MakesAgent(Sample(), kSummaries));
  Snapshot thread = Sample();
  thread.open_thread_key = "t1";
  thread.thread_read = SampleRead(urnet::SidecarReadContent);
  thread.thread = SampleThread();
  add("bot.agent-thread", MakesAgent(thread));
  // its session's skill library
  Snapshot library = Sample();
  library.skill_library_on = true;
  add("bot.agent-library", MakesAgent(library));
  library.skill_library_error_id = urnet::SidecarStaleOffline;
  add("bot.agent-library-not-saved", MakesAgent(library));
  // its email address
  const auto addAddress = [&add](const char* name, Snapshot sample, AddressSnapshot address) {
    add(name, MakesAgent(std::move(sample), {}, std::nullopt, std::move(address)));
  };
  addAddress("bot.agent-address", Sample(), SampleAgentAddress(urnet::SidecarAgentMailAddressNone));
  AddressSnapshot asked = SampleAgentAddress(urnet::SidecarAgentMailAddressNone);
  asked.task_kind = urnet::SidecarAgentMailAddressTaskCreate;
  asked.task = urnet::SidecarMailTask{.state = urnet::SidecarMailTaskWaiting, .approval_id = "a1"};
  addAddress("bot.agent-address-waiting", Sample(), asked);
  addAddress("bot.agent-address-own", Sample(), SampleAgentAddress(urnet::SidecarAgentMailAddressOwn));
  addAddress("bot.agent-address-taken", Sample(), SampleAgentAddress(urnet::SidecarAgentMailAddressTaken));
  addAddress("bot.agent-address-refused", Sample(), SampleAgentAddress(urnet::SidecarAgentMailAddressRefused));
  Snapshot retired = Sample();
  retired.facts->retired = true;
  retired.can_message = retired.can_end = retired.can_set_skill_library = false;
  addAddress("bot.agent-address-ended", retired, SampleAgentAddress(urnet::SidecarAgentMailAddressOwn));
  // who may use it
  const auto addAccess = [&add](const char* name, AccessSnapshot access) {
    add(name, MakesAgent(Sample(), {}, std::move(access)));
  };
  AccessSnapshot access = SampleSessionAccess("build1");
  addAccess("bot.agent-access", access);
  AccessSnapshot question = access;
  question.end = urnet::SidecarTeamAgentEnd{.id = 1, .person_name = "sam@northwind.example", .device_name = "render-server"};
  addAccess("bot.agent-access-end", question);
  access.page->access.reset();
  access.page->shown = false;
  addAccess("bot.agent-access-off", access);
  access.page->is_copied = true;
  access.page->harness_name = "Claude Code";
  addAccess("bot.agent-access-copy-off", access);
  access.page->is_changing = true;
  addAccess("bot.agent-access-copying", access);
  access.page->is_changing = false;
  access.page->shown = true;
  access.page->copied_file_count = 1'204;
  access.page->left_out_file_count = 3;
  addAccess("bot.agent-access-copied", access);
  access.page->can_manage = false;
  access.page->answered_on_name = "office-desktop";
  addAccess("bot.agent-access-elsewhere", access);
  AccessSnapshot answer = SampleSessionAnswer("build1");
  addAccess("bot.agent-answer", answer);
  answer.page->answers->front().can_send = false;
  answer.page->answers->front().blocked_id = urnet::SidecarAgentBlockedEnded;
  addAccess("bot.agent-answer-ended", answer);
  Snapshot stopped = Sample();
  stopped.facts->state = urnet::SidecarAgentStateIdle;
  stopped.facts->stopped = true;
  stopped.facts->activity.clear();
  add("bot.agent-stopped", MakesAgent(stopped));
  Snapshot ending = Sample();
  ending.can_end = false;
  ending.ending = true;
  add("bot.agent-ending", MakesAgent(ending));
  // the network couldn't be told yet
  Snapshot ended = Sample();
  ended.can_end = ended.can_message = ended.can_set_skill_library = false;
  ended.end_outcome = urnet::SidecarAgentEndDone;
  add("bot.agent-ended", MakesAgent(ended));
  Snapshot unsure = Sample();
  unsure.end_outcome = urnet::SidecarAgentEndUnsure;
  add("bot.agent-end-unsure", MakesAgent(unsure));
  Snapshot gone;
  gone.version = 1;
  gone.read = SampleRead(urnet::SidecarReadEmpty);
  add("bot.agent-gone", MakesAgent(gone));
  // what waits for the person's word, and what they gave, outlives it
  add("bot.agent-gone-answer", MakesAgent(gone, {}, SampleSessionAnswer("build1")));
}

}  // namespace urnw::sidecar::bot
