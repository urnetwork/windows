// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/FeedScreen.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <utility>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include "Sidecar/Areas/Bot/AgentParts.h"
#include "Sidecar/Areas/Bot/AgentStrip.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Composer.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/RunCards.h"
#include "Sidecar/Areas/Bot/RunSheets.h"
#include "Sidecar/Areas/Bot/SwitchSheet.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace dispatching = winrt::Microsoft::UI::Dispatching;

namespace {

using Controller = urnet::SidecarAgentsFeedViewController;
using Snapshot = urnet::SidecarAgentsFeedSnapshot;
using FeedRow = urnet::SidecarFeedRow;
using Approvals = urnet::SidecarAgentApprovalsSnapshot;
using Deliveries = urnet::SidecarDeliveriesSnapshot;

// a feed of this many has no search and no filters (DESIGN-UI.md "small")
constexpr int64_t kSmallCount = 12;
// what is longer is whole in its thread or on its agent's page
constexpr int kRowLines = 6;
// the agents a mention may mean, before their list scrolls
constexpr int kMentionsInView = 4;
constexpr double kRowHeight = kit::kRowHeight;
// T6's word for every agent
constexpr wchar_t kEveryone[] = L"@all";

std::string StateOf(const std::optional<urnet::SidecarReadState>& read) {
  return read ? read->state : std::string(urnet::SidecarReadLoading);
}

// What a preview draws beside the feed's own values.
struct FeedSample {
  Snapshot feed;
  std::optional<Approvals> approvals;
  std::optional<Deliveries> deliveries;
};

// The message to the agents (T6): those a typed mention may mean, what came of the
// last message, whom this one goes to, and the message.
class FeedComposer {
 public:
  struct Acts {
    std::function<void(std::string text, int32_t cursor)> edited;
    std::function<void()> send;
    std::function<void(const std::string& name)> choose;
    std::function<void()> dismiss;
  };
  explicit FeedComposer(Acts acts)
      : acts_(std::move(acts)),
        field_(L"agents-message", {.edited = [this](std::string text) { acts_.edited(std::move(text), field_.Cursor()); },
                                   .send = [this] { acts_.send(); }}) {
    root_.Spacing(kTight);
    mentionsRoom_.Content(mentions_.root());
    mentionsRoom_.MaxHeight(kMentionsInView * kRowHeight * std::max(1.0, kit::TextScale()));
    to_ = kit::MakeText(L"KitDetailTextStyle");
    to_.TextWrapping(xaml::TextWrapping::Wrap);
    root_.Children().Append(mentionsRoom_);
    root_.Children().Append(said_->root());
    root_.Children().Append(to_);
    root_.Children().Append(field_.root());
    SetShown(mentionsRoom_, false);
  }

  kit::FrameworkElement root() const { return root_; }
  void Focus() { field_.Focus(); }

  void Show(const Snapshot& now) {
    if (now.draft_version != draftVersion_) {
      // a mention chosen, a message sent, an agent to write to; the count of a
      // controller that opened anew starts again, and what is typed stands
      if (draftVersion_ < now.draft_version) field_.SetText(now.draft, static_cast<int32_t>(now.draft_cursor));
      draftVersion_ = now.draft_version;
    }
    const bool off = TakesNoMessage(now.read);
    shows_ = !off || !field_.Text().empty();
    if (off) {
      SetShown(mentionsRoom_, false);
    } else {
      ShowMentions(now);
    }
    SetShown(to_, !off);
    std::vector<kit::Item> said;
    if (const hstring outcome = OutcomeWords(now); !outcome.empty()) {
      said.push_back(NoticeItem("outcome", outcome, kit::Tone::Danger, acts_.dismiss));
    }
    said_->Show(std::move(said));
    ShowRecipients(now);
    field_.Show(
        {.name = Loc("bot_agents_compose_hint"), .canSend = now.can_send, .sending = now.sending, .off = off});
  }
  // Not where nobody can take a message and nothing was typed.
  bool shows() const { return shows_; }

