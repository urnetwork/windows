// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/RunScreen.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <optional>
#include <utility>

#include <winrt/Microsoft.UI.Dispatching.h>

#include "ReengageInApp.h"
#include "Sidecar/Areas/Bot/AttachedParts.h"
#include "Sidecar/Areas/Bot/Composer.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/LeftOpenNotice.h"
#include "Sidecar/Areas/Bot/ModelWords.h"
#include "Sidecar/Areas/Bot/RunActs.h"
#include "Sidecar/Areas/Bot/RunHead.h"
#include "Sidecar/Areas/Bot/RunSecrets.h"
#include "Sidecar/Areas/Bot/RunSheets.h"
#include "Sidecar/Areas/Bot/ThreadList.h"
#include "Sidecar/Areas/Settings/HiddenTexts.h"
#include "Sidecar/Areas/Bot/TiersScreen.h"
#include "Sidecar/Areas/Compute/PlanCards.h"
#include "Sidecar/Areas/Settings/ConnectionsScreen.h"
#include "Sidecar/Areas/Settings/HarnessFiles.h"
#include "Sidecar/Areas/Settings/RecordErase.h"
#include "Sidecar/Areas/Settings/SettingsToConfirm.h"
#include "Sidecar/Areas/Storage/Storage.h"
#include "Sidecar/Areas/Storage/StorageEnclave.h"
#include "Sidecar/Shell/Links.h"
#include "Sidecar/Shell/Plans.h"

namespace urnw::sidecar::bot {

namespace dispatching = winrt::Microsoft::UI::Dispatching;

namespace {

using RunController = urnet::SidecarBotRunViewController;
using ThreadController = urnet::SidecarSessionThreadViewController;
using AttachedController = urnet::SidecarAttachedRunsViewController;
using WeeklyController = urnet::SidecarLeftOpenNoticeViewController;

class RunScreen final : public Screen {
 public:
  RunScreen(const ScreenContext& context, std::shared_ptr<RunLink> link)
      : Screen(context, Loc(InfoFor(Section::Bot).titleKey)),
        link_(std::move(link)),
        acts_(Acts()),
        head_({.sessions = [this] { Go("T9"); },
               .harnesses = [this] { Go("T2"); },
               .models = [this] { GoToModels(); },
               .plans = [this] { Go("A6"); },
               .agents = [this] { Go("T5"); },
               .balance = [this] { Go("T7"); },
               .leftOpen = [this] { Go(view_.leftOpen && OnlyKeptWork(*view_.leftOpen) ? "T85" : "T35"); }}),
        work_([this] { Go("T25", ArgumentOf({agentId_, runId_})); }),
        redact_(
            [this](const hstring& selected) {
              if (view_.secrets) PreviewRedaction(AskPrivacy(), view_.secrets->version, selected);
            },
            [this](const std::string& message) { Go(settings::kRecordErase, message); }),
        thread_(Loc(InfoFor(Section::Bot).titleKey),
                {.loadOlder = [this] { OnThread([](const ThreadController& c) { c.loadOlder(); }); },
                 .loadNewer = [this] { OnThread([](const ThreadController& c) { c.loadNewer(); }); },
                 .atNewest = [this](bool at) { OnThread([at](const ThreadController& c) { c.setAtNewest(at); }); },
                 .goToNewest = [this] { OnThread([](const ThreadController& c) { c.goToNewest(); }); }},
                {.link = OpenLink,
                 .output =
                     [this](const std::string& key) {
                       OnThread([key](const ThreadController& c) { c.readOutput(key, 0); });
                     },
                 .leftOpen = [this](const std::string& key) { Go("T35", ArgumentOf({runId_, agentId_, key})); },
                 .plan = [this] { Go("T25", ArgumentOf({agentId_, runId_})); },
                 .calendars = [this] { this->context().follow(Section::Account, {{"settings"}, {"calendars"}}); },
                 .host = &context.host,
                 .model = [this] { GoToModels(); },
                 .files = [this](const std::string& key,
                                 const std::string& text) { return FilesIn(key, text); },
                 .file = [this](const std::string& path) { Go("T44", ArgumentOf({agentId_, path})); },
                 .disclosure = [this](const std::string& id) { return DisclosureWords(id); },
                 .menu = redact_.flyout(),
                 .jobStop =
                     [this](const std::string& jobId) {
                       if (!view_.run) return ThreadLinks::JobStop::No;
                       return IsStoppingJob(view_.run->acts, jobId) ? ThreadLinks::JobStop::Asked
                                                                    : ThreadLinks::JobStop::Offered;
                     },
                 .stopJob =
                     [this](const std::string& jobId) {
                       OnRun([jobId](const RunController& c) { c.stopJob(jobId); });
                     },
                 .review = [this](const std::string& entryIds) { hidden_.Open(entryIds); }}),
        composer_(L"message", {.edited = [this](std::string text) { OnDraft(text); },
                               .send = [this] { OnRun([](const RunController& c) { c.send(); }); }}),
        talk_(page().root(), thread_.root(), composer_.root(),
              [this] {
                const bool low = talk_.low();
                const bool isShort = talk_.isShort();
                head_.SetRoom(talk_.width(), low);
                const bool otherLow = std::exchange(low_, low) != low;
                if (otherLow) {
                  DrawWork();
                  DrawFoot();
                  DrawComposer();
                }
                if (std::exchange(short_, isShort) != isShort || otherLow) DrawLead();
              }),
        sheet_([this](const std::string& sheet) { return PartsOf(sheet); },
               [this](const std::string& sheet) { OnSheetLeft(sheet); }),
        hidden_(
            root(), context,
            [this](auto open, auto draw) -> settings::HiddenTextsSheet::Holder& {
              return Hold<settings::HiddenTexts, settings::HiddenTextsSnapshot>(std::move(open), std::move(draw));
            },
            [this](kit::Question question) { return Ask(std::move(question)); },
            [this] { OnThread([](const ThreadController& c) { c.refresh(); }); }) {
    page().SetHead(head_.title());
    talk_.AddOver(head_.line());
    talk_.AddOver(work_.root());
    SetBody(talk_.root());
    // the suggestion, where nothing runs yet
    listening_ = context.plans->Listen([this] {
      if (agentId_.empty()) {
        DrawThreadHead();
      } else {
        compute::UseFirstSuggestion(this->context(), urnet::SidecarComputeSuggestionBot);
      }
    });
    if (context.settingsWaiting) waiting_ = context.settingsWaiting->Listen([this] { DrawFoot(); });
    Draw();
  }

  ~RunScreen() override {
    if (run_) {
      link_->Detach();
      link_->models()->OnTask(nullptr);
    }
    if (writing_) writing_.Stop();
  }

