// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/AttachedScreen.h"

#include <atomic>
#include <memory>
#include <optional>
#include <utility>

#include "Sidecar/Areas/Bot/AttachedParts.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Composer.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/TextCard.h"

namespace urnw::sidecar::bot {

namespace controls = winrt::Microsoft::UI::Xaml::Controls;

namespace {

using Controller = urnet::SidecarAttachedRunsViewController;
using Snapshot = urnet::SidecarAttachedRunsSnapshot;
using Run = urnet::SidecarAttachedRun;

// One run whole, in the body of a page. The words for it stand at its foot, with what
// ends it: only what the run's fields allow.
class RunPage {
 public:
  RunPage(std::string key, AsksAttached ask)
      : key_(std::move(key)),
        ask_(std::move(ask)),
        composer_(L"steer", {.edited = [this](std::string) { ShowComposer(); }, .send = [this] { Steer(); }}),
        body_(parts_->root()) {
    foot_.Spacing(kTight);
    foot_.MaxWidth(kReadableWidth);
    foot_.Children().Append(composer_.root());
    foot_.Children().Append(acts_->root());
  }
  RunPage(const RunPage&) = delete;
  RunPage& operator=(const RunPage&) = delete;

  const std::string& key() const { return key_; }
  kit::FrameworkElement root() const { return body_.root(); }

  void Show(const Run& run) {
    run_ = run;
    ShowParts();
    ShowFoot();
  }

 private:
  bool Ended() const {
    return run_.state == urnet::SidecarAttachedFinished || run_.state == urnet::SidecarAttachedFailed ||
           run_.state == urnet::SidecarAttachedStopped;
  }

  void ShowParts() {
    std::vector<kit::Item> items;
    if (AsksHere(run_)) {
      items.push_back({.key = "prompt-" + run_.prompt->id,
                       .part = kit::Attention{.title = PromptTitle(run_),
                                              .command = NameText(run_.prompt->text),
                                              .actions = PromptActions(run_, ask_),
                                              .equal = true}});
      AddSaid(items, "prompt-failed", PromptFailure(run_), kit::Tone::Danger);
    }
    items.push_back(TextCard("task", {NameText(run_.task)}));
    kit::Facts facts;
    const auto fact = [&facts](const hstring& label, const hstring& value) {
      if (!value.empty()) facts.facts.push_back({label, value});
    };
    fact(Loc("bot_agent_status"), FactsLine({AttachedStateWords(run_), Ended() ? hstring{} : NameText(run_.tool)}));
    fact(Loc("bot_wait_holds_session"), FactsLine({NameText(run_.session), NameText(run_.project)}));
    fact(Loc("bot_agent_model"), FactsLine({NameText(run_.model), NameText(run_.effort)}));
    fact(Loc("claim_sent"), 0 < run_.sent_millis ? AgoText(run_.sent_millis) : hstring{});
    items.push_back({.key = "facts", .part = std::move(facts)});
    AddNotes(items);
    const std::string& words = Ended() ? run_.result : run_.last_words;
    if (!words.empty()) {
      // another program's text: none of its links is made one
      AddSaid(items, "untrusted", Loc("bot_run_untrusted_text"), kit::Tone::Caution);
      items.push_back(TextCard(Ended() ? "result" : "words", {NameText(words)}));
    }
    parts_->Show(std::move(items));
  }

  // Why it waits or ended as it did, and what can't be done from here.
  void AddNotes(std::vector<kit::Item>& items) const {
    const auto note = [&items](const char* row, const hstring& text) {
      if (!text.empty()) items.push_back({.key = row, .part = kit::Note{text}});
    };
    const bool ended = Ended();
    if (run_.state == urnet::SidecarAttachedQueued && 0 < run_.position) {
      note("position", Say("attached_position", CountIn(run_.position)));
    }
    if (run_.away) note("away", Say("attached_away", InSentence(run_.device)));
    if (run_.after_turn && !ended) note("after-turn", Loc("attached_turn"));
    note("reason", NameText(run_.reason_text));
    note("stopped", NameText(run_.stop_reason));
    if (run_.prompt) {
      const std::string& state = run_.prompt->state;
      if (state == urnet::SidecarAttachedPromptAnswered) note("prompt", Loc("bot_run_request_answered"));
      if (state == urnet::SidecarAttachedPromptElsewhere) note("prompt", Loc("bot_run_request_elsewhere"));
      if (state == urnet::SidecarAttachedPromptThere) {
        note("prompt", Say("attached_wait", InSentence(run_.prompt->device)));
      }
    }
    const bool saidByPrompt = AsksHere(run_) && !PromptFailure(run_).empty();
    if (!run_.failed_reason.empty() && !saidByPrompt) {
      AddSaid(items, "failed", AttachedFailureWords(run_.failed_reason), kit::Tone::Danger);
    }
    if (!ended && !run_.can_stop && run_.sending.empty() && run_.failed_reason.empty()) {
      note("no-stop", Loc("attached_no_stop"));
    }
  }