 private:
  void ShowMentions(const Snapshot& now) {
    std::vector<kit::Row> rows;
    if (now.mentioning) {
      for (const auto& agent : ValuesOf(now.mentions)) {
        rows.push_back({.key = "mention-" + agent.key,
                        .title = L"@" + NameText(agent.key),
                        .supporting = FactsLine({AgentStateWords(agent.state, agent.retired, agent.stopped),
                                                 NameText(agent.host_name), NameText(agent.task)}),
                        .supportingLines = 1,
                        .press = [this, name = agent.key] { Choose(name); }});
      }
      if (now.mention_all) {
        rows.push_back({.key = "mention-all",
                        .title = kEveryone,
                        .supporting = Loc("bot_agents_all_agents"),
                        .press = [this] { Choose({}); }});
      }
    }
    mentions_.Show(rows);
    const bool appears = !rows.empty() && mentionsRoom_.Visibility() != xaml::Visibility::Visible;
    SetShown(mentionsRoom_, !rows.empty());
    // the keyboard stays in the field, so a screen reader would not come upon them
    if (appears) {
      xaml::Automation::AutomationProperties::SetName(
          mentionsRoom_, FactsLine({Loc("bot_agents_title"), CountText(now.mention_count)}));
      Announce(mentionsRoom_);
    }
  }
  void Choose(const std::string& name) {
    acts_.choose(name);
    // the message goes on where it was
    field_.Focus();
  }

  // Who receives it, always over the field (Q-UI-14).
  void ShowRecipients(const Snapshot& now) {
    const bool tooLong = 0 < now.draft_over_byte_count;
    const std::string kind = now.recipients ? now.recipients->kind : std::string(urnet::SidecarFeedToAll);
    const hstring names = now.recipients ? NamesText(now.recipients->names) : hstring{};
    hstring words;
    if (tooLong) {
      words = Loc("bot_agents_too_long");
    } else if (kind == urnet::SidecarFeedToAll) {
      words = Say("bot_agents_goes_to", InSentence(Loc("bot_agents_all_agents")));
    } else if (kind == urnet::SidecarFeedToNamed) {
      words = Say("bot_agents_goes_to", std::wstring(names));
    } else if (kind == urnet::SidecarFeedToOffline) {
      words = FactsLine({names, Loc("bot_agent_status_offline")});
    } else {
      words = Say("bot_agents_to_unknown", std::wstring(names));
    }
    const bool refused =
        tooLong || kind == urnet::SidecarFeedToOffline || kind == urnet::SidecarFeedToUnknown;
    if (std::exchange(refused_, refused) != refused) {
      to_.Style(kit::StyleOf(ToneStyleKey(refused ? kit::Tone::Danger : kit::Tone::Neutral)));
    }
    if (to_.Text() == words) return;
    const bool said = !to_.Text().empty();
    to_.Text(words);
    if (said) Announce(to_);
  }

  static hstring OutcomeWords(const Snapshot& now) {
    if (now.send_outcome == urnet::SidecarFeedSendNone) return {};
    if (now.send_outcome == urnet::SidecarFeedSendUnsure) return Loc("bot_agents_send_unsure");
    const hstring names = NamesText(now.send_names);
    return names.empty() ? Loc("bot_agents_not_sent") : Say("bot_agents_not_sent_to", std::wstring(names));
  }

