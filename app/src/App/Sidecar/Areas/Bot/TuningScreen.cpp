// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/TuningScreen.h"

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/TuningWords.h"
#include "Sidecar/Areas/Support/SupportWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/RowList.h"

namespace urnw::sidecar::bot {

using kit::hstring;
using pages::Loc;

namespace {

using Controller = urnet::SidecarTuningViewController;
using Snapshot = urnet::SidecarTuningSnapshot;
using Row = urnet::SidecarTuningRow;
using Model = urnet::SidecarModelTuningViewController;
using ModelSnapshot = urnet::SidecarModelTuningSnapshot;
using Result = urnet::SidecarTuningResult;
using Start = urnet::SidecarTuningStart;
using Send = urnet::SidecarTuningSend;

// from how many models on a search helps
constexpr int64_t kSearchFrom = 13;
// The file has a line for every run. So many of them stand in one piece of it.
constexpr size_t kFileLines = 24;

// the sheets, and before the id of its tuning, the page that sends
constexpr char kStartSheet[] = "start";
constexpr char kSecretSheet[] = "secret";
constexpr std::string_view kSendPage = "send\n";

bool IsBlank(const std::string& text) { return text.find_first_not_of(" \t\r\n") == std::string::npos; }

// The text in pieces of whole lines, which joined with a line break are the text again.
std::vector<std::string> PiecesOf(const std::string& text) {
  std::vector<std::string> pieces;
  size_t begin = 0;
  size_t lines = 0;
  for (size_t at = text.find('\n'); at != std::string::npos; at = text.find('\n', at + 1)) {
    if (++lines % kFileLines != 0) continue;
    pieces.push_back(text.substr(begin, at - begin));
    begin = at + 1;
  }
  if (!text.empty()) pieces.push_back(text.substr(begin));
  return pieces;
}

// Where the model's settings come from now, "" for the release's.
hstring InUseLine(const Row& row) {
  if (row.in_use_day.empty()) return {};
  if (!row.stale_id.empty()) return TuningStaleWords(row.stale_id, row.name);
  return Say("tuning_yours", InSentence(TuningDay(row.in_use_day)));
}

kit::Row SettingRow(const urnet::SidecarTuningSetting& setting) {
  return {.key = "set-" + setting.name,
          .title = TuningSettingWords(setting.name),
          .whole = true,
          .end = kit::End::Value(!setting.effort.empty() ? NameText(setting.effort) : setting.on ? Loc("on") : Loc("off"))};
}

class TuningScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TuningScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("tuning_title")),
        // its rows end in one direction alone, so it is no ListScreen
        list_(Loc("tuning_title"), Loc("models_unread"),
              {.row = [this](const Row& row) { return RowOf(row); },
               .group = [](const Row& row) { return row.group_key; },
               .title =
                   [](const Row& row) {
                     return TuningGroupWords({.group_id = row.group_id, .plan_name = row.plan_name});
                   }},
              {.loadOlder = [this] { Act([](const Controller& c) { c.loadOlder(); }); }}),
        openKey_(context.route.argument),
        sheet_([this](const std::string& sheet) { return sheet == kStartSheet ? StartSheet() : SecretSheet(); },
               [this](const std::string& sheet) { LeftSheet(sheet); }) {
    SetBody(list_.root());
  }