  // Opens the controllers. The run's comes first: the harness it opens is the one the
  // others read, so those that need it wait for its first word (Follow).
  void Open() {
    run_ = &Hold<RunController, urnet::SidecarBotRunSnapshot>(
        [draft = draft_, nextTask = nextTask_, opened = opened_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          RunController controller = sidecar.openBotRunViewController(api, "", false);
          if (controller) {
            if (const std::string text = draft->Get(); !text.empty()) controller.setDraft(text);
            if (const std::string task = nextTask->Get(); !task.empty()) controller.setTask(task);
          }
          ++*opened;
          return controller;
        },
        [this](const urnet::SidecarBotRunSnapshot*) {
          view_.run = run_->snapshot();
          known_ = true;
          Follow();
          Draw();
          TakeActs();
          FollowCommands();
        });
    approvals_ = &Hold<urnet::SidecarAgentApprovalsViewController, urnet::SidecarAgentApprovalsSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return sidecar.openAgentApprovalsViewController(api);
        },
        [this](const auto*) {
          view_.approvals = approvals_->snapshot();
          DrawWaiting();
        });
    deliveries_ = &Hold<urnet::SidecarDeliveriesViewController, urnet::SidecarDeliveriesSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openDeliveriesViewController(api); },
        [this](const auto*) {
          view_.deliveries = deliveries_->snapshot();
          DrawWaiting();
        });
    leftOpen_ = &Hold<urnet::SidecarLeftOpenViewController, urnet::SidecarLeftOpenSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openLeftOpenViewController(api); },
        [this](const auto*) {
          view_.leftOpen = leftOpen_->snapshot();
          DrawHead();
        });
    attached_ = &Hold<AttachedController, urnet::SidecarAttachedRunsSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return sidecar.openAttachedRunsViewController(api);
        },
        [this](const auto*) {
          view_.attached = attached_->snapshot();
          TakeSend();
          DrawWaiting();
          DrawFoot();
          DrawSheet();
        });
    unfinished_ = &Hold<urnet::SidecarCloudUnfinishedViewController, urnet::SidecarCloudUnfinishedSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return sidecar.openCloudUnfinishedViewController(api);
        },
        [this](const auto*) {
          view_.unfinished = unfinished_->snapshot();
          DrawThreadHead();
        });
    enclave_ = &Hold<storage::EnclaveController, storage::EnclaveSnapshot>(storage::OpenEnclave, [this](const auto*) {
      view_.enclave = enclave_->snapshot();
      DrawThreadHead();
      // the line with Unlock is the first page's
      if (agentId_.empty()) holderAsk_.Draw(root(), context(), view_.enclave.get(), enclave_);
    });
    weekly_ = &Hold<WeeklyController, urnet::SidecarLeftOpenNoticeSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return sidecar.openLeftOpenNoticeViewController(api);
        },
        [this](const auto*) {
          view_.weekly = ReengageNotificationsPermitted() ? nullptr : weekly_->snapshot();
          DrawThreadHead();
        });
    files_ = &Hold<FileNames, FileNames::Nothing>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return FileNames(sidecar.openFileEditorViewController(api));
        },
        [](const auto*) {});
    shown_ = &Followed<ThreadController, urnet::SidecarThreadSnapshot>([this] { DrawThread(shown_->snapshot()); });
    deadline_ = &Followed<urnet::SidecarRunDeadlineViewController, urnet::SidecarRunDeadlineSnapshot>([this] {
      view_.deadline = deadline_->snapshot();
      DrawLead();
      DrawSheet();
    });
    questions_ = &Followed<urnet::SidecarRunQuestionsViewController, urnet::SidecarRunQuestionsSnapshot>([this] {
      view_.questions = questions_->snapshot();
      DrawWaiting();
    });
    requests_ = &Followed<urnet::SidecarRunRequestsViewController, urnet::SidecarRunRequestsSnapshot>([this] {
      const std::string before = DisclosureEdition();
      view_.requests = requests_->snapshot();
      // the results of a search show once the words of who saw it are read
      if (before != DisclosureEdition()) thread_.Redraw();
      DrawWaiting();
      DrawSheet();
    });
    plan_ = &Followed<urnet::SidecarPlanViewController, urnet::SidecarPlanSnapshot>([this] {
      view_.plan = plan_->snapshot();
      DrawWork();
    });
    secrets_ = &Followed<settings::PrivacyController, settings::PrivacySnapshot>([this] { TakeSecrets(); });
    link_->Attach({.select = [this](const std::string& agentId) {
                     OnRun([agentId](const RunController& c) { c.setAgent(agentId); });
                   },
                   .compact = [this] { Command(urnet::SidecarBotCommandCompact); },
                   .startNew = [this] { Command(urnet::SidecarBotCommandNew); },
                   .writeTask =
                       [this](const std::string& offerId) {
                         offer_ = offerId;
                         writes_ = true;
                         gave_ = false;
                         task_.clear();
                         DrawSheet();
                       }});
    // the list of models leaves the type of task it was left on, which the next session is for
    link_->models()->OnTask([this](const std::string& task) {
      nextTask_->Set(task);
      OnRun([task](const RunController& c) { c.setTask(task); });
    });
  }

  void ShowSample(const RunSample& sample) {
    ShowsWithoutSidecar();
    known_ = true;
    view_ = sample.view;
    sampleFiles_ = sample.files;
    TakeSession();
    if (view_.thread) DrawThread(view_.thread);
    if (sample.sheet == "details") details_ = true;
    if (sample.sheet == "secrets") deciding_ = true;
    if (sample.sheet == "reach") redactedOn_ = -1;
    if (sample.sheet == "files") inFiles_ = true;
    if (sample.sheet == "task") writes_ = true;
    if (sample.sheet == "due") acts_.changeDue();
    if (sample.sheet == "disclosure" && view_.requests) disclosing_ = ValuesOf(view_.requests->requests)[0].key;
    Draw();
    if (sample.sheet == "hidden-text") {
      urnet::SidecarHiddenTextsSnapshot one = settings::SampleHiddenTexts();
      one.one_message = true;
      one.rows = urnet::SidecarHiddenTextsRowList{ValuesOf(one.rows).front()};
      hidden_.ShowSample(one);
    }
    if (!sample.writes.empty()) Write(sample.writes);
  }

 private:
  // ---- the controllers ----

  // One that waits for the harness: it is opened by Follow, never by the screen's frame.
  template <class Controller, class Snapshot>
  ControllerHolder<Controller, Snapshot>& Followed(std::function<void()> draw) {
    return Hold<Controller, Snapshot>([](const urnet::Sidecar&, const urnet::Api&) { return Controller{}; },
                                      [draw = std::move(draw)](const Snapshot*) { draw(); });
  }
  template <class Controller, class Snapshot, class Opener>
  void OpenNow(ControllerHolder<Controller, Snapshot>& holder, Opener open) {
    holder.Open([attached = host().attached(), open = std::move(open)]() -> Controller {
      return open(attached->sidecar, *attached->api);
    });
  }

  // The others follow the run: the harness that it opened, and the session it shows.
  void Follow() {
    if (!view_.run) {
      // another harness is on its way, or none
      openedFor_.reset();
      TakeSession();
      return;
    }
    if (!host().attached()) return;
    const uint64_t generation = host().generation();
    const bool anew = openedFor_ != generation;
    openedFor_ = generation;
    if (anew) {
      OpenNow(*deadline_, [](const urnet::Sidecar& s, const urnet::Api& api) { return s.openRunDeadlineViewController(api); });
      OpenNow(*questions_, [](const urnet::Sidecar& s, const urnet::Api& api) { return s.openRunQuestionsViewController(api); });
      OpenNow(*requests_, [](const urnet::Sidecar& s, const urnet::Api& api) { return s.openRunRequestsViewController(api); });
    }
    if (!TakeSession() && !anew) return;
    const auto setAgent = [agent = agentId_](const auto& controller) { controller.setAgent(agent); };
    deadline_->Act(setAgent);
    questions_->Act(setAgent);
    requests_->Act(setAgent);
    approvals_->Act(setAgent);
    view_.thread.reset();
    view_.plan.reset();
    view_.secrets.reset();
    thread_.Clear();
    found_.Clear();
    around_ = {};
    if (agentId_.empty()) {
      shown_->Close();
      plan_->Close();
      secrets_->Close();
      return;
    }
    if (runId_.empty()) {
      secrets_->Close();
    } else {
      OpenNow(*secrets_, [run = runId_](const urnet::Sidecar& s, const urnet::Api&) {
        return settings::PrivacyController(s.openRunPrivacyViewController(run));
      });
    }
    OpenNow(*shown_, [agent = agentId_, run = runId_](const urnet::Sidecar& s, const urnet::Api& api) {
      return s.openSessionThreadViewController(api, agent, run);
    });
    OpenNow(*plan_, [agent = agentId_, run = runId_](const urnet::Sidecar& s, const urnet::Api& api) {
      return s.openRunPlanViewController(api, agent, run);
    });
  }

  // Which session shows. True where it is another one than before.
  bool TakeSession() {
    const urnet::SidecarBotRunSession* session = Session();
    const std::string agent = session ? session->agent_id : std::string();
    const std::string run = session ? session->run_id : std::string();
    if (agent == agentId_ && run == runId_) return false;
    agentId_ = agent;
    runId_ = run;
    link_->SetAgent(agent);
    if (session) compute::UseFirstSuggestion(context(), urnet::SidecarComputeSuggestionBot);
    details_ = deciding_ = isStopping_ = inFiles_ = false;
    redactedOn_.reset();
    filesAsked_.reset();
    disclosing_.clear();
    request_.clear();
    changing_.reset();
    return true;
  }

  // The files that the session's answers name, looked for once for each.
  const NamedFiles* FilesIn(const std::string& key, const std::string& text) {
    if (!files_) {
      const bool names = !sampleFiles_.empty() && text.find(sampleFiles_.front().path) != std::string::npos;
      return names ? &sampleFiles_ : nullptr;
    }
    bool isAsked = false;
    const NamedFiles* found = found_.Of(key, text, isAsked);
    if (isAsked) {
      files_->Act([this, key, text, agent = agentId_, main = main_, weak = weak_from_this()](const FileNames& names) {
        main([this, weak, key, text, agent, files = names.In(text, agent)]() mutable {
          if (weak.lock() && agent == agentId_ && found_.Take(key, text, std::move(files))) thread_.RedrawRow(key);
        });
      });
    }
    return found;
  }

  // While an answer is on its way there is nothing to read, and what was there stays.
  void TakeSecrets() {
    const std::shared_ptr<const settings::PrivacySnapshot> now = secrets_->snapshot();
    secretsBusy_ = now && now->now.Busy;
    if (!secretsBusy_) view_.secrets = now && now->now.Run == runId_ ? now : nullptr;
    DrawFoot();
    DrawSheet();
  }
  AsksPrivacy AskPrivacy() {
    return [this](std::function<void(const settings::PrivacyController&)> act) {
      if (secrets_) secrets_->Act(std::move(act));
    };
  }

  AsksAttached AskAttached() {
    return [this](std::function<void(const AttachedController&)> act) {
      if (attached_) attached_->Act(std::move(act));
    };
  }
  const urnet::SidecarAttachedSend* Sending() const {
    return view_.attached && view_.attached->send ? &*view_.attached->send : nullptr;
  }
  // The task was given to the controller, which says nothing more of it once the
  // session has it, or the person left it.
  void TakeSend() {
    if (!view_.attached) {
      // its controller is gone, and what was written stays
      gave_ = false;
    } else if (Sending()) {
      gave_ = true;
    } else if (std::exchange(gave_, false)) {
      writes_ = false;
      task_.clear();
    }
  }

  const urnet::SidecarBotRunSession* Session() const {
    return view_.run && view_.run->session ? &*view_.run->session : nullptr;
  }
  // What a controller says of the session that shows: what it still has of the last one
  // doesn't count.
  template <class Snapshot>
  const Snapshot* Of(const std::shared_ptr<const Snapshot>& snapshot) const {
    return snapshot && !agentId_.empty() && snapshot->agent_id == agentId_ ? snapshot.get() : nullptr;
  }

  void OnRun(std::function<void(const RunController&)> act) {
    if (run_) run_->Act(std::move(act));
  }
  void OnThread(std::function<void(const ThreadController&)> act) {
    if (shown_) shown_->Act(std::move(act));
  }
  void Command(const std::string& command) {
    OnRun([command](const RunController& c) { c.runCommand(command); });
  }

  RunCardActs Acts() {
    return {.deadline =
                [this](std::function<void(const urnet::SidecarRunDeadlineViewController&)> act) {
                  if (deadline_) deadline_->Act(std::move(act));
                },
            .approvals =
                [this](std::function<void(const urnet::SidecarAgentApprovalsViewController&)> act) {
                  if (approvals_) approvals_->Act(std::move(act));
                },
            .deliveries =
                [this](std::function<void(const urnet::SidecarDeliveriesViewController&)> act) {
                  if (deliveries_) deliveries_->Act(std::move(act));
                },
            .requests =
                [this](std::function<void(const urnet::SidecarRunRequestsViewController&)> act) {
                  if (requests_) requests_->Act(std::move(act));
                },
            .questions =
                [this](std::function<void(const urnet::SidecarRunQuestionsViewController&)> act) {
                  if (questions_) questions_->Act(std::move(act));
                },
            .details =
                [this] {
                  details_ = true;
                  DrawSheet();
                },
            .changeDue =
                [this] {
                  const urnet::SidecarRunDeadlineSnapshot* deadline = Of(view_.deadline);
                  if (!deadline || !deadline->card) return;
                  changing_ = *deadline->card;
                  const auto now = std::chrono::system_clock::now().time_since_epoch();
                  dueMillis_ = std::max(changing_->due_millis,
                                        std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
                  DrawSheet();
                },
            .disclosure =
                [this](const std::string& key) {
                  disclosing_ = key;
                  DrawSheet();
                },
            .request =
                [this](const std::string& text) {
                  request_ = text;
                  DrawSheet();
                },
            .connect =
                [this](const urnet::SidecarRunRequestService& service) {
                  Go("connected_services", settings::ConnectionsArgument(service.service_id, service.feature_ids, service.connection));
                },
            .providerKey = [this](const std::string& key) { Go("A6", ArgumentOf({"key", key})); },
            .credit = [this] { Go("T7"); }};
  }

  // ---- drawing ----

  void Draw() {
    DrawHead();
    DrawMenu();
    DrawWork();
    DrawLead();
    DrawThreadHead();
    DrawWaiting();
    DrawFoot();
    DrawComposer();
    DrawSheet();
  }

  void DrawHead() { head_.Show(view_.run.get(), view_.leftOpen.get()); }

  void DrawMenu() {
    const bool has = Session() != nullptr;
    std::vector<kit::Action> menu;
    if (view_.run) {
      if (has) {
        menu.push_back({.label = Loc("bot_run_new_session"), .run = [this] { Command(urnet::SidecarBotCommandNew); }});
        menu.push_back({.label = Loc("bot_run_compact"), .run = [this] { Command(urnet::SidecarBotCommandCompact); }});
      }
      menu.push_back({.label = Loc("bot_programs_title"), .run = [this] { Go("T13"); }});
      menu.push_back({.label = has ? Loc("burner_details") : Loc("amp_title"), .run = acts_.details});
      if (has) menu.push_back({.label = Loc("amp_title"), .run = [this] { Go("T31", agentId_); }});
      if (has && !runId_.empty()) {
        menu.push_back({.label = Loc("record_erase_menu"),
                        .run = [this] { Go(settings::kRecordErase, settings::EraseSessionArgument(runId_)); },
                        .danger = true});
      }
    }
    page().SetMenu(std::move(menu));
  }

  void DrawWork() {
    const bool has = view_.plan && !agentId_.empty() && view_.plan->status;
    work_.Show(has ? &*view_.plan->status : nullptr, low_);
  }

  void DrawLead() {
    std::vector<kit::Item> items;
    if (const auto* deadline = Of(view_.deadline)) {
      const DeadlineSize size = low_ && 1.5 <= kit::TextScale() ? DeadlineSize::Line
                                : short_                        ? DeadlineSize::Row
                                                                : DeadlineSize::Whole;
      AddDeadline(items, *deadline, view_.thread && view_.thread->running, size, acts_);
    }
    talk_.ShowLead(std::move(items));
  }

  void DrawThread(const std::shared_ptr<const urnet::SidecarThreadSnapshot>& thread) {
    view_.thread = thread;
    if (!thread) {
      thread_.Clear();
      around_ = {};
      Draw();
      return;
    }
    thread_.Show(thread->list, thread->rows, thread->texts);
    // a word that is written leaves the rest of the page alone
    if (Around now = AroundOf(*thread); around_ != now) {
      around_ = std::move(now);
      Draw();
    }
  }

  // What of a thread's snapshot is drawn round its rows. A text that crosses whole is
  // here by its place alone.
  struct Around {
    std::string read;
    std::string follow;
    bool running = false;
    bool older_unavailable = false;
    bool incomplete = false;
    // the removed devices whose part nobody checked
    std::vector<std::string> notChecked;
    // what the person said that the run has not taken yet, from a core that can't give one back
    std::vector<std::string> waits;
    // the same one by one, from one that can
    std::vector<std::string> queued;
    // the rows that wait on the person, each with its version
    std::vector<std::pair<std::string, int64_t>> waiting;
    // where "Stop asking in this session" stands
    std::string stopAsking;
    std::string output;

    bool operator==(const Around&) const = default;
  };
  static Around AroundOf(const urnet::SidecarThreadSnapshot& thread) {
    std::vector<std::string> waits;
    if (ValuesOf(thread.queued).empty()) {
      waits = ValuesOf(thread.steering);
      waits.insert(waits.end(), ValuesOf(thread.follow_up).begin(), ValuesOf(thread.follow_up).end());
    }
    std::vector<std::pair<std::string, int64_t>> waiting;
    for (const ThreadRow& row : ValuesOf(thread.waiting)) waiting.emplace_back(row.key, row.version);
    std::string output;
    if (thread.output) {
      output = thread.output->key + "\n" + thread.output->state + "\n" + std::to_string(thread.output->offset) + "\n" +
               std::to_string(thread.output->next_offset);
    }
    std::vector<std::string> notChecked;
    for (const auto& one : ValuesOf(thread.not_checked)) notChecked.push_back(one.device_id + "\n" + one.device_name);
    return {.read = thread.read ? thread.read->state + "\n" + thread.read->stale : std::string(),
            .follow = thread.follow,
            .running = thread.running,
            .older_unavailable = thread.older_unavailable,
            .incomplete = thread.incomplete,
            .notChecked = std::move(notChecked),
            .waits = std::move(waits),
            .queued = QueuedEdition(thread.queued),
            .waiting = std::move(waiting),
            .stopAsking = thread.stop_asking_id,
            .output = std::move(output)};
  }

  // The weekly digest: a press opens what is left open.
  void AddWeekly(std::vector<kit::Item>& items) {
    if (!view_.weekly || !view_.weekly->notice) return;
    const auto& notice = *view_.weekly->notice;
    const auto told = [this, key = notice.key] {
      if (weekly_) weekly_->Act([key](const WeeklyController& c) { c.told(key); });
    };
    items.push_back({.key = "weekly",
                     .part = kit::Group{{{.key = "weekly",
                                          .title = Loc("agent_prefs_digest"),
                                          .whole = true,
                                          .supporting = LeftOpenNoticeWords(notice),
                                          .end = kit::End::Act({.label = Loc("got_it"), .run = told}),
                                          .press = [this, told] {
                                            told();
                                            Go("T35");
                                          }}}}});
  }

  void DrawThreadHead() {
    std::vector<kit::Item> items;
    const auto read = [&items](std::string key, const urnet::SidecarReadState& state, const ReadWords& words,
                               std::function<void()> retry) {
      items.push_back({.key = std::move(key),
                       .part = kit::Read{.view = ReadViewOf(state, words, Localized("sidecar_state_unavailable"),
                                                            Localized("sidecar_state_locked")),
                                         .retry = std::move(retry)}});
    };
    // the first page's: a storage that is locked is why nothing under it can be read
    if (agentId_.empty()) {
      const auto to = [this](Route route) { context().follow(Section::Account, {{"ST3", ""}, std::move(route)}); };
      storage::AddEnclave(items, view_.enclave.get(),
                          storage::EnclaveActsOf(enclave_, [to] { to({"ST7", storage::kMoveToDevice}); },
                                                 [to](const std::string& key) { to({"CL10", key}); }));
    }
    const std::wstring ask{Loc("bot_run_ask")};
    if (!view_.run) {
      // before its first word it is on its way, and with none to be had it says so
      urnet::SidecarReadState state;
      state.state = known_ ? "unavailable" : "loading";
      read("run", state, {}, {});
    } else if (!view_.run->read || view_.run->read->state != urnet::SidecarReadContent) {
      // what the device can't do is said over a thread that is still here to read
      read("run", view_.run->read.value_or(urnet::SidecarReadState{}),
           {.empty = ask, .failed = std::wstring(Loc("bot_run_open_failed"))},
           [this] { OnRun([](const RunController& c) { c.retry(); }); });
    } else if (agentId_.empty()) {
      items.push_back({.key = "ask", .part = kit::Note{Loc("bot_run_ask")}});
      // it may cost money until the person deletes it, so it stands here until it is gone
      if (view_.unfinished && 0 < view_.unfinished->unfinished_count) {
        items.push_back({.key = "unfinished",
                         .part = kit::Group{{{.key = "enclave",
                                              .title = Loc("cloud_unfinished_title"),
                                              .whole = true,
                                              .end = kit::End::Go(),
                                              .press = [this] {
                                                context().follow(Section::Account, {{"CL10", ""}});
                                              }}}}});
      }
      compute::AddFirstSuggestion(items, context(), urnet::SidecarComputeSuggestionBot, [this] { composer_.Focus(); });
    } else if (!view_.thread) {
      urnet::SidecarReadState state;
      state.state = "loading";
      read("thread", state, {}, {});
    } else if (view_.thread->read) {
      read("thread", *view_.thread->read,
           {.empty = ask,
            .failed = std::wstring(Loc("something_went_wrong")),
            .unavailable = std::wstring(Loc("bot_run_gone_away"))},
           [this] { OnThread([](const ThreadController& c) { c.goToNewest(); }); });
    }
    if (view_.thread && view_.thread->older_unavailable) {
      items.push_back({.key = "trimmed", .part = kit::Note{Loc("bot_run_trimmed")}});
    } else if (view_.thread && view_.thread->incomplete) {
      items.push_back({.key = "incomplete", .part = kit::Note{Loc("bot_run_incomplete")}});
    }
    if (view_.thread) {
      for (const auto& one : ValuesOf(view_.thread->not_checked)) {
        items.push_back({.key = "not-checked-" + one.device_id,
                         .part = kit::Note{Say("thread_not_checked", InSentence(one.device_name))}});
      }
    }
    AddWeekly(items);
    thread_.ShowHead(std::move(items));
  }

  void DrawWaiting() {
    std::vector<WaitingCard> cards;
    std::vector<std::string> decided;
    if (const auto* approvals = Of(view_.approvals)) {
      for (const auto& approval : ValuesOf(approvals->approvals)) {
        decided.push_back(approval.key);
        cards.push_back(ApprovalCard(approval, acts_));
      }
    }
    if (view_.deliveries && !runId_.empty()) {
      for (const auto& delivery : ValuesOf(view_.deliveries->deliveries)) {
        if (delivery.run_id != runId_) continue;
        decided.push_back(delivery.key);
        cards.push_back(DeliveryCard(delivery, acts_));
      }
    }
    // what waits for a decision that this device can't make is said, with where it can
    if (view_.thread) {
      for (const ThreadRow& row : ValuesOf(view_.thread->waiting)) {
        if (!row.approval) continue;
        if (std::find(decided.begin(), decided.end(), row.approval->approval_id) != decided.end()) continue;
        cards.push_back(ApprovalElsewhereCard(row.key, *row.approval));
      }
    }
    if (const auto* requests = Of(view_.requests)) {
      for (const auto& request : ValuesOf(requests->requests)) {
        // the page of who can read the work stands over the session itself (DrawSheet)
        if (request.kind != urnet::SidecarRunRequestModelTiers) cards.push_back(RequestCard(request, acts_, fields_));
      }
    }
    if (const auto* questions = Of(view_.questions)) {
      for (const auto& question : ValuesOf(questions->questions)) {
        if (WaitsForAnswer(question)) cards.push_back(QuestionCard(question, acts_, fields_));
      }
    }
    if (view_.attached) {
      for (const auto& run : ValuesOf(view_.attached->open)) {
        if (AsksHere(run)) cards.push_back(PromptCard(run, AskAttached()));
      }
    }
    AddStopAsking(cards);
    talk_.ShowWaiting(cards);
  }
  // Under the cards, where one of them says that one of the person's devices may have done
  // the same while it was away: this session then asks no more for that alone.
  void AddStopAsking(std::vector<WaitingCard>& cards) {
    const std::string stands = view_.thread ? view_.thread->stop_asking_id : std::string();
    if (cards.empty() || stands.empty() || stands == urnet::SidecarThreadStopAskingStopped) return;
    WaitingCard card{.key = "stop-asking"};
    if (stands == urnet::SidecarThreadStopAskingFailed) card.problem = Loc("something_went_wrong");
    if (const std::string device = AwayDevice(); !device.empty()) {
      card.items.push_back(
          {.key = "twice", .part = kit::Note{Say("bot_run_stop_asking_twice", InSentence(device))}});
    }
    card.items.push_back(
        {.key = "stop",
         .part = kit::Actions{.actions = {{.label = Loc("bot_run_stop_asking_away"),
                                           .run = [this] { OnThread([](const ThreadController& c) { c.stopAskingAway(); }); },
                                           .busy = stands == urnet::SidecarThreadStopAskingAsking,
                                           .plain = true}}}});
    cards.push_back(std::move(card));
  }
  // The name of the device that was away, from the first request that warns of one.
  std::string AwayDevice() const {
    for (const ThreadRow& row : ValuesOf(view_.thread->waiting)) {
      if (!row.approval) continue;
      for (const auto& warning : ValuesOf(row.approval->warnings)) {
        if (warning.id != urnet::SidecarApprovalNoteActOffline) continue;
        for (const auto& value : ValuesOf(warning.values)) {
          if (value.id == "device" && !value.text.empty()) return value.text;
        }
      }
    }
    return {};
  }

  void DrawFoot() {
    std::vector<kit::Item> items;
    redact_.SetOn(view_.secrets && !secretsBusy_);
    if (view_.secrets) {
      const urnet::SidecarBotRunSession* session = Session();
      AddSecrets(items, *view_.secrets, session ? session->name : std::string(), [this] {
        deciding_ = true;
        DrawSheet();
      });
    }
    if (view_.attached) {
      AddAttached(items, *view_.attached, !low_, [this](const std::string& key) { Go("T19", key); });
    }
    if (view_.thread && view_.thread->follow == urnet::SidecarThreadReconnecting) {
      items.push_back({.key = "offline", .part = kit::Note{Loc("sidecar_state_offline")}});
    }
    // why no agent answers, with the way to change it
    if (const auto& waiting = context().settingsWaiting; waiting && waiting->modelsWait()) {
      settings::AddSettingsWaiting(items, waiting.get(), [this] { Go(settings::kSettingsToConfirm); },
                                   Loc("settings_confirm_models_wait"));
    }
    if (view_.run) {
      const urnet::SidecarBotRunSnapshot& run = *view_.run;
      if (const urnet::SidecarBotRunSession* session = Session(); session && session->cut_off) {
        std::optional<kit::Action> goOn;
        if (run.can_go_on) {
          // what the button says is what the agent is told
          goOn = {.label = Loc("bot_session_go_on"),
                  .run = [this, words = winrt::to_string(Loc("bot_session_go_on"))] {
                    OnRun([words](const RunController& c) { c.goOn(words); });
                  }};
        }
        items.push_back(MessageItem("cut-off", Loc("bot_session_cut_off"), std::move(goOn)));
      }
      if (run.notice) {
        items.push_back(NoticeItem("notice", NoticeWords(*run.notice),
                                   IsFailedNotice(run.notice->id) ? kit::Tone::Danger : kit::Tone::Neutral,
                                   [this] { OnRun([](const RunController& c) { c.dismissNotice(); }); }));
        if (run.notice->failed_id == urnet::SidecarBotFailedPickModel) {
          items.push_back({.key = "pick-model",
                           .part = kit::Group{{{.key = "models",
                                                .title = Loc("models_title"),
                                                .end = kit::End::Go(),
                                                .press = [this] { GoToModels(); }}}}});
        }
      }
      const hstring hold = run.model ? HoldWords(run.model->hold_reason) : hstring{};
      if (!hold.empty()) {
        items.push_back({.key = "hold", .part = kit::Note{hold}});
        if (const std::string& local = run.model->local_model; !local.empty()) {
          items.push_back({.key = "local",
                           .part = kit::Group{{{.key = "local-model",
                                                .title = Loc("bot_run_this_device"),
                                                .supporting = NameText(local),
                                                .end = kit::End::Go(),
                                                .press = [this, local] {
                                                  OnRun([local](const RunController& c) { c.chooseLocalModel(local); });
                                                }}}}});
        }
      }
      if (run.no_model) AddNoModel(items, *run.no_model);
    }
    if (view_.thread) {
      int number = 0;
      for (const std::string& text : around_.waits) {
        items.push_back(LineItem("waits-" + std::to_string(++number), Say("bot_run_waiting_to_go", InSentence(text))));
      }
      const RunActs acts = view_.run ? view_.run->acts : RunActs{};
      AddQueued(items, view_.thread->queued, acts, [this](const std::string& messageId) {
        OnRun([messageId](const RunController& c) { c.takeBack(messageId); });
      });
      AddRunActFailed(items, acts);
    }
    if (view_.run) {
      kit::Group commands;
      for (const std::string& command : ValuesOf(view_.run->commands)) {
        commands.rows.push_back({.key = "command-" + command,
                                 .title = winrt::to_hstring("/" + command),
                                 .code = true,
                                 .supporting = CommandWords(command),
                                 .press = [this, command] { Command(command); }});
      }
      if (!commands.rows.empty()) items.push_back({.key = "commands", .part = std::move(commands)});
      if (0 < view_.run->draft_over_byte_count) {
        items.push_back({.key = "too-long", .part = kit::Note{Loc("bot_run_too_long")}});
      }
      // the last one: Stop is in the menu of the line under it
      if (view_.run->can_stop && view_.run->model && view_.run->model->stop_charged) {
        items.push_back({.key = "stop-charged", .part = kit::Note{Loc("bot_run_stop_charged")}});
      }
    }
    talk_.ShowFoot(std::move(items));
  }

  // Why the person has no model, and the pages that give them one. What they write stays in
  // the field under it.
  void AddNoModel(std::vector<kit::Item>& items, const urnet::SidecarNoModel& none) {
    items.push_back({.key = "no-model", .part = kit::Note{NoModelWords(none.why_id)}});
    kit::Group ways;
    for (const auto& way : ValuesOf(none.ways)) {
      std::optional<kit::Row> row = NoModelWayRow(way);
      if (!row) continue;
      row->end = kit::End::Go();
      row->press = [this, id = way.way_id] {
        // the list of models downloads it
        if (id == urnet::SidecarNoModelWayDownload) return GoToModels();
        Go(id == urnet::SidecarNoModelWayPlans ? "A6" : "T2");
      };
      ways.rows.push_back(std::move(*row));
    }
    if (ways.rows.empty()) return;
    items.push_back({.key = "ways-title", .part = kit::Note{Loc("model_none_ways")}});
    items.push_back({.key = "ways", .part = std::move(ways)});
  }

  void StopTurn() {
    if (!view_.run) return;
    isStopping_ = true;
    stopVersion_ = view_.run->version;
    OnRun([](const RunController& c) {
      // or what it says of an earlier Stop would stand for this one
      c.dismissNotice();
      c.stopTurn();
    });
    DrawComposer();
  }

  void DrawComposer() {
    talk_.ShowComposer(view_.run != nullptr);
    if (!view_.run) return;
    const urnet::SidecarBotRunSnapshot& run = *view_.run;
    // sent, or taken for a command: the controller's draft takes the place of what was typed
    const int opened = *opened_;
    if (std::exchange(draftOf_, opened) != opened) draftVersion_ = 0;
    if (draftVersion_ < run.draft_version) {
      draftVersion_ = run.draft_version;
      draft_->Set(run.draft);
      composer_.SetText(run.draft);
    }
    // where nobody can take a message, only what was typed before is still there
    const bool off = TakesNoMessage(run.read);
    talk_.ShowComposer(!off || !composer_.Text().empty());
    const urnet::SidecarBotRunSession* session = Session();
    Composer::State state{
        .name = session && !session->name.empty() ? Say("bot_run_reply_to", InSentence(session->name))
                                                  : Loc("bot_run_placeholder"),
        .hint = low_ ? Loc("bot_thr_reply") : hstring{},
        .sendName = run.can_queue ? Loc("bot_run_steer") : Loc("send"),
        .canSend = run.can_send,
        .sending = !run.sending_mode.empty(),
        .off = off,
        .moreName = Loc("more_options")};
    // a message steers the work under way; the menu has it wait for all of it, and stops the turn
    if (run.can_queue) {
      state.more.push_back({.label = Loc("bot_run_queue"),
                            .run = [this] { OnRun([](const RunController& c) { c.queue(); }); },
                            .enabled = run.can_send});
    }
    // Asked for until the turn has ended by its own word, or the Stop failed.
    const bool isFailed = run.notice && run.notice->id == urnet::SidecarBotNoticeStopFailed;
    if (!run.can_stop || (isFailed && stopVersion_ < run.version)) isStopping_ = false;
    if (run.can_stop) {
      state.more.push_back({.label = Loc("bot_run_stop"),
                            .run = [this] { StopTurn(); },
                            .danger = true,
                            .enabled = !isStopping_});
    }
    composer_.Show(std::move(state));
  }

  // The rows of the jobs say which of them were told to stop. A message that came back is in
  // the field already, and so is the cursor then: the button it was pressed on is gone.
  void TakeActs() {
    const RunActs acts = view_.run ? view_.run->acts : RunActs{};
    if (std::vector<std::string> stopping = StoppingJobs(acts); stopping_ != stopping) {
      stopping_ = std::move(stopping);
      thread_.Redraw();
    }
    const int64_t returned = acts ? acts->returned_count : 0;
    if (std::exchange(returnedCount_, returned) < returned) composer_.Focus();
  }

  void OnDraft(const std::string& text) {
    draft_->Set(text);
    OnRun([text](const RunController& c) { c.setDraft(text); });
  }

  // ---- the words of a disclosure ----

  hstring DisclosureWords(const std::string& id) {
    if (const auto* requests = Of(view_.requests)) {
      for (const auto& disclosure : ValuesOf(requests->disclosures)) {
        if (disclosure.id == id) return NameText(disclosure.summary);
      }
    }
    if (requests_) requests_->Act([id](const auto& c) { c.readDisclosure(id); });
    return {};
  }
  std::string DisclosureEdition() const {
    std::string edition;
    if (const auto* requests = Of(view_.requests)) {
      for (const auto& disclosure : ValuesOf(requests->disclosures)) {
        edition += disclosure.id + "\n" + disclosure.summary + "\n";
      }
    }
    return edition;
  }

  // ---- the sheets ----

  const urnet::SidecarRunRequest* Disclosing() const {
    const auto* requests = Of(view_.requests);
    if (!requests || disclosing_.empty()) return nullptr;
    for (const auto& request : ValuesOf(requests->requests)) {
      if (request.key == disclosing_) return &request;
    }
    return nullptr;
  }

  std::string WantedSheet() {
    if (!view_.run) return {};
    if (view_.run->compact) return "compact";
    if (view_.run->model_change) return "model";
    if (Disclosing()) return "disclosure";
    if (!request_.empty()) return "request";
    if (view_.secrets && view_.secrets->now.Preview) return "redact";
    if (view_.secrets) {
      if (!settings::StillAsks(*view_.secrets, secretsBusy_, filesAsked_)) filesAsked_.reset();
      if (filesAsked_) return "files-ask";
      if (inFiles_) return "files";
      // what a redaction doesn't reach, once its answer came
      if (redactedOn_ && *redactedOn_ != view_.secrets->version && !view_.secrets->now.Unreached.empty()) return "reach";
    }
    const auto* deadline = Of(view_.deadline);
    // the time is another run's no longer than that one's card shows
    if (changing_ && (!deadline || !deadline->card || deadline->card->run_id != changing_->run_id)) changing_.reset();
    if (changing_) return "due";
    if (view_.thread && view_.thread->output) return "output";
    if (writes_ || Sending()) return "task";
    if (deciding_ && view_.secrets && HasSecretsToDecide(*view_.secrets)) return "secrets";
    return details_ ? "details" : "";
  }

  // The run that waits until the person read who can read its work, null for none.
  const urnet::SidecarRunRequest* AsksForTiers() const {
    const auto* requests = Of(view_.requests);
    if (!requests) return nullptr;
    for (const auto& request : ValuesOf(requests->requests)) {
      if (request.kind == urnet::SidecarRunRequestModelTiers) return &request;
    }
    return nullptr;
  }

  // That page, once before the first run or task off this device. True while it is over
  // the screen, in the place of any other sheet.
  bool DrawTiers() {
    const urnet::SidecarRunRequest* run = view_.run ? AsksForTiers() : nullptr;
    const bool sends = view_.run && Sending() && Sending()->needs_tiers;
    if (run || sends) sheet_.Show(root(), context(), {});
    return tiers_.Show(
        root(), context(), run || sends,
        [this, sends, key = run ? run->key : std::string()] {
          if (sends) {
            AskAttached()([](const AttachedController& c) { c.cancelSend(); });
            writes_ = false;
            task_.clear();
          } else if (requests_) {
            requests_->Act([key](const urnet::SidecarRunRequestsViewController& c) { c.cancel(key); });
          }
        },
        [this] { DrawSheet(); });
  }

  void DrawSheet() {
    if (DrawTiers()) return;
    const std::string wanted = WantedSheet();
    if (wanted == "compact" && compacts_ != wanted) *focus_ = view_.run->compact->focus;
    compacts_ = wanted;
    sheet_.Show(root(), context(), wanted);
  }

  // The harnesses' own files that may hold what was redacted in this run.
  SheetParts FilesSheet() {
    SheetParts sheet{.title = Loc("private_files_title"), .leave = Loc("close")};
    sheet.items = settings::HarnessFilesItems(
        *view_.secrets, secretsBusy_,
        {.search =
             [this] {
               AskPrivacy()([version = view_.secrets->version](const settings::PrivacyController& c) {
                 c.searchStores(version, -1);
               });
             },
         .ask =
             [this](const settings::HarnessFilesAsked& asked) {
               filesAsked_ = asked;
               DrawSheet();
             }});
    return sheet;
  }

  SheetParts PartsOf(const std::string& sheet) {
    const AsksRun ask = [this](std::function<void(const RunController&)> act) { OnRun(std::move(act)); };
    if (sheet == "compact") return CompactSheet(*view_.run->compact, focus_, ask);
    if (sheet == "model") return ModelChangeSheet(*view_.run->model_change, ask);
    if (sheet == "disclosure") return DisclosureSheet(*Disclosing(), acts_);
    if (sheet == "request") return RequestSheet(request_);
    if (sheet == "redact") {
      return RedactSheet(*view_.secrets, secretsBusy_, [this](std::function<void(const settings::PrivacyController&)> act) {
        redactedOn_ = view_.secrets->version;
        AskPrivacy()(std::move(act));
      });
    }
    if (sheet == "reach") {
      return ReachSheet(*view_.secrets, [this] {
        redactedOn_.reset();
        inFiles_ = true;
        DrawSheet();
      });
    }
    if (sheet == "files") return FilesSheet();
    if (sheet == "files-ask") {
      auto question = settings::HarnessFilesQuestion(*view_.secrets, *filesAsked_, [this, asked = *filesAsked_] {
        // once, and of the reading that was asked about
        if (!view_.secrets || !settings::StillAsks(*view_.secrets, secretsBusy_, filesAsked_)) return;
        filesAsked_.reset();
        AskPrivacy()([asked](const settings::PrivacyController& c) { c.redactStore(asked.version, asked.index, asked.all); });
        DrawSheet();
      });
      return question ? *std::move(question) : FilesSheet();
    }
    if (sheet == "task") {
      return AttachedSendSheet(Sending(),
                               {.text = task_,
                                .edited =
                                    [this](const std::string& text) {
                                      const bool had = HasTask();
                                      task_ = text;
                                      if (had != HasTask()) DrawSheet();
                                    },
                                .send =
                                    [this] {
                                      AskAttached()([offer = offer_, task = task_](const AttachedController& c) {
                                        c.send(offer, "", "", "", task);
                                      });
                                    }},
                               AskAttached());
    }
    if (sheet == "secrets") {
      return SecretsSheet(*view_.secrets, secretsBusy_, AskPrivacy(), [this] { redactedOn_ = view_.secrets->version; }, [this] {
        deciding_ = false;
        DrawSheet();
        Go("privacy");
      });
    }
    if (sheet == "due") {
      return DueSheet(*changing_, dueMillis_, [this](int64_t dueMillis) { dueMillis_ = dueMillis; },
                      [this] {
                        const urnet::SidecarRunCard card = *std::exchange(changing_, std::nullopt);
                        acts_.deadline([card, due = dueMillis_](const urnet::SidecarRunDeadlineViewController& c) {
                          c.setDue(card.run_id, card.revision, due);
                        });
                        DrawSheet();
                      });
    }
    if (sheet == "output") {
      return OutputSheet(*view_.thread->output, [this, key = view_.thread->output->key](int64_t offset) {
        OnThread([key, offset](const ThreadController& c) { c.readOutput(key, offset); });
      });
    }
    if (const urnet::SidecarBotRunSession* session = Session()) {
      return DetailsSheet(*session, Of(view_.deadline), acts_);
    }
    // a page that opens from the sheet takes its place
    const auto leaving = [this](std::string screen, std::function<std::string()> argument) {
      return [this, screen = std::move(screen), argument = std::move(argument)] {
        details_ = false;
        DrawSheet();
        Go(screen, argument());
      };
    };
    return NextSessionSheet(view_.run->next.value_or(urnet::SidecarBotRunNext{}), ask,
                            {.fallback = leaving("T4", [this] { return AsksFallback(); }),
                             .amplifiers = leaving("T31", [] { return std::string(); })});
  }

  void OnSheetLeft(const std::string& sheet) {
    if (sheet == "compact") {
      OnRun([](const RunController& c) { c.closeCompact(); });
    } else if (sheet == "model") {
      OnRun([](const RunController& c) { c.cancelModel(); });
    } else if (sheet == "disclosure") {
      disclosing_.clear();
    } else if (sheet == "request") {
      request_.clear();
    } else if (sheet == "due") {
      changing_.reset();
    } else if (sheet == "secrets") {
      deciding_ = false;
    } else if (sheet == "task") {
      // one that is on its way goes on
      AskAttached()([](const AttachedController& c) { c.cancelSend(); });
      writes_ = false;
      task_.clear();
    } else if (sheet == "redact") {
      if (view_.secrets) {
        AskPrivacy()([version = view_.secrets->version](const settings::PrivacyController& c) {
          c.confirmPreview(version, false);
        });
        // the sheet is gone before its controller says so
        auto left = std::make_shared<settings::PrivacySnapshot>(*view_.secrets);
        left->now.Preview.reset();
        view_.secrets = left;
      }
    } else if (sheet == "reach") {
      redactedOn_.reset();
    } else if (sheet == "files") {
      inFiles_ = false;
    } else if (sheet == "files-ask") {
      // back to the files
      filesAsked_.reset();
    } else if (sheet == "output") {
      OnThread([](const ThreadController& c) { c.closeOutput(); });
    } else {
      details_ = false;
    }
    // what else waits comes when this one is gone
    DrawSheet();
  }

  bool HasTask() const { return task_.find_first_not_of(" \t\r\n") != std::string::npos; }

  // ---- where it leads ----

  void Go(const std::string& screen, const std::string& argument = {}) { context().open({screen, argument}); }
  // The list opens on the type of task of the session it was opened from.
  void GoToModels() {
    if (Session() && !Session()->task_id.empty()) link_->models()->SetTask(Session()->task_id);
    Go("T4");
  }
  // Another model for where the next session's own fails.
  std::string AsksFallback() {
    return link_->models()->Ask(
        "",
        [this](const std::string& model) {
          OnRun([model](const RunController& c) { c.setFallback(model); });
          details_ = true;
          DrawSheet();
        },
        weak_from_this());
  }

  // A command that was typed for another page, and a first result that is ready.
  void FollowCommands() {
    if (!view_.run) return;
    if (std::exchange(asksScreen_, view_.run->open.has_value()) != view_.run->open.has_value() && asksScreen_) {
      const std::string id = view_.run->open->id;
      const std::string words = view_.run->open->text;
      OnRun([](const RunController& c) { c.screenOpened(); });
      if (id == urnet::SidecarBotCommandModel) GoToModels();
      if (id == urnet::SidecarBotCommandOpen) Go("T9", words);
      // the words of a file to look for, which open nothing by themselves
      if (id == urnet::SidecarBotOpenFile) Go("T44", ArgumentOf({agentId_, words, "", "", "find"}));
      if (id == urnet::SidecarBotCommandSkills) Go("T54", words);
      if (id == urnet::SidecarBotCommandTemplates) Go("T50", words);
    }
    if (const auto& first = view_.run->first_pass; first && firstPassOf_ != first->run_id) {
      firstPassOf_ = first->run_id;
      OnRun([agent = first->agent_id, run = first->run_id](const RunController& c) { c.firstPassTold(agent, run); });
      context().tell(Loc("bot_deadline_ready"));
    }
  }

  // ---- a preview's words, as they would come ----

  void Write(const std::string& words) {
    const auto& rows = ValuesOf(view_.thread->rows);
    if (rows.empty()) return;
    writing_ = dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
    writing_.Interval(std::chrono::milliseconds(60));
    wrote_ = writing_.Tick(winrt::auto_revoke, [this, words, key = rows.back().key,
                                                drawn = int64_t{0}, at = size_t{0}](const auto&, const auto&) mutable {
      const size_t end = words.find(' ', at + 1);
      auto next = std::make_shared<urnet::SidecarThreadSnapshot>(*view_.thread);
      ++next->version;
      next->rows.reset();
      next->list = urnet::SidecarListWindow{};
      next->list->count = next->list->total_count = static_cast<int64_t>(thread_.count());
      urnet::SidecarTextEdit edit;
      edit.key = key;
      edit.append = true;
      edit.text = words.substr(at, end == std::string::npos ? end : end - at);
      next->texts = urnet::SidecarTextEditList{edit};
      DrawThread(next);
      at = end;
      ++drawn;
      if (at != std::string::npos) return;
      writing_.Stop();
      context().tell(winrt::to_hstring(std::to_string(drawn) + " words, " + std::to_string(thread_.drawnCount()) +
                                       " rows drawn"));
    });
    writing_.Start();
  }

  const std::shared_ptr<RunLink> link_;
  RunView view_;
  // the run's controller said something, or that there is none
  bool known_ = false;
  std::string agentId_;
  std::string runId_;
  std::optional<uint64_t> openedFor_;
  Around around_;

  const RunCardActs acts_;
  TypedFields fields_;
  RunHead head_;
  WorkBar work_;
  RedactMenu redact_;
  NamedFilesFound found_;
  const Post main_ = host().MakeLoops().main;
  NamedFiles sampleFiles_;
  ThreadList thread_;
  Composer composer_;
  Conversation talk_;

  // written here and read on the worker, by the next controller
  const std::shared_ptr<KeptText> draft_ = std::make_shared<KeptText>();
  // the type of task the next session is for
  const std::shared_ptr<KeptText> nextTask_ = std::make_shared<KeptText>();
  const std::shared_ptr<std::atomic<int>> opened_ = std::make_shared<std::atomic<int>>(0);
  int draftOf_ = 0;
  int64_t draftVersion_ = 0;
  // what the last snapshot said of the acts on one job or message (TakeActs)
  std::vector<std::string> stopping_;
  int64_t returnedCount_ = 0;

  bool details_ = false;
  // the turn was asked to stop, at this version of the run
  bool isStopping_ = false;
  int64_t stopVersion_ = 0;
  // the secrets found in the run are decided about
  bool deciding_ = false;
  // the reading that something was redacted on, until what it doesn't reach was read
  std::optional<int64_t> redactedOn_;
  // the harnesses' own files, and the question about some of them
  bool inFiles_ = false;
  std::optional<settings::HarnessFilesAsked> filesAsked_;
  bool secretsBusy_ = false;
  // a task for the session that `offer_` names is written, or on its way there
  std::string offer_;
  std::string task_;
  bool writes_ = false;
  bool gave_ = false;
  // the window leaves no room for more than what is read
  bool low_ = false;
  bool short_ = false;
  std::string disclosing_;
  // the delivery's request the person reads whole, "" for none
  std::string request_;
  // the card whose time the person changes, and the time so far
  std::optional<urnet::SidecarRunCard> changing_;
  int64_t dueMillis_ = 0;
  const std::shared_ptr<std::string> focus_ = std::make_shared<std::string>();
  std::string compacts_;
  bool asksScreen_ = false;
  std::string firstPassOf_;

  dispatching::DispatcherQueueTimer writing_{nullptr};
  dispatching::DispatcherQueueTimer::Tick_revoker wrote_;

  ControllerHolder<RunController, urnet::SidecarBotRunSnapshot>* run_ = nullptr;
  ControllerHolder<ThreadController, urnet::SidecarThreadSnapshot>* shown_ = nullptr;
  ControllerHolder<FileNames, FileNames::Nothing>* files_ = nullptr;
  ControllerHolder<urnet::SidecarRunDeadlineViewController, urnet::SidecarRunDeadlineSnapshot>* deadline_ = nullptr;
  ControllerHolder<urnet::SidecarRunQuestionsViewController, urnet::SidecarRunQuestionsSnapshot>* questions_ = nullptr;
  ControllerHolder<urnet::SidecarRunRequestsViewController, urnet::SidecarRunRequestsSnapshot>* requests_ = nullptr;
  ControllerHolder<urnet::SidecarAgentApprovalsViewController, urnet::SidecarAgentApprovalsSnapshot>* approvals_ =
      nullptr;
  ControllerHolder<urnet::SidecarDeliveriesViewController, urnet::SidecarDeliveriesSnapshot>* deliveries_ = nullptr;
  ControllerHolder<urnet::SidecarPlanViewController, urnet::SidecarPlanSnapshot>* plan_ = nullptr;
  ControllerHolder<urnet::SidecarLeftOpenViewController, urnet::SidecarLeftOpenSnapshot>* leftOpen_ = nullptr;
  ControllerHolder<settings::PrivacyController, settings::PrivacySnapshot>* secrets_ = nullptr;
  ControllerHolder<AttachedController, urnet::SidecarAttachedRunsSnapshot>* attached_ = nullptr;
  ControllerHolder<urnet::SidecarCloudUnfinishedViewController, urnet::SidecarCloudUnfinishedSnapshot>* unfinished_ =
      nullptr;
  storage::EnclaveHolder* enclave_ = nullptr;
  storage::EnclaveHolderAsk holderAsk_;
  ControllerHolder<WeeklyController, urnet::SidecarLeftOpenNoticeSnapshot>* weekly_ = nullptr;
  Plans::Listening listening_;
  settings::SettingsWaiting::Listening waiting_;
  // last, so they close while what they draw still stands
  OneSheet sheet_;
  settings::HiddenTextsSheet hidden_;
  TiersOverAct tiers_;
};

}  // namespace

Areas::Factory MakesRun(std::shared_ptr<RunLink> link) {
  return [link = std::move(link)](const ScreenContext& context) {
    auto screen = std::make_shared<RunScreen>(context, link);
    screen->Open();
    return screen;
  };
}

Areas::Factory MakesRunSample(RunSample sample) {
  return [sample = std::move(sample)](const ScreenContext& context) {
    auto screen = std::make_shared<RunScreen>(context, std::make_shared<RunLink>());
    screen->ShowSample(sample);
    return screen;
  };
}

}  // namespace urnw::sidecar::bot
