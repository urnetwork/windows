// See RemoteScreen.h.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/RemoteScreen.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/RunCards.h"
#include "Sidecar/Areas/Bot/RunSamples.h"
#include "Sidecar/Areas/Bot/RunSheets.h"
#include "Sidecar/Areas/Bot/ThreadList.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace controls = winrt::Microsoft::UI::Xaml::Controls;

namespace {

using Controller = urnet::SidecarSessionThreadViewController;
using Snapshot = urnet::SidecarThreadSnapshot;

constexpr const char* kRoute = "session";

RemoteSession SessionOf(const Route& route) {
  std::vector<std::string> ids = IdsOf(route.argument);
  ids.resize(5);
  return {ids[0], ids[1], ids[2], ids[3], ids[4]};
}

// Why the other side can't be followed, by its name. "" for none.
hstring LinkWords(const std::string& errorId, const std::string& harnessName) {
  const std::wstring name = InSentence(DeviceName(harnessName));
  if (errorId == urnet::SidecarThreadLinkOlder) return Say("sidecar_thread_link_older", name);
  if (errorId == urnet::SidecarThreadLinkNotAnswering) return Say("sidecar_thread_link_not_answering", name);
  if (errorId == urnet::SidecarThreadLinkStopped) return Say("sidecar_thread_link_stopped", name);
  if (errorId == urnet::SidecarThreadLinkStoppedCredit) return Say("sidecar_thread_link_stopped_credit", name);
  if (errorId == urnet::SidecarThreadLinkDenied) return Say("sidecar_thread_link_denied", name);
  if (errorId == urnet::SidecarThreadLinkSessionEnded) return Say("sidecar_thread_link_ended", name);
  return DeniedWords(errorId);
}

class RemoteScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit RemoteScreen(const ScreenContext& context)
      : ControllerScreen(context, {}),
        session_(SessionOf(context.route)),
        thread_(Loc("bot_sessions_title"),
                {.loadOlder = [this] { Act([](const Controller& c) { c.loadOlder(); }); },
                 .loadNewer = [this] { Act([](const Controller& c) { c.loadNewer(); }); },
                 .atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewest(at); }); },
                 .goToNewest = [this] { Act([](const Controller& c) { c.goToNewest(); }); }},
                // the plan, the files and what was left open are where the session is
                {.link = OpenLink,
                 .output = [this](const std::string& key) { ReadOutput(key, 0); }}),
        talk_(page().root(), thread_.root(), controls::Border{}, {}),
        output_([this](const std::string&) {
                  return OutputSheet(*shown_->output, [this, key = shown_->output->key](int64_t offset) {
                    ReadOutput(key, offset);
                  });
                },
                [this](const std::string&) { Act([](const Controller& c) { c.closeOutput(); }); }) {
    SetTitle(SessionName(session_.label, session_.runId));
    page().SetAction(kit::Action{.label = Loc("bot_sessions_leave"), .run = context.back});
    holder_ = kit::MakeText(L"KitDetailTextStyle");
    SetWords(holder_, Say("bot_sessions_join_holder", InSentence(DeviceName(session_.harnessName))));
    talk_.AddOver(holder_);
    talk_.ShowComposer(false);
    SetBody(talk_.root());
  }

  void OpenController() {
    Open([session = session_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openHarnessThreadViewController(api, session.harnessKey, session.agentId, session.runId);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (!snapshot) {
      shown_.reset();
      thread_.Clear();
      thread_.ShowHead({ReadItem(nullptr, {})});
      talk_.ShowWaiting({});
      talk_.ShowFoot({});
      output_.Show(root(), context(), {});
      return;
    }
    thread_.Show(snapshot->list, snapshot->rows, snapshot->texts);
    shown_ = *snapshot;
    // the list holds these
    shown_->rows.reset();
    shown_->texts.reset();
    DrawHead();
    DrawWaiting();
    DrawFoot();
    output_.Show(root(), context(), shown_->output ? "output" : "");
  }

 private:
  void ReadOutput(const std::string& key, int64_t offset) {
    Act([key, offset](const Controller& c) { c.readOutput(key, offset); });
  }

  // The sentence for `errorId` with what the person can do about it.
  std::optional<kit::Item> LinkItem(const char* id, const std::string& errorId) {
    const hstring words = LinkWords(errorId, session_.harnessName);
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
    thread_.ShowHead(std::move(items));
  }

  // What waits on the person there, with where it can be answered.
  void DrawWaiting() {
    std::vector<WaitingCard> cards;
    for (const urnet::SidecarThreadRow& row : ValuesOf(shown_->waiting)) {
      if (row.approval) {
        cards.push_back(ApprovalElsewhereCard(row.key, *row.approval));
      } else if (row.request && !row.request->closed) {
        cards.push_back(RequestElsewhereCard(row.key, *row.request));
      }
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
    for (const auto* waits : {&shown_->steering, &shown_->follow_up}) {
      for (const std::string& text : ValuesOf(*waits)) {
        items.push_back(LineItem("waits-" + std::to_string(++number), Say("bot_run_waiting_to_go", InSentence(text))));
      }
    }
    talk_.ShowFoot(std::move(items));
  }

  const RemoteSession session_;
  std::optional<Snapshot> shown_;  // without its rows and their texts
  controls::TextBlock holder_{nullptr};
  ThreadList thread_;
  Conversation talk_;
  OneSheet output_;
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
  add("bot.session", SampleThread(true));
  Snapshot stopped = SampleThread(false);
  stopped.follow = urnet::SidecarThreadEnded;
  stopped.link_error_id = urnet::SidecarThreadLinkStoppedCredit;
  add("bot.session-stopped", stopped);
  add("bot.session-older", SampleAway(urnet::SidecarThreadLinkOlder));
  add("bot.session-denied", SampleAway(urnet::SidecarThreadLinkDenied));
}

}  // namespace urnw::sidecar::bot