  void OpenController() {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTuningViewController(api); });
    // the page of one model, or none yet
    opened_->Set(openKey_);
    if (!openKey_.empty()) model_ = Loading();
    modelHolder_ = &Hold<Model, ModelSnapshot>(
        [opened = opened_, on = openedOn_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          const std::string key = opened->Get();
          return key.empty() ? Model{} : sidecar.openModelTuningViewControllerOn(api, on->Get(), key);
        },
        [this](const ModelSnapshot* snapshot) { TakeModel(snapshot); });
  }

  // A preview with a model's page open.
  void ShowModelSample(const Snapshot& list, const std::string& key, const ModelSnapshot& model) {
    openKey_ = key;
    openedOn_->Set(list.device_key);
    ShowSample(list);
    TakeModel(&model);
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (!snapshot) {
      shown_.reset();
      list_.ShowHead({ReadItem(nullptr, Words())});
      return;
    }
    shown_ = *snapshot;
    // the list holds the rows
    shown_->rows.reset();
    // a model's page is of the computer that it was opened on
    if (!openKey_.empty() && openedOn_->Get() != shown_->device_key) CloseModel();
    list_.ShowHead(Head());
    list_.Show(snapshot->list, snapshot->rows);
    DrawModel();
  }

  // The list marks the model, also while its result is on its way to support.
  void Mark(const std::string& rowKey) override { list_.Mark(rowKey.empty() ? rowKey : openKey_); }

 private:
  static ReadWords Words() {
    return {.empty = std::wstring(Loc("bot_run_models_empty")), .failed = std::wstring(Loc("models_unread"))};
  }

  // ---- the models ----

  std::vector<kit::Item> Head() {
    const Snapshot& now = *shown_;
    std::vector<kit::Item> head;
    head.push_back({.key = "line", .part = kit::Note{now.runs_here ? Loc("tuning_line") : Loc("tuning_elsewhere")}});
    AddDevices(head, now);
    kit::Item read = ReadItem(&now, WordsOf(now.read, now.device_name));
    std::get<kit::Read>(read.part).skeletonRowCount = 6;
    head.push_back(std::move(read));
    if (!HasContent(now)) return head;
    int64_t count = 0;
    for (const auto& group : ValuesOf(now.groups)) count += group.count;
    if (kSearchFrom <= count || !now.query.empty()) {
      head.push_back({.key = "search",
                      .part = kit::Search{.name = Loc("burner_search_title"),
                                          .query = winrt::to_hstring(now.query),
                                          .changed = [this](std::string query) {
                                            Act([query = std::move(query)](const Controller& c) { c.setQuery(query); });
                                          }}});
    }
    if (now.no_match) head.push_back(MessageItem("no-match", Loc("picker_none")));
    return head;
  }

  // Which computer plays the runs. Its keys stay there; the settings found are the person's
  // on all of them.
  void AddDevices(std::vector<kit::Item>& head, const Snapshot& now) {
    const auto& devices = ValuesOf(now.devices);
    if (!devices.empty() || !now.device_key.empty()) {
      kit::Choice choice{.name = Loc("bot_agent_runs_on"),
                         .options = {{.key = "", .label = Loc("bot_run_this_device")}},
                         .chosenKey = now.device_key,
                         .chosen = [this](const std::string& key) { SetDevice(key); }};
      for (const auto& device : devices) {
        hstring state = DeniedWords(device.denied_by);
        if (state.empty() && device.status == urnet::SidecarHarnessNotAnswering) {
          state = Loc("remote_harnesses_state_not_answering");
        }
        choice.options.push_back({.key = device.key, .label = DeviceName(device.name), .supporting = state});
      }
      head.push_back({.key = "devices-title", .part = kit::SectionTitle{Loc("bot_agent_runs_on")}});
      head.push_back({.key = "devices", .part = std::move(choice)});
    }
    if (const hstring denied = DeniedWords(now.devices_denied_by); !denied.empty()) {
      head.push_back({.key = "devices-denied", .part = kit::Note{denied}});
    }
    AddUnreachable(head, now);
  }

  // The page shows what that computer said last.
  template <class Shown>
  static void AddUnreachable(std::vector<kit::Item>& items, const Shown& now) {
    if (!now.unreachable || !HasContentOf(now.read)) return;
    hstring why = TuningUnreachableWords(now.read->error_id, now.device_name);
    if (why.empty()) why = TuningUnreachableWords(urnet::SidecarThreadLinkNotAnswering, now.device_name);
    items.push_back(MessageItem("unreachable", why));
  }
  static bool HasContentOf(const std::optional<urnet::SidecarReadState>& read) {
    return read && read->state == urnet::SidecarReadContent;
  }

  static ReadWords WordsOf(const std::optional<urnet::SidecarReadState>& read, const std::string& device) {
    ReadWords words = Words();
    if (!read || device.empty()) return words;
    if (const hstring why = TuningUnreachableWords(read->error_id, device); !why.empty()) {
      words.failed = words.unavailable = words.notAllowed = std::wstring(why);
    }
    return words;
  }

  void SetDevice(const std::string& key) {
    if (shown_ && shown_->device_key == key) return;
    if (!openKey_.empty()) CloseModel();
    Act([key](const Controller& c) { c.setDevice(key); });
  }

  kit::Row RowOf(const Row& row) {
    kit::Row shown{.key = row.key, .title = NameText(row.name), .end = kit::End::Go()};
    hstring state;
    if (row.state == urnet::SidecarTuningRunning) {
      shown.end = kit::End::Go(kit::Dot::Working, Loc("bot_harnesses_working"));
      state = TuningRunsWords(row.runs, row.likely_all);
    } else if (row.state == urnet::SidecarTuningPaused) {
      shown.end = kit::End::Go(kit::Dot::Waiting, Loc("burner_paused"));
      state = TuningPauseWords(row.pause_id, row.until_millis, shown_ ? shown_->device_name : std::string());
    } else if (row.state == urnet::SidecarTuningBetter) {
      state = Loc("tuning_better");
    } else if (row.state == urnet::SidecarTuningNoBetter) {
      state = Loc("tuning_no_better");
    } else if (row.state == urnet::SidecarTuningCantTell) {
      state = Loc("tuning_cant_tell");
    } else if (row.state == urnet::SidecarTuningEnded) {
      state = Loc("tuning_ended");
    } else if (row.state == urnet::SidecarTuningCannot) {
      state = TuningWhyNotWords(row.why_not_id, row.why_not, row.pays);
    }
    shown.supporting = FactsLine({state, InUseLine(row), NameText(row.provider_name)});
    shown.press = [this, key = row.key, name = row.name] { OpenModel(key, name); };
    return shown;
  }

  // ---- one of them ----

  static ModelSnapshot Loading() {
    ModelSnapshot waiting;
    waiting.read = urnet::SidecarReadState{};
    waiting.read->state = urnet::SidecarReadLoading;
    return waiting;
  }

  void OpenModel(const std::string& key, const std::string& name) {
    if (openKey_ == key) return;
    Forget();
    openKey_ = key;
    openName_ = name;
    const std::string on = shown_ ? shown_->device_key : std::string();
    opened_->Set(key);
    openedOn_->Set(on);
    model_ = Loading();
    const auto attached = host().attached();
    if (modelHolder_ && attached) {
      modelHolder_->Open(
          [attached, on, key] { return attached->sidecar.openModelTuningViewControllerOn(*attached->api, on, key); });
    }
    DrawModel();
  }

  // A closed page follows nothing any more.
  void CloseModel() {
    Forget();
    openKey_.clear();
    opened_->Set({});
    if (modelHolder_) modelHolder_->Close();
    DrawModel();
  }

  // What was typed and unfolded on a page goes with it.
  void Forget() {
    model_.reset();
    openName_.clear();
    begin_.Clear();
    goOn_.Clear();
    sends_.clear();
    whole_ = false;
  }

  void ActModel(std::function<void(const Model&)> act) {
    if (modelHolder_) modelHolder_->Act(std::move(act));
  }
  std::function<void()> Runs(std::function<void(const Model&)> act) {
    return [this, act = std::move(act)] { ActModel(act); };
  }
  std::function<void()> ClearsFailed() {
    return Runs([](const Model& m) { m.clearFailed(); });
  }

  void TakeModel(const ModelSnapshot* snapshot) {
    if (openKey_.empty()) return;
    model_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (model_) {
      // The form opens with the sdk's amount each time, and the field is the person's
      // from its first letter on.
      if (!model_->start) {
        begin_.Clear();
      } else {
        begin_.Offer(model_->start->limit_text);
      }
      if (goOnOf_ != model_->tuning_id) {
        goOnOf_ = model_->tuning_id;
        goOn_.Clear();
      }
      goOn_.Offer(model_->go_on_limit_text);
      const std::string sends = model_->send ? model_->send->tuning_id : std::string();
      if (sends_ != sends) {
        sends_ = sends;
        whole_ = false;
      }
    }
    DrawModel();
  }

  void DrawModel() {
    if (openKey_.empty()) {
      CloseInner();
      sheet_.Show(root(), context(), {});
      return;
    }
    const ModelSnapshot* now = model_ ? &*model_ : nullptr;
    if (now && now->send) {
      OpenInner(std::string(kSendPage) + openKey_, Loc("tuning_send_title"),
                Runs([](const Model& m) { m.closeSend(); }));
      ShowInner(SendItems(*now, *now->send));
    } else {
      OpenInner(openKey_, NameText(now && !now->name.empty() ? now->name : openName_), [this] { CloseModel(); });
      ShowInner(ModelItems(now));
    }
    std::string wanted;
    if (now && now->start) wanted = kStartSheet;
    if (now && now->send && now->send->asks_secret) wanted = kSecretSheet;
    sheet_.Show(root(), context(), wanted);
  }

  // The read of the open page, whose Retry is that page's own.
  kit::Item ModelRead(const std::optional<urnet::SidecarReadState>& read, const ReadWords& words,
                      std::function<void()> retry) {
    return {.key = "read", .part = kit::Read{.view = ViewOf(read, words), .retry = std::move(retry)}};
  }

  std::vector<kit::Item> ModelItems(const ModelSnapshot* now) {
    std::vector<kit::Item> items;
    if (now && !now->full_name.empty()) items.push_back({.key = "full", .part = kit::Note{NameText(now->full_name)}});
    // before anything starts there, the page names the computer
    if (now && !now->device_key.empty()) {
      items.push_back({.key = "runs-on",
                       .part = kit::Facts{{kit::Fact{Loc("bot_agent_runs_on"), DeviceName(now->device_name)}}}});
      AddUnreachable(items, *now);
    }
    // the form that is over the page says its own, and a limit's field too
    if (now && !now->failed_act.empty() && !now->start && !IsLimitWrong(*now)) {
      items.push_back(NoticeItem("failed", TuningFailedWords(*now), kit::Tone::Danger, ClearsFailed()));
    }
    items.push_back(ModelRead(now ? now->read : std::nullopt,
                              ModelWords(now),
                              Runs([](const Model& m) { m.refresh(); })));
    if (!now || !now->read || now->read->state != urnet::SidecarReadContent) return items;
    AddState(items, *now);
    if (now->unfinished) AddUnfinished(items, now->tuning_id, *now->unfinished);
    if (now->result) AddResult(items, *now, *now->result);
    AddInUse(items, *now);
    if (now->can_forget) AddForget(items, *now);
    return items;
  }

  static ReadWords ModelWords(const ModelSnapshot* now) {
    ReadWords words = now ? WordsOf(now->read, now->device_name) : Words();
    words.empty = std::wstring(Loc("picker_group_gone"));
    return words;
  }

  // Where the model stands, and the one thing to do next.
  void AddState(std::vector<kit::Item>& items, const ModelSnapshot& now) {
    const bool running = now.state == urnet::SidecarTuningRunning;
    const bool paused = now.state == urnet::SidecarTuningPaused;
    if (now.progress && (running || paused)) {
      const auto& progress = *now.progress;
      items.push_back(
          {.key = "progress",
           .part = kit::ProgressLines{
               .progress = kit::ProgressOfCount(progress.runs, 0, progress.runs + progress.likely_runs),
               .words = TuningProgressWords(progress, running),
               .activity = running ? Loc("bot_harnesses_working") : hstring{}}});
    }
    if (paused) {
      items.push_back(MessageItem("paused", TuningPauseWords(now.pause_id, now.until_millis, now.device_name)));
    }
    if (now.state == urnet::SidecarTuningElsewhere) {
      items.push_back({.key = "elsewhere", .part = kit::Note{Loc("tuning_elsewhere")}});
    } else if (now.state == urnet::SidecarTuningCannot) {
      items.push_back(MessageItem("cannot", TuningWhyNotWords(now.why_not_id, now.why_not, now.pays)));
    } else if (running) {
      AddAct(items, "stop",
             {.label = Loc("bot_run_stop"),
              .run = Runs([id = now.tuning_id](const Model& m) { m.stopTuning(id); }),
              .enabled = now.act.empty(),
              .busy = now.act == urnet::SidecarTuningActStop});
    } else if (paused) {
      if (now.updated) items.push_back({.key = "updated", .part = kit::Note{Loc("tuning_updated_app")}});
      AddGoOn(items, now);
    } else if (now.state == urnet::SidecarTuningReady) {
      items.push_back({.key = "line", .part = kit::Note{Loc("tuning_line")}});
      const hstring pays = TuningPaysWords(now.pays, now.plan_name, now.device_name);
      if (!pays.empty()) items.push_back({.key = "pays", .part = kit::Note{pays}});
    } else {
      AddVerdict(items, now);
    }
    if (running) AddKeepOpen(items, now);
    // what failed says it already
    if (!now.busy_name.empty() && now.failed_reason != urnet::SidecarTuningBusy) {
      items.push_back({.key = "busy", .part = kit::Note{Say("tuning_busy", InSentence(now.busy_name))}});
    }
    if (now.state != urnet::SidecarTuningBetter) AddStart(items, now);
  }

  // On a computer that stops when the person leaves the app, said before it starts too.
  static void AddKeepOpen(std::vector<kit::Item>& items, const ModelSnapshot& now) {
    if (now.pauses_away) items.push_back({.key = "keep-open", .part = kit::Note{Loc("tuning_keep_open")}});
  }

  static void AddAct(std::vector<kit::Item>& items, const std::string& key, kit::Action action, bool primary = false) {
    items.push_back({.key = key, .part = kit::Actions{.actions = {std::move(action)}, .primary = primary}});
  }

  // The page's one filled button, unless something found or Continue stands over it.
  void AddStart(std::vector<kit::Item>& items, const ModelSnapshot& now) {
    const bool primary = now.first_act_id == urnet::SidecarTuningActBegin;
    if (!primary && now.second_act_id != urnet::SidecarTuningActBegin) return;
    const bool again = !now.tuning_id.empty() || now.in_use;
    AddAct(items, "start",
           {.label = again ? Loc("tuning_again") : Loc("tuning_start"), .run = Runs([](const Model& m) { m.openStart(); })},
           primary);
  }

  // Whether Continue stands on the page.
  static bool GoesOn(const ModelSnapshot& now) { return now.first_act_id == urnet::SidecarTuningActGoOn; }
  // Whether the limit of a paused tuning is refused, which its field says.
  static bool IsLimitWrong(const ModelSnapshot& now) {
    return GoesOn(now) && now.needs_limit && now.failed_reason == urnet::SidecarTuningLimitInvalid;
  }

  // Goes on with a paused tuning, under a higher limit where it reached the one it had.
  void AddGoOn(std::vector<kit::Item>& items, const ModelSnapshot& now) {
    if (!GoesOn(now)) return;
    if (now.needs_limit) AddLimit(items, goOn_, now.progress && now.progress->charged, IsLimitWrong(now));
    if (now.progress && now.progress->charged) {
      items.push_back(
          {.key = "cost-left",
           .part = kit::Facts{{kit::Fact{Loc("tuning_cost_left"), TuningCostWords(now.progress->likely_nano_usd,
                                                                                  now.progress->most_nano_usd)}}}});
    }
    AddAct(items, "go-on",
           {.label = Loc("continue_txt"),
            .run =
                [this, id = now.tuning_id, needsLimit = now.needs_limit] {
                  ActModel([id, limit = needsLimit ? goOn_.text : std::string()](const Model& m) { m.goOn(id, limit); });
                },
            .enabled = now.can_go_on,
            .busy = now.act == urnet::SidecarTuningActGoOn},
           true);
  }

  // What the person typed of a limit, over what the sdk offered at first.
  struct Limit {
    std::string text;
    std::string offered;
    int64_t fill = 0;
    bool typed = false;

    void Offer(const std::string& offer) {
      if (typed || offered == offer) return;
      text = offered = offer;
      ++fill;
    }
    // Another form, though the field may be the same one.
    void Clear() {
      text.clear();
      offered.clear();
      typed = false;
      ++fill;
    }
  };

  // The most that the tuning may use: money, or runs where a plan or this device pays. The
  // text goes to the sdk as it was typed.
  static void AddLimit(std::vector<kit::Item>& items, Limit& limit, bool charged, bool invalid) {
    items.push_back({.key = "limit",
                     .part = kit::Field{.label = charged ? Loc("tuning_limit_money") : Loc("tuning_limit_runs"),
                                        .text = winrt::to_hstring(limit.offered),
                                        .fill = limit.fill,
                                        .line = invalid ? TuningLimitWords(charged) : Loc("tuning_limit_line"),
                                        .tone = invalid ? kit::Tone::Danger : kit::Tone::Neutral,
                                        .edited = [&limit](std::string text) {
                                          limit.text = std::move(text);
                                          limit.typed = true;
                                        }}});
  }

  // What a finished tuning says, with the use of what it found and the sending of it.
  void AddVerdict(std::vector<kit::Item>& items, const ModelSnapshot& now) {
    const bool better = now.state == urnet::SidecarTuningBetter;
    items.push_back({.key = "verdict",
                     .part = kit::Words{better                                             ? Loc("tuning_better")
                                        : now.state == urnet::SidecarTuningNoBetter ? Loc("tuning_no_better")
                                        : now.state == urnet::SidecarTuningCantTell ? Loc("tuning_cant_tell")
                                                                                    : Loc("tuning_ended"),
                                        kit::WordsUse::Heading}});
    if (!now.result) return;
    const Result& result = *now.result;
    if (better) {
      if (now.first_act_id == urnet::SidecarTuningActUse) {
        AddAct(items, "use",
               {.label = Loc("tuning_use"),
                .run = Runs([id = result.tuning_id](const Model& m) { m.use(id); }),
                .enabled = result.can_use,
                .busy = now.act == urnet::SidecarTuningActUse},
               true);
      }
      AddStart(items, now);
    }
    if (!result.sent_day.empty()) {
      items.push_back({.key = "sent", .part = kit::Note{Say("tuning_sent", InSentence(TuningDay(result.sent_day)))}});
    } else if (result.can_send) {
      items.push_back({.key = "send",
                       .part = kit::Group{{{.key = "to-send",
                                            .title = Loc("tuning_send_title"),
                                            .end = kit::End::Go(),
                                            .press = Runs([id = result.tuning_id](const Model& m) { m.openSend(id); })}}}});
    }
  }

  // What a tuning without a result measured before a change ended it or an update paused
  // it, which can still be sent: the page that sends is a result's.
  void AddUnfinished(std::vector<kit::Item>& items, const std::string& tuningId,
                     const urnet::SidecarTuningUnfinished& unfinished) {
    items.push_back({.key = "unfinished", .part = kit::Note{Loc("tuning_unfinished")}});
    if (!unfinished.sent_day.empty()) {
      items.push_back(
          {.key = "unfinished-sent",
           .part = kit::Note{Say("tuning_sent", InSentence(TuningDay(unfinished.sent_day)))}});
    }
    if (unfinished.can_send) {
      items.push_back({.key = "unfinished-send",
                       .part = kit::Group{{{.key = "to-send-unfinished",
                                            .title = Loc("tuning_send_title"),
                                            .end = kit::End::Go(),
                                            .press = Runs([id = tuningId](const Model& m) { m.openSend(id); })}}}});
    }
  }

  // What was measured, on both sides, and always what that covers.
  static void AddResult(std::vector<kit::Item>& items, const ModelSnapshot& now, const Result& result) {
    if (now.state == urnet::SidecarTuningEnded) return;
    if (!result.nothing_found) {
      const auto of = [&result](int64_t solved) {
        return Say("program_status_progress_count", CountIn(solved), CountIn(result.runs));
      };
      kit::Facts facts{{{Loc("tuning_fact_solved"), of(result.solved)},
                        {Loc("tuning_fact_solved_before"), of(result.by_before)}}};
      if (result.has_change) {
        facts.facts.push_back({Loc("tuning_fact_cost"), TuningChange(result.cost_percent)});
        facts.facts.push_back({Loc("tuning_fact_time"), TuningChange(result.time_percent)});
      }
      if (result.careful) {
        facts.facts.push_back({Loc("tuning_fact_careful"),
                               Say("tuning_careful", CountIn(result.careful->solved), CountIn(result.careful->runs),
                                   CountIn(result.careful->by_before))});
      }
      items.push_back({.key = "facts", .part = std::move(facts)});
      kit::Group settings;
      for (const auto& setting : ValuesOf(result.settings)) settings.rows.push_back(SettingRow(setting));
      if (!settings.rows.empty()) items.push_back({.key = "found", .part = std::move(settings)});
      if (result.careful_lost) AddSaid(items, "careful-lost", Loc("tuning_careful_lost"), kit::Tone::Caution);
      if (result.careful && result.careful_is_rough) {
        items.push_back({.key = "careful-rough", .part = kit::Note{Loc("tuning_careful_rough")}});
      }
    }
    items.push_back({.key = "covers", .part = kit::Note{Loc("tuning_covers")}});
  }

  // The settings that count for the model now, and the way back to the release's.
  void AddInUse(std::vector<kit::Item>& items, const ModelSnapshot& now) {
    items.push_back({.key = "in-use-title", .part = kit::SectionTitle{Loc("overrun_active")}});
    kit::Group group;
    if (!now.in_use) {
      group.rows.push_back({.key = "release", .title = Loc("tuning_release_settings"), .whole = true});
      items.push_back({.key = "in-use", .part = std::move(group)});
      return;
    }
    const auto& mine = *now.in_use;
    group.rows.push_back(
        {.key = "yours",
         .title = Say("tuning_yours", InSentence(TuningDay(mine.measured_day))),
         .supporting = mine.stale_id.empty() ? Loc("tuning_all_devices") : TuningStaleWords(mine.stale_id, now.name)});
    if (mine.stale_id.empty()) {
      for (const auto& setting : ValuesOf(mine.settings)) group.rows.push_back(SettingRow(setting));
    }
    kit::Row back{.key = "go-back", .title = Loc("tuning_go_back"), .enabled = now.act.empty()};
    if (now.act == urnet::SidecarTuningActGoBack) back.end = kit::End::Busy(back.title);
    back.press = Runs([id = mine.tuning_id](const Model& m) { m.goBack(id); });
    group.rows.push_back(std::move(back));
    items.push_back({.key = "in-use", .part = std::move(group)});
  }

  void AddForget(std::vector<kit::Item>& items, const ModelSnapshot& now) {
    AddAct(items, "forget",
           {.label = Loc("tuning_delete"),
            .run =
                [this, id = now.tuning_id] {
                  Ask({.title = Loc("tuning_delete"),
                       .text = Loc("tuning_delete_line"),
                       .action = {.label = Loc("remove"),
                                  .run = Runs([id](const Model& m) { m.forget(id); }),
                                  .danger = true}});
                },
            .danger = true,
            .enabled = now.act.empty(),
            .busy = now.act == urnet::SidecarTuningActForget});
  }

  // ---- the form that starts one ----

  // What the tuning takes, who pays, and the most that it may use, before anything starts.
  SheetParts StartSheet() {
    const ModelSnapshot& now = *model_;
    const Start& start = *now.start;
    SheetParts sheet{.title = Say("tuning_start_title", InSentence(now.name))};
    const bool invalid = now.failed_reason == urnet::SidecarTuningLimitInvalid;
    if (now.failed_act == urnet::SidecarTuningActBegin && !invalid) {
      sheet.items.push_back(NoticeItem("failed", TuningFailedWords(now), kit::Tone::Danger, ClearsFailed()));
    }
    sheet.items.push_back(ModelRead(start.read, {.failed = std::wstring(Loc("tuning_estimate_failed"))},
                                    Runs([](const Model& m) { m.openStart(); })));
    if (start.read && start.read->state == urnet::SidecarReadContent) {
      kit::Facts facts;
      if (!now.device_key.empty()) facts.facts.push_back({Loc("bot_agent_runs_on"), DeviceName(now.device_name)});
      if (start.charged) {
        facts.facts.push_back({Loc("cloud_cost"), TuningCostWords(start.likely_nano_usd, start.most_nano_usd)});
      }
      if (0 < start.likely_seconds) {
        facts.facts.push_back(
            {Loc("tuning_duration"), Say("tuning_about", InSentence(DurationText(start.likely_seconds)))});
      }
      facts.facts.push_back(
          {Loc("bot_runs"), Say("tuning_about_most", CountIn(start.likely_runs), CountIn(start.most_runs))});
      sheet.items.push_back({.key = "takes", .part = std::move(facts)});
      const hstring pays = TuningPaysWords(now.pays, now.plan_name, now.device_name);
      if (!pays.empty()) sheet.items.push_back({.key = "pays", .part = kit::Note{pays}});
      if (start.guess) sheet.items.push_back({.key = "guess", .part = kit::Note{Loc("tuning_guess")}});
      AddKeepOpen(sheet.items, now);
      AddLimit(sheet.items, begin_, start.charged, invalid);
      sheet.items.push_back({.key = "covers", .part = kit::Note{Loc("tuning_covers")}});
    }
    sheet.action = {.label = Loc("compute_launch_start"),
                    .run = [this] { ActModel([limit = begin_.text](const Model& m) { m.begin(limit); }); },
                    .enabled = start.can_start,
                    .busy = now.act == urnet::SidecarTuningActBegin,
                    .agrees = true};
    // other amounts, or that something else pays, are another question; the limit that the
    // person types isn't
    sheet.asked = now.tuning_id + "\n" + (start.read ? start.read->state : std::string()) + "\n" + now.pays + "\n" +
                  now.plan_name + "\n" + now.device_key;
    for (const int64_t amount : {start.likely_nano_usd, start.most_nano_usd, start.likely_runs, start.most_runs}) {
      sheet.asked += "\n" + std::to_string(amount);
    }
    return sheet;
  }

  void LeftSheet(const std::string& sheet) {
    if (sheet == kStartSheet) {
      ActModel([](const Model& m) { m.closeStart(); });
    } else if (model_ && model_->send) {
      // the same words again take the question away
      ActModel([text = model_->send->text](const Model& m) { m.setSendText(text); });
    }
  }

  // ---- the page that sends a result ----

  // All that is sent stands over the button: the message, and the file to its last
  // character, both as they are and not as a name is cleaned. A model's name that isn't in
  // URnetwork's list may be the person's own word, so it stands by itself and goes along
  // only as they say so.
  std::vector<kit::Item> SendItems(const ModelSnapshot& now, const Send& send) {
    std::vector<kit::Item> items;
    items.push_back({.key = "line", .part = kit::Note{Loc("tuning_send_line")}});
    AddRefusal(items, now, send);
    items.push_back(ModelRead(send.read, {.failed = std::wstring(Loc("tuning_send_unread"))},
                              Runs([id = send.tuning_id](const Model& m) { m.openSend(id); })));
    if (!send.read || send.read->state != urnet::SidecarReadContent) return items;
    if (!send.own_name.empty()) {
      items.push_back({.key = "name",
                       .part = kit::Group{{{.key = "with-name",
                                            .title = Loc("tuning_send_name"),
                                            .supporting = NameText(send.own_name),
                                            .end = kit::End::Switch(send.with_name, [this](bool on) {
                                              ActModel([on](const Model& m) { m.setWithName(on); });
                                            })}}}});
      items.push_back({.key = "name-line", .part = kit::Note{Loc("tuning_send_name_line")}});
    }
    const std::string goes = IsBlank(send.text) ? send.message : send.text;
    items.push_back({.key = "message",
                     .part = kit::Field{.label = Loc("tuning_send_message"),
                                        .text = winrt::to_hstring(goes),
                                        .fill = 1,
                                        .lines = 3,
                                        .edited = [this](std::string text) {
                                          ActModel([text = std::move(text)](const Model& m) { m.setSendText(text); });
                                        }}});
    items.push_back({.key = "all", .part = kit::SectionTitle{Loc("tuning_send_all")}});
    // the message as it goes, also while the field is empty
    items.push_back({.key = "sent-message", .part = kit::Words{winrt::to_hstring(goes)}});
    items.push_back({.key = "file-name", .part = kit::Note{PathText(send.file_name)}});
    const std::vector<std::string> pieces = PiecesOf(send.file_text);
    const size_t drawn = whole_ ? pieces.size() : std::min<size_t>(pieces.size(), 1);
    for (size_t at = 0; at < drawn; ++at) {
      items.push_back({.key = "file-" + std::to_string(at),
                       .part = kit::Words{winrt::to_hstring(pieces[at]), kit::WordsUse::Code}});
    }
    if (drawn < pieces.size()) {
      items.push_back({.key = "whole",
                       .part = kit::Group{{{.key = "show-all",
                                            .title = Loc("bot_agents_show_all"),
                                            .press = [this] {
                                              whole_ = true;
                                              DrawModel();
                                            }}}}});
    }
    AddAct(items, "send",
           {.label = Loc("send"),
            .run = Runs([digest = send.digest](const Model& m) { m.send(digest); }),
            .enabled = send.can_send,
            .busy = now.act == urnet::SidecarTuningActSend},
           true);
    return items;
  }

  // Why it wasn't sent: support's notice that waits to be read, support's own answer, or a
  // failure.
  void AddRefusal(std::vector<kit::Item>& items, const ModelSnapshot& now, const Send& send) {
    if (send.asks_notice) {
      items.push_back(MessageItem("notice", Loc("tuning_send_notice"),
                                  kit::Action{.label = Loc("support_read_more"),
                                              .run = [this] { this->context().open({"S1", ""}); }}));
    }
    hstring refused = support::RefusalWords(send.refusal_id);
    if (refused.empty()) refused = NameText(send.refusal_detail);
    if (!refused.empty()) {
      const hstring again = send.retry_at_millis == 0
                                ? hstring{}
                                : Say("support_retry_at", InSentence(DateTimeText(send.retry_at_millis)));
      AddSaid(items, "refused", Paragraphs({refused, again}), kit::Tone::Danger);
    } else if (now.failed_act == urnet::SidecarTuningActSend) {
      items.push_back(NoticeItem("failed", TuningFailedWords(now), kit::Tone::Danger, ClearsFailed()));
    }
  }

  SheetParts SecretSheet() {
    SheetParts sheet{.title = Loc("support_secret_title")};
    sheet.items.push_back({.key = "words", .part = kit::Words{Loc("support_secret_text")}});
    sheet.action = {.label = Loc("support_send_anyway"),
                    .run = Runs([digest = model_->send->digest](const Model& m) { m.sendAnyway(digest); }),
                    .danger = true,
                    .agrees = true};
    sheet.asked = model_->send->digest;
    return sheet;
  }

  RowList<Row> list_;
  std::optional<Snapshot> shown_;  // without its rows
  // the row whose page is open, for the worker too, and its name until the page has it
  std::string openKey_;
  std::string openName_;
  const std::shared_ptr<KeptText> opened_ = std::make_shared<KeptText>();
  // the computer it was opened on, "" for this one
  const std::shared_ptr<KeptText> openedOn_ = std::make_shared<KeptText>();
  ControllerHolder<Model, ModelSnapshot>* modelHolder_ = nullptr;
  std::optional<ModelSnapshot> model_;
  Limit begin_;
  Limit goOn_;
  std::string goOnOf_;
  // the tuning whose result the open page sends, and whether its whole file shows
  std::string sends_;
  bool whole_ = false;
  // last, so it closes while what it draws still stands
  OneSheet sheet_;
};