  const Acts acts_;
  controls::StackPanel root_;
  controls::ScrollViewer mentionsRoom_;
  kit::GroupView mentions_;
  const std::shared_ptr<kit::Column> said_ = kit::Column::MakeHead();
  controls::TextBlock to_{nullptr};
  Composer field_;
  int64_t draftVersion_ = 0;
  bool shows_ = false;
  bool refused_ = false;
};

class FeedScreen final : public ListScreen<Controller, Snapshot, FeedRow> {
 public:
  FeedScreen(const ScreenContext& context, std::shared_ptr<RunLink> link, std::shared_ptr<FeedLink> feed)
      : ListScreen(context, Loc("bot_feed_title"), Loc("something_went_wrong"),
                   {.row = [this](const FeedRow& row) { return RowOf(row); }},
                   {.atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewest(at); }); }}),
        feed_(std::move(feed)),
        strip_({.open = [this](const std::string& name) { OpenAgent(name, {}); },
                .loadMore = [this] { Act([](const Controller& c) { c.loadMoreAgents(); }); },
                .loadPrevious = [this] { Act([](const Controller& c) { c.loadPreviousAgents(); }); },
                .atStart = [this](bool at) { Act([at](const Controller& c) { c.setAgentsAtStart(at); }); }}),
        composer_({.edited =
                       [this](std::string text, int32_t cursor) {
                         draft_->Set(text);
                         Act([text, cursor](const Controller& c) { c.setDraft(text, cursor); });
                       },
                   .send = [this] { Act([](const Controller& c) { c.send(); }); },
                   .choose = [this](const std::string& name) {
                     Act([name](const Controller& c) { c.chooseMention(name); });
                   },
                   .dismiss = [this] { Act([](const Controller& c) { c.dismissSendOutcome(); }); }}),
        opener_(root(), context, std::move(link),
                [this](auto open, auto draw) -> RunOpener::Holder& {
                  return Hold<urnet::SidecarSessionsViewController, urnet::SidecarSessionsSnapshot>(std::move(open),
                                                                                                   std::move(draw));
                }),
        thread_([this](const std::string&) { return ThreadSheet(*open_); },
                [this](const std::string&) { Act([](const Controller& c) { c.closeItem(); }); }) {
    LoadLook();
    // the list goes from the page's body into this one
    SetBody(nullptr);
    body_.emplace(list().root());
    SetBody(body_->root());
    minute_ = dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
    minute_.Interval(std::chrono::minutes(1));
    ticked_ = minute_.Tick(winrt::auto_revoke, [this](const auto&, const auto&) { list().Redraw(); });
    minute_.Start();
  }
  ~FeedScreen() override {
    minute_.Stop();
    if (attached_) feed_->Detach();
  }

  void OpenControllers() {
    Open([query = query_, draft = draft_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      Controller controller = sidecar.openAgentsFeedViewController(api);
      if (!controller) return controller;
      // a new one is told what the page holds
      if (const std::string words = query->Get(); !words.empty()) controller.setQuery(words);
      if (const std::string text = draft->Get(); !text.empty()) {
        controller.setDraft(text, static_cast<int64_t>(winrt::to_hstring(text).size()));
      }
      return controller;
    });
    approvalsHolder_ = &Hold<urnet::SidecarAgentApprovalsViewController, Approvals>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return sidecar.openAgentApprovalsViewController(api);
        },
        [this](const Approvals* snapshot) {
          approvals_ = snapshot ? std::optional(*snapshot) : std::nullopt;
          DrawHead();
        });
    deliveriesHolder_ = &Hold<urnet::SidecarDeliveriesViewController, Deliveries>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openDeliveriesViewController(api); },
        [this](const Deliveries* snapshot) {
          deliveries_ = snapshot ? std::optional(*snapshot) : std::nullopt;
          DrawHead();
        });
    attached_ = true;
    feed_->Attach([this](const std::string& name) {
      Act([name](const Controller& c) { c.messageAgent(name); });
      composer_.Focus();
    });
  }

  void ShowFeedSample(const FeedSample& sample) {
    approvals_ = sample.approvals;
    deliveries_ = sample.deliveries;
    ShowSample(sample.feed);
  }

  bool FocusRow(const Route& closed) override {
    if (opener_.Return()) return true;
    if (closed.screen != "T8") return ListScreen::FocusRow(closed);
    const std::string row = std::exchange(openedRow_, {});
    return (!row.empty() && list().view().Focus(row)) || strip_.Focus(closed.argument);
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (shown_) {
      // the list and the strip hold the rows
      strip_.Show(shown_->agent_list, shown_->agents);
      shown_->agents.reset();
      shown_->rows.reset();
      composer_.Show(*shown_);
    }
    body_->SetFoot(shown_ && composer_.shows() ? composer_.root() : nullptr);
    page().SetMenu(shown_ ? std::vector<kit::Action>{{.label = Loc("bot_agents_show_all"),
                                                       .run = [this] {
                                                         Act([on = !shown_->show_all](const Controller& c) {
                                                           c.setShowAll(on);
                                                         });
                                                       },
                                                       .checked = shown_->show_all}}
                          : std::vector<kit::Action>{});
    ShowList(snapshot, Head());
    open_ = shown_ ? shown_->open : std::nullopt;
    thread_.Show(root(), context(), open_ ? open_->key : std::string());
  }

 private:
  static ReadWords Words() {
    return {.empty = std::wstring(Loc("bot_agents_feed_empty")),
            .failed = std::wstring(Loc("something_went_wrong")),
            .unavailable = std::wstring(Loc("sidecar_state_unavailable")),
            .notAllowed = std::wstring(Loc("sidecar_state_unavailable"))};
  }

  void DrawHead() { ShowList(nullptr, Head()); }

  // ---- over the feed ----

  std::vector<kit::Item> Head() {
    std::vector<kit::Item> items;
    if (!shown_) return {PartReadItem("read", std::optional<urnet::SidecarReadState>{}, Words())};
    AddWaiting(items);
    // where nothing could be read, the feed's one sentence and its Retry stand for both
    const bool failed = StateOf(shown_->read) == urnet::SidecarReadFailed;
    if (!failed || StateOf(shown_->agents_read) != urnet::SidecarReadFailed) AddAgents(items);
    if (shown_->live_ended) AddSaid(items, "live-ended", Loc("bot_agents_live_unavailable"), kit::Tone::Neutral);
    AddSearch(items);
    items.push_back(PartReadItem("read", shown_->read, Words()));
    return items;
  }

  // What waits for a decision, whole, before anything else.
  void AddWaiting(std::vector<kit::Item>& items) {
    std::vector<WaitingCard> cards;
    if (approvals_) {
      for (const auto& approval : ValuesOf(approvals_->approvals)) {
        // a result that didn't pass its review is decided on its own card, below
        if (approval.review_run_id.empty()) cards.push_back(ApprovalCard(approval, acts_));
      }
    }
    if (deliveries_) {
      for (const auto& delivery : ValuesOf(deliveries_->deliveries)) {
        cards.push_back(DeliveryCard(delivery, acts_, [this, run = delivery.run_id] {
          opener_.Open(run, winrt::to_string(Loc("delivery_review_failed")));
        }));
      }
    }
    waiting_.Show(cards);
    if (approvals_ && approvals_->requests_unread) {
      items.push_back({.key = "requests-unread", .part = kit::Note{Loc("bot_agents_requests_unread")}});
    }
    if (!cards.empty()) {
      items.push_back({.key = "waiting",
                       .part = kit::Custom{.make = [this] { return waiting_.root(); },
                                           .update = [](const kit::FrameworkElement&) {}}});
    }
    // the requests couldn't be read, which is not that there are none
    if (approvals_ && StateOf(approvals_->read) == urnet::SidecarReadFailed) {
      items.push_back(MessageItem(
          "approvals-failed", FactsLine({Loc("settings_pending_approvals"), Loc("something_went_wrong")}),
          kit::Action{.label = Loc("retry"), .run = [this] {
                        acts_.approvals([](const urnet::SidecarAgentApprovalsViewController& c) { c.retry(); });
                      }}));
    }
  }

  // The agents, those that need someone first.
  void AddAgents(std::vector<kit::Item>& items) {
    const Snapshot& now = *shown_;
    const std::string read = StateOf(now.agents_read);
    if (read == urnet::SidecarReadContent || read == urnet::SidecarReadEmpty) {
      // one that the read did not name is counted
      const hstring active = now.active_count == 0
                                 ? Loc("bot_agents_none_active")
                                 : SayCount("bot_agents_active", now.active_count, CountIn(now.active_count));
      const hstring unlisted = 0 < now.unlisted_count ? Signed(L'+', hstring{CountIn(now.unlisted_count)}) : hstring{};
      items.push_back({.key = "agents-count", .part = kit::Note{FactsLine({active, unlisted})}});
      if (!strip_.empty()) {
        items.push_back({.key = "agents",
                         .part = kit::Custom{.make = [this] { return strip_.root(); },
                                             .update = [](const kit::FrameworkElement&) {}}});
      }
    } else {
      items.push_back(PartReadItem("agents-read", now.agents_read, Words()));
    }
    if (now.retired_failed) {
      items.push_back(MessageItem("retired-failed", Loc("something_went_wrong"),
                                  kit::Action{.label = Loc("retry"), .run = [this] { Refresh(); }}));
    }
  }

  void AddSearch(std::vector<kit::Item>& items) {
    const Snapshot& now = *shown_;
    if (kSmallCount < now.item_count) {
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("bot_agents_search"),
                                           .query = winrt::to_hstring(now.query),
                                           .changed = [this](std::string query) {
                                             query_->Set(query);
                                             Act([query](const Controller& c) { c.setQuery(query); });
                                           }}});
      const auto& hosts = ValuesOf(now.hosts);
      if (1 < hosts.size()) {
        kit::Filters filters;
        for (const auto& host : hosts) {
          filters.filters.push_back(
              {host.name, FactsLine({NameText(host.name), hstring{CountIn(host.count)}}), host.name == now.host_name});
        }
        filters.toggled = [this](const std::string& host, bool on) {
          Act([host = on ? host : std::string()](const Controller& c) { c.setHost(host); });
        };
        items.push_back({.key = "hosts", .part = std::move(filters)});
      }
    }
    const bool narrowed = !now.query.empty() || !now.host_name.empty();
    if (HasContent(now) && narrowed && (!now.list || now.list->count == 0)) {
      items.push_back(MessageItem("no-match", Loc("bot_agents_no_match")));
    }
  }

  // ---- the feed ----

  // One thing that happened: who, what, and when. A thread opens whole; anything else
  // opens its agent (T8).
  kit::Row RowOf(const FeedRow& row) {
    kit::Row drawn{.key = row.key,
                   .title = SenderWords(row),
                   .supporting = hstring{WordsOf(row)},
                   .supportingLines = kRowLines,
                   .end = kit::End::Value(AgoText(row.at_millis))};
    if (row.kind == urnet::SidecarFeedKindThread) {
      drawn.press = [this, key = row.key] { Act([key](const Controller& c) { c.openItem(key); }); };
    } else {
      drawn.press = [this, name = row.agent_name, key = row.key] { OpenAgent(name, key); };
    }
    return drawn;
  }

  // Its facts, then its words, then the newest reply to it.
  static std::wstring WordsOf(const FeedRow& row) {
    const hstring host = NameText(row.host_name);
    const hstring unverified = UnverifiedWords(row.verified);
    std::vector<hstring> lines;
    if (row.kind == urnet::SidecarFeedKindStatus) {
      lines.push_back(FactsLine({AgentStateWords(row.state), host, unverified}));
    } else if (row.kind == urnet::SidecarFeedKindSummary) {
      lines.push_back(FactsLine({Loc("bot_agents_summary_tag"), host, unverified}));
    } else if (row.kind == urnet::SidecarFeedKindLaunch) {
      lines.push_back(FactsLine({Say("bot_agents_started_by", InSentence(row.parent_name)), host, unverified}));
    } else {
      lines.push_back(ThreadFacts(row));
    }
    lines.push_back(MessageWords(row.text, row.withheld));
    const auto& replies = ValuesOf(row.replies);
    if (!replies.empty()) {
      const auto& newest = replies.back();
      lines.push_back(SenderWords(newest) + L": " + MessageWords(newest.text, newest.withheld));
    }
    lines.push_back(CountOf("bot_agents_more_replies", row.reply_count - 1));
    std::wstring words;
    for (const hstring& line : lines) {
      if (line.empty()) continue;
      if (!words.empty()) words += L"\n";
      words += line;
    }
    return words;
  }

  void OpenAgent(const std::string& name, const std::string& row) {
    openedRow_ = row;
    context().open({"T8", name});
  }

  const std::shared_ptr<FeedLink> feed_;
  bool attached_ = false;
  std::optional<Snapshot> shown_;  // without its rows
  std::optional<Approvals> approvals_;
  std::optional<Deliveries> deliveries_;
  ControllerHolder<urnet::SidecarAgentApprovalsViewController, Approvals>* approvalsHolder_ = nullptr;
  ControllerHolder<urnet::SidecarDeliveriesViewController, Deliveries>* deliveriesHolder_ = nullptr;
  const RunCardActs acts_{
      .approvals =
          [this](std::function<void(const urnet::SidecarAgentApprovalsViewController&)> act) {
            if (approvalsHolder_) approvalsHolder_->Act(std::move(act));
          },
      .deliveries =
          [this](std::function<void(const urnet::SidecarDeliveriesViewController&)> act) {
            if (deliveriesHolder_) deliveriesHolder_->Act(std::move(act));
          },
      .request = [this](const std::string& text) { request_.Show(root(), context(), RequestSheet(text), [] {}); }};
  const std::shared_ptr<KeptText> query_ = std::make_shared<KeptText>();
  const std::shared_ptr<KeptText> draft_ = std::make_shared<KeptText>();
  // the row whose agent is open
  std::string openedRow_;
  WaitingCards waiting_;
  SheetSlot request_;
  AgentStrip strip_;
  FeedComposer composer_;
  std::optional<FootedBody> body_;
  RunOpener opener_;
  dispatching::DispatcherQueueTimer minute_{nullptr};
  dispatching::DispatcherQueueTimer::Tick_revoker ticked_;
  std::optional<FeedRow> open_;
  // last, so it closes while what it draws still stands
  OneSheet thread_;
};

