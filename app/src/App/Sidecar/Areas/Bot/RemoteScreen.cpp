// See RemoteScreen.h.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/RemoteScreen.h"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Composer.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/RunActs.h"
#include "Sidecar/Areas/Bot/RunCards.h"
#include "Sidecar/Areas/Bot/RunSamples.h"
#include "Sidecar/Areas/Bot/RunSheets.h"
#include "Sidecar/Areas/Bot/ThreadList.h"
#include "Sidecar/Areas/Settings/HiddenTexts.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Links.h"

namespace urnw::sidecar::bot {

namespace controls = winrt::Microsoft::UI::Xaml::Controls;

hstring ThreadLinkWords(const std::string& errorId, const std::string& device) {
  const std::wstring name = InSentence(DeviceName(device));
  if (errorId == urnet::SidecarThreadLinkOlder) return Say("sidecar_thread_link_older", name);
  if (errorId == urnet::SidecarThreadLinkNotAnswering) return Say("sidecar_thread_link_not_answering", name);
  if (errorId == urnet::SidecarThreadLinkStopped) return Say("sidecar_thread_link_stopped", name);
  if (errorId == urnet::SidecarThreadLinkStoppedCredit) return Say("sidecar_thread_link_stopped_credit", name);
  // nobody here knows why there is a hold
  if (errorId == urnet::SidecarThreadLinkStoppedHold) return Loc("compute_hold");
  if (errorId == urnet::SidecarThreadLinkDenied) return Say("sidecar_thread_link_denied", name);
  if (errorId == urnet::SidecarThreadLinkSessionEnded) return Say("sidecar_thread_link_ended", name);
  return DeniedWords(errorId);
}

namespace {

using Controller = urnet::SidecarSessionThreadViewController;
using Snapshot = urnet::SidecarThreadSnapshot;

constexpr const char* kRoute = "session";

bool HasWords(const std::string& text) { return text.find_first_not_of(" \t\r\n") != std::string::npos; }

class RemoteScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit RemoteScreen(const ScreenContext& context)
      : ControllerScreen(context, {}),
        session_(RemoteSessionOf(context.route)),
        thread_(Loc("bot_sessions_title"),
                {.loadOlder = [this] { Act([](const Controller& c) { c.loadOlder(); }); },
                 .loadNewer = [this] { Act([](const Controller& c) { c.loadNewer(); }); },
                 .atNewest =
                     [this](bool at) {
                       if (!at) Know();
                       Act([at](const Controller& c) { c.setAtNewest(at); });
                     },
                 .goToNewest = [this] { Act([](const Controller& c) { c.goToNewest(); }); }},
                // the plan, the files and what was left open are where the session is
                {.device = session_.harnessName,
                 .link = OpenLink,
                 .output = [this](const std::string& key) { ReadOutput(key, 0); },
                 .jobStop =
                     [this](const std::string& jobId) {
                       if (shown_ && IsStoppingJob(shown_->acts, jobId)) return ThreadLinks::JobStop::Asked;
                       return Can().stop_job ? ThreadLinks::JobStop::Offered : ThreadLinks::JobStop::No;
                     },
                 .stopJob =
                     [this](const std::string& jobId) {
                       Act([jobId](const Controller& c) { c.stopJob(jobId); });
                     },
                 .review = [this](const std::string& entryIds) { hidden_.Open(entryIds); }}),
        composer_(L"session-message", {.edited = [this](std::string) { DrawComposer(); }, .send = [this] { Send(); }}),
        talk_(page().root(), thread_.root(), composer_.root(), {}),
        output_([this](const std::string&) {
                  return OutputSheet(*shown_->output, [this, key = shown_->output->key](int64_t offset) {
                    ReadOutput(key, offset);
                  });
                },
                [this](const std::string&) { Act([](const Controller& c) { c.closeOutput(); }); }),
        hidden_(
            root(), context,
            [this](auto open, auto draw) -> settings::HiddenTextsSheet::Holder& {
              return Hold<settings::HiddenTexts, settings::HiddenTextsSnapshot>(std::move(open), std::move(draw));
            },
            [this](kit::Question question) { return Ask(std::move(question)); },
            [this] { Act([](const Controller& c) { c.refresh(); }); }) {
    SetTitle(SessionName(session_.label, session_.runId));
    page().SetAction(kit::Action{.label = Loc("bot_sessions_leave"), .run = context.back});
    holder_ = kit::MakeText(L"KitDetailTextStyle");
    SetWords(holder_, Say("bot_sessions_join_holder", InSentence(DeviceName(session_.harnessName))));
    talk_.AddOver(holder_);
    // in the place a run's plan has: that stays where the session is
    plan_ = kit::MakeText(L"KitDetailTextStyle");
    talk_.AddOver(plan_);
    SetBody(talk_.root());
    DrawComposer();
  }