// ---- previews ------------------------------------------------------------------

Row SampleModel(const char* group, const char* name, const char* state) {
  Row row;
  row.key = std::string("model:") + name;
  row.version = 1;
  row.group_id = group;
  row.group_key = group;
  row.name = name;
  row.state = state;
  return row;
}

Snapshot SampleList() {
  Snapshot snapshot;
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  snapshot.runs_here = true;
  Row running = SampleModel(urnet::SidecarTuningGroupActive, "Qwen3 Coder", urnet::SidecarTuningRunning);
  running.runs = 84;
  running.likely_all = 300;
  Row paused = SampleModel(urnet::SidecarTuningGroupActive, "GLM 5", urnet::SidecarTuningPaused);
  paused.pause_id = urnet::SidecarTuningPauseLimit;
  Row yours = SampleModel(urnet::SidecarTuningGroupYours, "DeepSeek V4", urnet::SidecarTuningBetter);
  yours.in_use_day = "2026-12-20";
  Row stale = SampleModel(urnet::SidecarTuningGroupYours, "Kimi K3", urnet::SidecarTuningReady);
  stale.in_use_day = "2026-11-02";
  stale.stale_id = urnet::SidecarTuningStaleRelease;
  Row plan = SampleModel(urnet::SidecarTuningGroupPlan, "GPT-5.5", urnet::SidecarTuningReady);
  plan.plan_name = "ChatGPT Plus";
  Row key = SampleModel(urnet::SidecarTuningGroupKey, "house-model", urnet::SidecarTuningNoBetter);
  key.provider_name = "Lab server";
  const Row balance = SampleModel(urnet::SidecarTuningGroupBalance, "MiniMax M3", urnet::SidecarTuningReady);
  Row cannot = SampleModel(urnet::SidecarTuningGroupCannot, "Claude Opus", urnet::SidecarTuningCannot);
  cannot.why_not_id = urnet::SidecarTuningWhyNotProgram;
  const std::vector<Row> rows = {running, paused, yours, stale, plan, key, balance, cannot};
  urnet::SidecarTuningGroupList groups;
  for (const Row& row : rows) {
    if (groups.empty() || groups.back().key != row.group_key) {
      groups.push_back({row.group_key, row.group_id, row.plan_name, 0});
    }
    ++groups.back().count;
  }
  snapshot.groups = std::move(groups);
  SampleRows(snapshot.list, snapshot.rows, urnet::SidecarTuningRowList(rows));
  return snapshot;
}