// ---- previews ------------------------------------------------------------------

int64_t Ago(int64_t minutes) {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  return std::chrono::duration_cast<std::chrono::milliseconds>(now).count() - minutes * 60'000;
}

urnet::SidecarFeedAgent SampleAgent(const char* name, const char* state, const char* host, const char* task) {
  urnet::SidecarFeedAgent agent;
  agent.key = name;
  agent.version = 1;
  agent.state = state;
  agent.host_name = host;
  agent.task = task;
  agent.active = agent.trusted = true;
  return agent;
}

FeedRow SampleItem(const char* id, const char* kind, const char* agent, const char* text, int64_t minutes) {
  FeedRow row;
  row.key = id;
  row.version = 1;
  row.kind = kind;
  row.agent_name = agent;
  row.host_name = "Dana's laptop";
  row.text = text;
  row.at_millis = Ago(minutes);
  row.verified = true;
  return row;
}

FeedSample Sample() {
  FeedSample sample;
  Snapshot& feed = sample.feed;
  feed.version = 1;
  feed.read = SampleRead(urnet::SidecarReadContent);
  feed.agents_read = SampleRead(urnet::SidecarReadContent);
  feed.active_count = 3;
  feed.unlisted_count = 1;
  SampleRows(feed.agent_list, feed.agents,
             urnet::SidecarFeedAgentList{
                 SampleAgent("release-notes", urnet::SidecarAgentStateWaiting, "Workstation", "Write the release notes"),
                 SampleAgent("build1", urnet::SidecarAgentStateWorking, "Dana's laptop", "Fix the login test"),
                 SampleAgent("checker", urnet::SidecarAgentStateWorking, "Dana's laptop", "Review the diff"),
                 SampleAgent("nightly-checks", urnet::SidecarAgentStateBlocked, "Enclave 2", "Run every check")});
  FeedRow thread = SampleItem("t1", urnet::SidecarFeedKindThread, "",
                              "Hold the release until the whole package passes, not only the session tests.", 12);
  thread.person = true;
  thread.to_names = {"build1", "checker"};
  urnet::SidecarFeedReply reply;
  reply.key = "m1";
  reply.agent_name = "build1";
  reply.verified = true;
  reply.text = "Understood. The package has 212 tests; 3 are left.";
  thread.replies = {reply};
  thread.reply_count = 3;
  FeedRow status = SampleItem("s1", urnet::SidecarFeedKindStatus, "nightly-checks", "No Go toolchain in the enclave", 18);
  status.state = urnet::SidecarAgentStateBlocked;
  status.host_name = "Enclave 2";
  FeedRow launch = SampleItem("l1", urnet::SidecarFeedKindLaunch, "checker", "Review the diff of session/refresh.go", 40);
  launch.parent_name = "build1";
  FeedRow outside = SampleItem("w1", urnet::SidecarFeedKindThread, "importer", "", 95);
  outside.withheld = true;
  outside.verified = false;
  std::vector<FeedRow> rows{
      SampleItem("y1", urnet::SidecarFeedKindSummary, "build1",
                 "The refresh compares wall-clock time. I replaced it with the monotonic clock and every test of the package "
                 "passes; the integration tests are next.",
                 4),
      thread, status, launch, outside};
  feed.item_count = static_cast<int64_t>(rows.size());
  SampleRows(feed.list, feed.rows, urnet::SidecarFeedRowList(std::move(rows)));
  return sample;
}