  void ShowFoot() {
    const bool ended = Ended();
    const bool steers = !ended && !run_.steer.empty();
    SetShown(composer_.root(), steers);
    // what wasn't taken comes back into the field, before what was typed since
    if (std::exchange(unsent_, run_.unsent_text) != run_.unsent_text && !run_.unsent_text.empty()) {
      const std::string typed = composer_.Text();
      composer_.SetText(typed.empty() || typed == run_.unsent_text ? run_.unsent_text
                                                                   : run_.unsent_text + "\n" + typed);
    }
    if (steers) ShowComposer();

    const bool idle = run_.sending.empty();
    std::vector<kit::Action> acts;
    if (!ended && !run_.switch_to.empty()) {
      acts.push_back({.label = run_.switch_to == urnet::SidecarAttachedQueue ? Loc("attached_switch_queue")
                                                                              : Loc("attached_switch_now"),
                      .run =
                          [ask = ask_, key = key_, to = run_.switch_to] {
                            ask([key, to](const Controller& c) { c.switchTo(key, to); });
                          },
                      .enabled = idle,
                      .busy = run_.sending == urnet::SidecarAttachedActSwitch});
    }
    const bool stopping = run_.sending == urnet::SidecarAttachedActStop;
    if (!ended && (run_.can_stop || stopping)) {
      acts.push_back({.label = run_.state == urnet::SidecarAttachedQueued ? Loc("attached_withdraw")
                                                                          : Loc("bot_run_stop"),
                      .run = [ask = ask_, key = key_] { ask([key](const Controller& c) { c.stopRun(key); }); },
                      .danger = true,
                      .enabled = idle,
                      .busy = stopping});
    }
    const bool has = !acts.empty();
    SetShown(acts_->root(), has);
    acts_->Show(has ? std::vector<kit::Item>{{.key = "acts", .part = kit::Actions{std::move(acts)}}}
                    : std::vector<kit::Item>{});
    body_.SetFoot(steers || has ? kit::FrameworkElement{foot_} : kit::FrameworkElement{nullptr});
  }

  void ShowComposer() {
    composer_.Show({.name = Loc("bot_run_placeholder"),
                    .sendName = Loc("send"),
                    .canSend = run_.sending.empty() && HasWords(),
                    .sending = run_.sending == urnet::SidecarAttachedActSteer});
  }
  bool HasWords() const { return composer_.Text().find_first_not_of(" \t\r\n") != std::string::npos; }
  void Steer() {
    if (!run_.sending.empty() || !HasWords()) return;
    ask_([key = key_, text = composer_.Text()](const Controller& c) { c.steer(key, text); });
    composer_.SetText({});
    ShowComposer();
  }