ModelSnapshot SampleOf(const char* name, const char* state) {
  ModelSnapshot model;
  model.read = SampleRead(urnet::SidecarReadContent);
  model.name = name;
  model.state = state;
  model.pays = urnet::SidecarTuningPaysBalance;
  return model;
}

urnet::SidecarTuningProgress SampleProgress(int64_t runs, int64_t left, int64_t seconds, int64_t used) {
  urnet::SidecarTuningProgress progress;
  progress.runs = runs;
  progress.likely_runs = left;
  progress.likely_seconds = seconds;
  progress.charged = true;
  progress.likely_nano_usd = 3'300'000'000;
  progress.most_nano_usd = 9'000'000'000;
  progress.used = used;
  progress.limit = 25'000'000'000;
  return progress;
}

ModelSnapshot SampleReady() {
  ModelSnapshot model = SampleOf("MiniMax M3", urnet::SidecarTuningReady);
  model.can_open_start = true;
  model.first_act_id = urnet::SidecarTuningActBegin;
  return model;
}

ModelSnapshot SampleStart(bool charged) {
  ModelSnapshot model = SampleReady();
  Start start;
  start.read = SampleRead(urnet::SidecarReadContent);
  start.charged = charged;
  start.guess = !charged;
  start.likely_runs = 300;
  start.most_runs = 640;
  start.likely_nano_usd = 14'000'000'000;
  start.most_nano_usd = 25'000'000'000;
  start.likely_seconds = 9'000;
  start.limit_text = charged ? "25" : "640";
  start.can_start = true;
  if (!charged) {
    model.pays = urnet::SidecarTuningPaysPlan;
    model.plan_name = "ChatGPT Plus";
  }
  model.start = std::move(start);
  return model;
}