FeedSample SampleApproval() {
  FeedSample sample = Sample();
  urnet::SidecarAgentApproval approval;
  approval.key = "p1";
  approval.version = 1;
  approval.agent_id = "a1";
  approval.run_id = "r1";
  approval.tainted = true;
  approval.detail.emplace();
  approval.detail->key = approval.key;
  approval.detail->text = "git push origin fix-login\n\nTo the repository server, branch fix-login, 3 commits";
  approval.detail->can_approve = approval.detail->can_deny = approval.detail->offers_approve = true;
  Approvals approvals;
  approvals.version = 1;
  approvals.read = SampleRead(urnet::SidecarReadContent);
  approvals.approvals = {approval};
  approvals.waiting_count = approvals.decidable_count = 1;
  sample.approvals = approvals;
  return sample;
}

// A teammate asks for tasks on a session of the person.
FeedSample SampleSessionRequest() {
  FeedSample sample = SampleApproval();
  urnet::SidecarAgentApproval& approval = sample.approvals->approvals->front();
  approval.agent_id.clear();
  approval.run_id.clear();
  approval.tainted = false;
  urnet::SidecarApprovalDetail& detail = *approval.detail;
  detail.text.clear();
  detail.kind_id = detail.action_id = urnet::SidecarApprovalKindAgentRequest;
  detail.device_name = "render-server";
  urnet::SidecarApprovalAgent wants;
  wants.person_name = "sam@northwind.example";
  wants.device_name = detail.device_name;
  wants.agent_name = "release-notes";
  wants.level_id = urnet::SidecarAgentLevelPrompt;
  wants.limit_text = "$10";
  wants.until_millis = 1'798'300'000'000;
  wants.reason = "I wait for the notes.";
  wants.replaces = true;
  wants.replaces_until_millis = 1'798'200'000'000;
  detail.agent = wants;
  return sample;
}