  void OpenController() {
    Open([session = session_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openHarnessThreadViewController(api, session.harnessKey, session.agentId, session.runId);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (!snapshot) {
      SetWords(plan_, {});
      // of another person, or of none
      if (std::exchange(shown_, std::nullopt)) {
        composer_.SetText({});
        returnedCount_ = 0;
        dialogTexts_.clear();
        fields_ = {};
      }
      thread_.Clear();
      thread_.ShowHead({ReadItem(nullptr, {})});
      talk_.ShowWaiting({});
      talk_.ShowFoot({});
      output_.Show(root(), context(), {});
      DrawComposer();
      return;
    }
    const bool couldStop = Can().stop_job;
    const std::vector<std::string> stopping = shown_ ? StoppingJobs(shown_->acts) : std::vector<std::string>();
    shown_ = *snapshot;
    // after it, since its rows ask what stops their jobs
    thread_.Show(snapshot->list, snapshot->rows, snapshot->texts);
    if (couldStop != Can().stop_job || stopping != StoppingJobs(shown_->acts)) thread_.Redraw();
    // the list holds these
    shown_->rows.reset();
    shown_->texts.reset();
    const int64_t sent = Told().sent_count;
    // what was typed since stays
    if (sentCount_ < sent && composer_.Text() == sentText_) composer_.SetText({});
    sentCount_ = sent;
    // a message that came back goes over what was written since
    const int64_t returned = shown_->acts ? shown_->acts->returned_count : 0;
    if (std::exchange(returnedCount_, returned) < returned) {
      composer_.SetText(urnet::sidecarReturnedDraft(shown_->acts->returned_text, composer_.Text()));
      composer_.Focus();
    }
    SetWords(plan_, shown_->follow != urnet::SidecarThreadLive ? hstring{}
                    : session_.harnessName.empty()
                        ? Loc("bot_work_on_other_device")
                        : Say("bot_work_on_device", InSentence(session_.harnessName)));
    DrawHead();
    DrawWaiting();
    DrawFoot();
    DrawComposer();
    output_.Show(root(), context(), shown_->output ? "output" : "");
  }

 private:
  void ReadOutput(const std::string& key, int64_t offset) {
    Act([key, offset](const Controller& c) { c.readOutput(key, offset); });
  }

  urnet::SidecarThreadCan Can() const {
    return shown_ && shown_->can ? *shown_->can : urnet::SidecarThreadCan{};
  }
  urnet::SidecarThreadTold Told() const {
    return shown_ && shown_->told ? *shown_->told : urnet::SidecarThreadTold{};
  }
  // Nothing goes again by itself: one that may have arrived shows in the thread if it did.
  static bool IsUnsure(const urnet::SidecarThreadTold& told) {
    return told.failed_id == urnet::SidecarThreadTellUnsure;
  }

  // The sentence for `errorId` with what the person can do about it.
  std::optional<kit::Item> LinkItem(const char* id, const std::string& errorId) {
    const hstring words = ThreadLinkWords(errorId, session_.harnessName);
    if (words.empty()) return {};
    std::optional<kit::Action> action;
    if (errorId == urnet::SidecarThreadLinkOlder || errorId == urnet::SidecarThreadLinkNotAnswering) {
      action = kit::Action{.label = Loc("retry"), .run = [this] { Refresh(); }};
    } else if (errorId == urnet::SidecarThreadLinkStoppedCredit) {
      action = kit::Action{.label = Loc("compute_add_credit"), .run = [this] { context().open({"T7", ""}); }};
    }
    return MessageItem(id, words, std::move(action));
  }

  void DrawHead() {
    std::vector<kit::Item> items;
    // Where nothing of it is held here, why it can't be read is the page.
    const bool isAway = shown_->read && shown_->read->state == "unavailable";
    std::optional<kit::Item> away = isAway ? LinkItem("away", shown_->read->error_id) : std::nullopt;
    items.push_back(away ? std::move(*away)
                         : ReadItem(&*shown_, {.empty = std::wstring(Loc("bot_sessions_history_unavailable")),
                                               .failed = std::wstring(Loc("bot_sessions_history_unavailable")),
                                               .unavailable = std::wstring(Loc("bot_sessions_history_unavailable"))}));
    if (shown_->older_unavailable) {
      items.push_back({.key = "trimmed", .part = kit::Note{Loc("bot_run_trimmed")}});
    } else if (shown_->incomplete) {
      items.push_back({.key = "incomplete", .part = kit::Note{Loc("bot_run_incomplete")}});
    }
    for (const auto& one : ValuesOf(shown_->not_checked)) {
      items.push_back({.key = "not-checked-" + one.device_id,
                       .part = kit::Note{Say("thread_not_checked", InSentence(one.device_name))}});
    }
    thread_.ShowHead(std::move(items));
  }

  // What waits on the person there: a question they can answer from here, or where they can.
  void DrawWaiting() {
    std::vector<WaitingCard> cards;
    const urnet::SidecarThreadTold told = Told();
    for (const urnet::SidecarThreadRow& row : ValuesOf(shown_->waiting)) {
      if (row.approval) {
        cards.push_back(ApprovalElsewhereCard(row.key, *row.approval));
        continue;
      }
      if (!row.request || row.request->closed) continue;
      const std::string& id = row.request->request_id;
      const bool isFailed = told.failed == urnet::SidecarThreadToldAnswer && told.request_id == id;
      DialogState state{.idle = told.answering_id.empty(),
                        .sending = told.answering_id == id,
                        .text = dialogTexts_[id],
                        .edited = [this](const std::string& request, const std::string& text) {
                          std::string& typed = dialogTexts_[request];
                          const bool isOther = HasWords(typed) != HasWords(text);
                          typed = text;
                          if (isOther && shown_) DrawWaiting();
                        },
                        .tiers = [this] { context().open({"T86", ""}); }};
      if (isFailed) state.problem = IsUnsure(told) ? Loc("connected_apps_unconfirmed") : NotTakenWords({});
      // an answer that may have arrived isn't given twice
      if (Can().answer && !(isFailed && IsUnsure(told))) {
        state.answer = [this](const std::string& request, const std::string& json) {
          Act([request, json](const Controller& c) { c.answerDialog(request, json); });
        };
      }
      cards.push_back(DialogCard(row, state, fields_));
    }
    talk_.ShowWaiting(cards);
  }

  void DrawFoot() {
    std::vector<kit::Item> items;
    const std::string& errorId = shown_->link_error_id;
    // said once: over the rows where there are none
    if (HasContent(*shown_)) {
      if (std::optional<kit::Item> link = LinkItem("link", errorId)) {
        items.push_back(std::move(*link));
      } else if (shown_->follow == urnet::SidecarThreadEnded) {
        items.push_back(MessageItem("link", Loc("bot_agents_live_unavailable")));
      } else if (shown_->follow == urnet::SidecarThreadReconnecting) {
        items.push_back({.key = "offline", .part = kit::Note{Loc("sidecar_state_offline")}});
      }
    }
    int number = 0;
    // a device that can't give one back has them in these lists alone
    const bool oneByOne = !ValuesOf(shown_->queued).empty();
    for (const auto* waits : {&shown_->steering, &shown_->follow_up}) {
      if (oneByOne) break;
      for (const std::string& text : ValuesOf(*waits)) {
        items.push_back(LineItem("waits-" + std::to_string(++number), Say("bot_run_waiting_to_go", InSentence(text))));
      }
    }
    AddQueued(items, shown_->queued, shown_->acts,
              Can().take_back ? std::function<void(const std::string&)>([this](const std::string& messageId) {
                Act([messageId](const Controller& c) { c.takeBack(messageId); });
              })
                              : nullptr);
    AddRunActFailed(items, shown_->acts);
    const urnet::SidecarThreadTold told = Told();
    if (told.failed == urnet::SidecarThreadToldSay) {
      AddSaid(items, "say-failed", IsUnsure(told) ? Loc("bot_agents_send_unsure") : Loc("bot_run_send_failed"),
              kit::Tone::Danger);
    } else if (told.failed == urnet::SidecarThreadToldStop && shown_->running) {
      // of an agent that stopped there is nothing to say
      AddSaid(items, "stop-failed", IsUnsure(told) ? Loc("bot_session_stop_unsure") : Loc("something_went_wrong"),
              kit::Tone::Danger);
    }
    // what can be done from here, until the person did it once: they wrote, or read back
    if (Can().prompt && !Can().steer && told.sent_count <= 0 && !known_) {
      items.push_back({.key = "scope", .part = kit::Note{Loc("bot_sessions_join_scope")}});
    }
    if (shown_->files_elsewhere) {
      items.push_back({.key = "files",
                       .part = kit::Note{session_.harnessName.empty()
                                             ? Loc("bot_session_files_elsewhere_unnamed")
                                             : Say("bot_session_files_elsewhere", InSentence(session_.harnessName))}});
    }
    talk_.ShowFoot(std::move(items));
  }
  void Know() {
    if (!std::exchange(known_, true) && shown_) DrawFoot();
  }

  // Under a run at work a message steers it, and the menu has one wait or ends the turn.
  // A session that only takes prompts keeps them until its agent is free.
  bool Steers() const { return shown_ && shown_->running && Can().steer; }
  bool TakesMessage() const { return Can().prompt || Steers(); }
  bool CanSend() const { return TakesMessage() && !Told().sending && HasWords(composer_.Text()); }

  void DrawComposer() {
    const bool takes = TakesMessage();
    // what was typed before the link went stays to be read and copied
    talk_.ShowComposer(takes || HasWords(composer_.Text()));
    const urnet::SidecarThreadTold told = Told();
    Composer::State state{.name = Say("bot_run_reply_to", InSentence(SessionName(session_.label, session_.runId))),
                          .sendName = Steers() ? Loc("bot_run_steer") : Loc("send"),
                          .canSend = CanSend(),
                          .sending = told.sending,
                          .off = !takes,
                          .moreName = Loc("more_options")};
    if (Steers()) {
      state.more.push_back({.label = Loc("bot_run_queue"),
                            .run = [this] { Tell(urnet::SidecarThreadSayFollowUp); },
                            .enabled = CanSend()});
    }
    if (shown_ && shown_->running && Can().stop) {
      state.more.push_back({.label = Loc("bot_run_stop"),
                            .run = [this] { Act([](const Controller& c) { c.stopTurn(); }); },
                            .danger = true,
                            .enabled = !told.stopping});
    }
    composer_.Show(std::move(state));
  }
  void Send() { Tell(Steers() ? urnet::SidecarThreadSaySteer : urnet::SidecarThreadSayPrompt); }
  void Tell(const char* how) {
    if (!CanSend()) return;
    sentText_ = composer_.Text();
    Act([how, text = sentText_](const Controller& c) { c.say(how, text); });
  }

  const RemoteSession session_;
  std::optional<Snapshot> shown_;  // without its rows and their texts
  int64_t sentCount_ = 0;
  int64_t returnedCount_ = 0;
  // the text that went last, as it was typed
  std::string sentText_;
  // what is typed in each question, by its id
  std::map<std::string, std::string> dialogTexts_;
  TypedFields fields_;
  // what can be done from here was read
  bool known_ = false;
  controls::TextBlock holder_{nullptr};
  controls::TextBlock plan_{nullptr};
  ThreadList thread_;
  Composer composer_;
  Conversation talk_;
  OneSheet output_;
  settings::HiddenTextsSheet hidden_;
};

// ---- previews ------------------------------------------------------------------

Snapshot SampleAway(const char* errorId) {
  Snapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead("unavailable");
  snapshot.read->error_id = snapshot.link_error_id = errorId;
  snapshot.follow = urnet::SidecarThreadEnded;
  return snapshot;
}

}  // namespace

RemoteSession RemoteSessionOf(const Route& route) {
  if (route.screen != kRoute) return {};
  std::vector<std::string> ids = IdsOf(route.argument);
  ids.resize(5);
  return {ids[0], ids[1], ids[2], ids[3], ids[4]};
}

Route RouteOf(const RemoteSession& session) {
  // a name is other people's text, and a line's end parts the argument
  const auto inLine = [](std::string text) {
    std::replace(text.begin(), text.end(), '\n', ' ');
    return text;
  };
  return {kRoute, ArgumentOf({session.harnessKey, session.agentId, session.runId, inLine(session.harnessName),
                              inLine(session.label)})};
}

void AddRemoteSession(Areas& areas) {
  areas.AddScreen(kRoute, [](const ScreenContext& context) {
    auto screen = std::make_shared<RemoteScreen>(context);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    AddBotPreview(areas, name, {}, [sample](const ScreenContext& context) {
      ScreenContext named = context;
      named.route = RouteOf({"device:d2", "a4", "run-release-notes", "Dana's laptop", "release-notes"});
      auto screen = std::make_shared<RemoteScreen>(named);
      screen->ShowSample(sample);
      return screen;
    });
  };
  Snapshot asks = SampleThread(true);
  asks.can = urnet::SidecarThreadCan{true, true, true, true};
  add("bot.session", asks);
  // its jobs can be stopped from here, and a message taken back
  Snapshot jobs = SampleJobs();
  jobs.can = urnet::SidecarThreadCan{true, true, true, true, true, true};
  add("bot.session-jobs", jobs);
  // another device's own session takes a prompt alone
  Snapshot unsure = SampleThread(false);
  unsure.can = urnet::SidecarThreadCan{.prompt = true};
  unsure.files_elsewhere = true;
  add("bot.session-joined", unsure);
  unsure.told = urnet::SidecarThreadTold{.failed = urnet::SidecarThreadToldSay,
                                         .failed_id = urnet::SidecarThreadTellUnsure};
  add("bot.session-unsure", unsure);
  Snapshot stopping = SampleThread(false);
  stopping.running = true;
  stopping.can = urnet::SidecarThreadCan{true, true, true, true};
  stopping.told = urnet::SidecarThreadTold{.failed = urnet::SidecarThreadToldStop,
                                           .failed_id = urnet::SidecarThreadTellUnsure};
  add("bot.session-stop-unsure", stopping);
  Snapshot stopped = SampleThread(false);
  stopped.follow = urnet::SidecarThreadEnded;
  stopped.link_error_id = urnet::SidecarThreadLinkStoppedCredit;
  add("bot.session-stopped", stopped);
  add("bot.session-older", SampleAway(urnet::SidecarThreadLinkOlder));
  add("bot.session-denied", SampleAway(urnet::SidecarThreadLinkDenied));
}

}  // namespace urnw::sidecar::bot