ModelSnapshot SampleRunning() {
  ModelSnapshot model = SampleOf("Qwen3 Coder", urnet::SidecarTuningRunning);
  model.tuning_id = "tuning-1";
  model.progress = SampleProgress(84, 216, 5'400, 4'100'000'000);
  model.pauses_away = true;
  return model;
}

ModelSnapshot SamplePaused() {
  ModelSnapshot model = SampleOf("GLM 5", urnet::SidecarTuningPaused);
  model.tuning_id = "tuning-2";
  model.can_forget = true;
  model.progress = SampleProgress(212, 88, 0, 24'800'000'000);
  model.pause_id = urnet::SidecarTuningPauseLimit;
  model.can_go_on = true;
  model.first_act_id = urnet::SidecarTuningActGoOn;
  model.needs_limit = true;
  model.go_on_limit_text = "36";
  model.busy_name = "Qwen3 Coder";
  return model;
}

// Better, with fewer of the careful tasks solved.
ModelSnapshot SampleBetter() {
  ModelSnapshot model = SampleOf("DeepSeek V4", urnet::SidecarTuningBetter);
  model.tuning_id = "tuning-3";
  model.can_forget = true;
  model.can_open_start = true;
  model.second_act_id = urnet::SidecarTuningActBegin;
  model.first_act_id = urnet::SidecarTuningActUse;
  Result result;
  result.tuning_id = model.tuning_id;
  result.verdict = urnet::SidecarTuningBetter;
  result.careful_lost = true;
  result.settings = urnet::SidecarTuningSettingList{{"effort", false, "low"}, {"parse_gates", true, ""},
                                                    {"fresh_retries", false, ""}, {"shorter_memory", true, ""}};
  result.runs = 90;
  result.solved = 71;
  result.by_before = 66;
  result.has_change = true;
  result.cost_percent = -25;
  result.time_percent = 13;
  result.careful = urnet::SidecarTuningCareful{24, 20, 22};
  result.careful_is_rough = true;
  result.can_use = true;
  result.can_send = true;
  model.result = std::move(result);
  return model;
}

ModelSnapshot SampleInUse() {
  ModelSnapshot model = SampleBetter();
  model.in_use = urnet::SidecarTuningInUse{model.tuning_id, "2026-12-20", model.result->settings, ""};
  model.second_act_id.clear();
  model.first_act_id = urnet::SidecarTuningActBegin;
  model.result->can_send = false;
  model.result->sent_day = "2026-12-21";
  return model;
}

// A name of the person's own, which goes along only as they say so.
ModelSnapshot SampleSend() {
  ModelSnapshot model = SampleBetter();
  model.name = "house-model";
  Send send;
  send.read = SampleRead(urnet::SidecarReadContent);
  send.tuning_id = model.tuning_id;
  send.file_name = "tuning-result.jsonl";
  for (int run = 1; run <= 60; ++run) {
    send.file_text += "{\"run\":" + std::to_string(run) + ",\"task\":\"rename-a-field\",\"solved\":true}\n";
  }
  send.digest = "0000";
  send.message = "A tuning found better settings for a model.";
  send.own_name = "house-model";
  send.can_send = true;
  model.send = std::move(send);
  return model;
}

}  // namespace