FeedSample SampleMention() {
  FeedSample sample = Sample();
  Snapshot& feed = sample.feed;
  feed.draft = "@bu";
  feed.draft_version = 1;
  feed.draft_cursor = 3;
  feed.mentioning = true;
  feed.mentions = {SampleAgent("build1", urnet::SidecarAgentStateWorking, "Dana's laptop", "Fix the login test"),
                   SampleAgent("build2", urnet::SidecarAgentStateOffline, "Workstation", "Build the installer")};
  feed.mention_all = true;
  feed.recipients = urnet::SidecarFeedRecipients{urnet::SidecarFeedToUnknown, urnet::StringList{"bu"}};
  feed.send_outcome = urnet::SidecarFeedSendUnsure;
  return sample;
}

FeedSample SampleMany() {
  FeedSample sample = Sample();
  Snapshot& feed = sample.feed;
  feed.item_count = 640;
  feed.hosts = {{"Dana's laptop", 512}, {"Workstation", 103}, {"Enclave 2", 25}};
  std::vector<FeedRow> rows;
  for (int i = 0; i < 200; ++i) {
    const std::string key = "n" + std::to_string(i);
    rows.push_back(SampleItem(key.c_str(), urnet::SidecarFeedKindSummary, i % 3 == 0 ? "build1" : "checker",
                              "Read another part of the package and noted what it leaves open.", i * 7));
  }
  SampleRows(feed.list, feed.rows, urnet::SidecarFeedRowList(std::move(rows)));
  feed.list->has_older = true;
  return sample;
}