  const std::string key_;
  const AsksAttached ask_;
  Run run_;
  std::string unsent_;
  const std::shared_ptr<kit::Column> parts_ = kit::Column::Make();
  const std::shared_ptr<kit::Column> acts_ = kit::Column::MakeHead();
  Composer composer_;
  controls::StackPanel foot_;
  FootedBody body_;
};

class AttachedScreen final : public ListScreen<Controller, Snapshot, Run> {
 public:
  explicit AttachedScreen(const ScreenContext& context)
      : ListScreen(context, Loc("attached_title"), Loc("something_went_wrong"),
                   {.row =
                        [this](const Run& run) {
                          kit::Row row = AttachedRow(run, [this, key = run.key] {
                            Act([key](const Controller& c) { c.openRun(key); });
                          });
                          row.selected = page_ && page_->key() == run.key;
                          return row;
                        }},
                   {.atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewest(at); }); }}) {
    LoadLook();
  }

  void OpenController() {
    Open([query = query_, linked = std::make_shared<std::atomic<bool>>(false),
          key = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      Controller controller = sidecar.openAttachedRunsViewController(api);
      if (!controller) return controller;
      if (const std::string words = query->Get(); !words.empty()) controller.search("", words);
      // the run of the link, once: the person can go back from it to the list
      if (!key.empty() && !linked->exchange(true)) controller.openRun(key);
      return controller;
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    std::vector<kit::Item> head;
    if (snapshot) AddSearch(head, *snapshot);
    if (snapshot && snapshot->no_match) head.push_back(MessageItem("no-match", Loc("bot_agents_no_match")));
    head.push_back(ReadItem(snapshot, {.empty = std::wstring(Loc("attached_none")),
                                       .failed = std::wstring(Loc("something_went_wrong"))}));
    ShowList(snapshot, std::move(head));
    if (!snapshot || !snapshot->run) {
      CloseInner();
      page_.reset();
      return;
    }
    const Run& run = *snapshot->run;
    if (!page_ || page_->key() != run.key) {
      page_ = std::make_unique<RunPage>(
          run.key, [this](std::function<void(const Controller&)> act) { Act(std::move(act)); });
    }
    OpenInner(run.key, FactsLine({NameText(run.harness), NameText(run.device)}),
              [this] { Act([](const Controller& c) { c.closeRun(); }); }, page_->root());
    page_->Show(run);
  }

 private:
  void AddSearch(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    if (!snapshot.can_search) return;
    items.push_back({.key = "search",
                     .part = kit::Search{.name = Loc("bot_sessions_search_action"),
                                         .query = winrt::to_hstring(snapshot.query),
                                         .changed = [this, filter = snapshot.filter](std::string words) {
                                           Search(filter, words);
                                         }}});
    kit::Filters states;
    const auto add = [&](const char* filter, hstring label, int64_t count) {
      if (0 < count) states.filters.push_back({filter, std::move(label), snapshot.filter == filter});
    };
    const auto counted = [](const hstring& word, int64_t count) {
      return Say("bot_sessions_group_count", std::wstring(word), CountIn(count));
    };
    add(urnet::SidecarAttachedFilterNeedsYou, Say("bot_work_needs_you", CountIn(snapshot.needs_you_count)),
        snapshot.needs_you_count);
    add(urnet::SidecarAttachedFilterWorking, counted(Loc("bot_agent_status_working"), snapshot.working_count),
        snapshot.working_count);
    add(urnet::SidecarAttachedFilterQueued, counted(Loc("attached_queued"), snapshot.queued_count), snapshot.queued_count);
    add(urnet::SidecarAttachedFilterEnded, counted(Loc("bot_work_step_done"), snapshot.ended_count), snapshot.ended_count);
    states.toggled = [this](const std::string& filter, bool on) { Search(on ? filter : std::string(), query_->Get()); };
    items.push_back({.key = "states", .part = std::move(states)});
  }
  void Search(const std::string& filter, const std::string& words) {
    query_->Set(words);
    Act([filter, words](const Controller& c) { c.search(filter, words); });
  }

  const std::shared_ptr<KeptText> query_ = std::make_shared<KeptText>();
  std::unique_ptr<RunPage> page_;
};

// ---- previews ------------------------------------------------------------------

Snapshot WithRun(size_t at) {
  Snapshot snapshot = SampleAttached();
  snapshot.run = ValuesOf(snapshot.rows)[at];
  return snapshot;
}

Snapshot SampleState(const char* state) {
  Snapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(state, "none", state == std::string_view(urnet::SidecarReadFailed));
  return snapshot;
}

}  // namespace

void AddAttachedRuns(Areas& areas) {
  areas.AddScreen("T19", [](const ScreenContext& context) {
    auto screen = std::make_shared<AttachedScreen>(context);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, Snapshot sample) {
    AddBotPreview(areas, name, {}, MakesSample<AttachedScreen>(std::move(sample)));
  };
  add("bot.attached", SampleAttached());
  add("bot.attached-prompt", WithRun(1));
  Snapshot works = WithRun(0);
  works.run->unsent_text = "Use the clock of the test, not time.Now";
  works.run->failed_act = urnet::SidecarAttachedActSteer;
  works.run->failed_reason = urnet::SidecarAttachedFailedOffline;
  add("bot.attached-working", std::move(works));
  add("bot.attached-queued", WithRun(2));
  add("bot.attached-done", WithRun(4));
  Snapshot many = SampleAttached();
  many.can_search = true;
  many.filter = urnet::SidecarAttachedFilterWorking;
  add("bot.attached-search", std::move(many));
  add("bot.attached-empty", SampleState(urnet::SidecarReadEmpty));
  add("bot.attached-failed", SampleState(urnet::SidecarReadFailed));
}

}  // namespace urnw::sidecar::bot