void AddTuning(Areas& areas) {
  areas.AddScreen("tuning", [](const ScreenContext& context) {
    auto screen = std::make_shared<TuningScreen>(context);
    screen->OpenController();
    return screen;
  });
  AddBotPreview(areas, "bot.tuning", {}, MakesSample<TuningScreen>(SampleList()));
  Snapshot elsewhere = SampleList();
  elsewhere.runs_here = false;
  AddBotPreview(areas, "bot.tuning-elsewhere", {}, MakesSample<TuningScreen>(std::move(elsewhere)));
  const auto add = [&areas](const char* name, ModelSnapshot model) {
    AddBotPreview(areas, name, {}, [model = std::move(model)](const ScreenContext& context) {
      auto screen = std::make_shared<TuningScreen>(context);
      screen->ShowModelSample(SampleList(), "model:" + model.name, model);
      return screen;
    });
  };
  // another computer of the person, which answers, and one that doesn't any more
  Snapshot there = SampleList();
  there.devices = urnet::SidecarTuningDeviceList{{"device:1", "Studio", urnet::SidecarHarnessReady, ""},
                                                 {"device:2", "Work laptop", urnet::SidecarHarnessNotAnswering, ""}};
  AddBotPreview(areas, "bot.tuning-devices", {}, MakesSample<TuningScreen>(there));
  there.device_key = "device:2";
  there.device_name = "Work laptop";
  there.unreachable = true;
  AddBotPreview(areas, "bot.tuning-unreachable", {}, MakesSample<TuningScreen>(there));
  AddBotPreview(areas, "bot.tuning-there", {}, [there](const ScreenContext& context) {
    ModelSnapshot model = SamplePaused();
    model.device_key = there.device_key;
    model.device_name = there.device_name;
    model.can_forget = false;
    auto screen = std::make_shared<TuningScreen>(context);
    screen->ShowModelSample(there, "model:" + model.name, model);
    return screen;
  });
  add("bot.tuning-ready", SampleReady());
  add("bot.tuning-start", SampleStart(true));
  add("bot.tuning-start-runs", SampleStart(false));
  ModelSnapshot invalid = SampleStart(true);
  invalid.failed_act = urnet::SidecarTuningActBegin;
  invalid.failed_reason = urnet::SidecarTuningLimitInvalid;
  add("bot.tuning-start-limit", std::move(invalid));
  add("bot.tuning-running", SampleRunning());
  add("bot.tuning-paused", SamplePaused());
  ModelSnapshot updated = SamplePaused();
  updated.updated = true;
  updated.pause_id.clear();
  updated.needs_limit = false;
  updated.unfinished = urnet::SidecarTuningUnfinished{.runs = 212, .can_send = true};
  add("bot.tuning-updated", updated);
  updated.unfinished->can_send = false;
  updated.unfinished->sent_day = "2026-12-21";
  add("bot.tuning-unfinished-sent", std::move(updated));
  add("bot.tuning-better", SampleBetter());
  add("bot.tuning-in-use", SampleInUse());
  add("bot.tuning-send", SampleSend());
  ModelSnapshot notice = SampleSend();
  notice.send->asks_notice = true;
  add("bot.tuning-send-notice", std::move(notice));
  ModelSnapshot secret = SampleSend();
  secret.send->asks_secret = true;
  add("bot.tuning-send-secret", std::move(secret));
}

}  // namespace urnw::sidecar::bot