FeedSample SampleState(const char* state) {
  FeedSample sample;
  sample.feed.version = 1;
  sample.feed.read = SampleRead(state, "none", state == std::string_view(urnet::SidecarReadFailed));
  sample.feed.agents_read = SampleRead(state, "none", state == std::string_view(urnet::SidecarReadFailed));
  return sample;
}

Areas::Factory MakesFeedSample(FeedSample sample) {
  return [sample = std::move(sample)](const ScreenContext& context) {
    auto screen = std::make_shared<FeedScreen>(context, std::make_shared<RunLink>(), std::make_shared<FeedLink>());
    screen->ShowFeedSample(sample);
    return screen;
  };
}

}  // namespace

void AddFeed(Areas& areas, std::shared_ptr<RunLink> link, std::shared_ptr<FeedLink> feed) {
  areas.AddScreen("T5", [link, feed](const ScreenContext& context) {
    auto screen = std::make_shared<FeedScreen>(context, link, feed);
    screen->OpenControllers();
    return screen;
  });
  const auto add = [&areas](const char* name, const FeedSample& sample) {
    // the screen itself, as a narrow window shows it
    // where the app has it: beside the run, or over it where there is no room
    areas.AddPreview(name, {.section = Section::Bot,
                            .side = MakesFeedSample(sample),
                            .open = std::string(InfoFor(Section::Bot).side)});
  };
  add("bot.agents", Sample());
  add("bot.agents-approval", SampleApproval());
  add("bot.agents-session-request", SampleSessionRequest());
  add("bot.agents-mention", SampleMention());
  add("bot.agents-many", SampleMany());
  add("bot.agents-empty", SampleState(urnet::SidecarReadEmpty));
  add("bot.agents-failed", SampleState(urnet::SidecarReadFailed));
  FeedSample offline = Sample();
  offline.feed.read = SampleRead(urnet::SidecarReadContent, "offline");
  offline.feed.live_ended = true;
  add("bot.agents-offline", offline);
}

void AddBotPreview(Areas& areas, const char* name, Areas::Factory run, Areas::Factory detail) {
  areas.AddPreview(name, {.section = Section::Bot,
                          .first = std::move(run),
                          .detail = std::move(detail),
                          .side = MakesFeedSample(Sample())});
}

}  // namespace urnw::sidecar::bot
