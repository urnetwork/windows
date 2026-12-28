// The Support tab (S1): the conversation with URnetwork's support, the newest at the
// field. The person's messages and their agents' stand at the end, each agent's under
// its name with how it was sent; support's replies at the start, as plain text with
// nothing in it to press. While there is no sidecar to write with, the form at the foot
// needs none, and the message being written moves to it and back.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <optional>
#include <set>
#include <utility>

#include <winrt/Microsoft.UI.Dispatching.h>

#include "PageContext.h"
#include "Sidecar/Areas/Settings/DisclosureText.h"
#include "Sidecar/Areas/Support/SupportComposer.h"
#include "Sidecar/Areas/Support/SupportDraft.h"
#include "Sidecar/Areas/Support/SupportForm.h"
#include "Sidecar/Areas/Support/SupportImages.h"
#include "Sidecar/Areas/Support/SupportParts.h"
#include "Sidecar/Areas/Support/SupportSheets.h"
#include "Sidecar/Areas/Support/SupportWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/NetworkWatch.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Pickers.h"
#include "Version.h"

namespace urnw::sidecar::support {

namespace dispatching = winrt::Microsoft::UI::Dispatching;
namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using pages::Loc;

namespace {

using Message = urnet::SidecarSupportRow;
using FormController = urnet::SidecarSupportFormViewController;
using FormSnapshot = urnet::SidecarSupportFormSnapshot;
using Automatic = urnet::SidecarSupportAutomaticViewController;
using AutomaticSnapshot = urnet::SidecarSupportAutomaticSnapshot;

constexpr double kEdge = kit::kSpaceL;
// how long after a key the message is put by, for the next controller
constexpr std::chrono::milliseconds kKeepDelay{1000};

class SupportScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit SupportScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("support")),
        list_(
            Loc("support"), Loc("load_failed"),
            {.makeRow =
                 [this] {
                   return std::make_shared<MessageRow>(
                       [this](MessageRow& row, const kit::RowPlace& at) { DrawMessage(row, at); });
                 },
             .group = [this](const Message& message) { return DayOf(message); },
             .title = [this](const Message& message) { return DayTitle(message); }},
            {.loadOlder = [this] { Act([](const Controller& c) { c.loadOlder(); }); },
             .loadNewer = [this] { Act([](const Controller& c) { c.loadNewer(); }); },
             .atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewest(at); }); },
             .inSight = [this](const std::vector<std::string>& keys) { See(keys); }},
            NewestAt::End),
        composer_(ComposerActs()),
        form_({.draft = [this](std::string draft) { ActForm([draft](const FormController& c) { c.setDraft(draft); }); },
               .send = [this] { ActForm([](const FormController& c) { c.send(); }); }}),
        images_(SupportImages::Make()),
        ask_([this](std::function<void(const Controller&)> act) { Act(std::move(act)); }) {
    BuildBody();
    keeping_ = dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
    keeping_.Interval(kKeepDelay);
    keeping_.IsRepeating(false);
    keepTick_ = keeping_.Tick(winrt::auto_revoke, [this](const auto&, const auto&) { Keep(); });
    // the message being written outlives its controller, for the same person alone: the
    // sdk's own `restore` refuses it for another
    Open([images = images_, kept = kept_, opened = opened_, giveDevice = host().LogDeviceGiver()](
             const urnet::Sidecar& sidecar, const urnet::Api& api) {
      Controller controller = sidecar.openSupportViewController(api);
      if (controller) {
        controller.setFileRoot(images->directory());
        // this app's own logs are on the disk already, and the service gives its by itself
        controller.setDeviceLogsHost([] { return std::string(); });
        giveDevice(controller);
        Restore(controller, *kept);
      }
      ++*opened;
      return controller;
    });
    automaticHolder_ = &Hold<Automatic, AutomaticSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openSupportAutomaticViewController(api); },
        [this](const AutomaticSnapshot* automatic) {
          automatic_ = automatic ? std::optional(*automatic) : std::nullopt;
          if (open_ == "agents") ShowSheet();
        });
    SetHostFoot(form_.root());
    formSized_ = root().SizeChanged(winrt::auto_revoke, [this](const auto&, const xaml::SizeChangedEventArgs& args) {
      form_.Fit(args.NewSize().Height);
    });
    ShowForm();
  }

  ~SupportScreen() override { keeping_.Stop(); }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (!snapshot) {
      shown_.reset();
      // the next controller counts from 0, and hasn't heard what is in view
      scrolled_ = 0;
      inView_ = {};
      ShowHead();
      SetComposer(false);
      ShowAgentsMenu(false);
      ShowSheet();
      return;
    }
    const std::vector<std::string> busy = shown_ ? ValuesOf(shown_->busy_ids) : std::vector<std::string>{};
    const bool wrote = Writes();
    shown_ = *snapshot;
    // the list holds the rows; what is kept here is all but them
    shown_->rows.reset();
    ShowHead();
    list_.Show(snapshot->list, snapshot->rows);
    if (std::exchange(scrolled_, snapshot->scroll_version) < snapshot->scroll_version) {
      list_.view().GoTo(snapshot->scroll_key);
    }
    SayInView();
    if (busy != ValuesOf(shown_->busy_ids) || wrote != Writes()) list_.Redraw();
    ShowComposer();
    ShowAgentsMenu(snapshot->agents && snapshot->agents->known);
    ShowSheet();
    Sweep();
  }
  // What was typed since the last Keep goes with the rest, to the form where there is one.
  void OnLeavingSidecar() override {
    keeping_.Stop();
    // the next controller hears both again
    inView_ = {};
    noticeOpened_.clear();
    Act([kept = kept_, main = host().MakeLoops().main, weak = weak_from_this(), this](const Controller& c) {
      kept->Put(c.save());
      main([weak, this] {
        if (weak.lock()) ActForm([kept = kept_](const FormController& form) { Restore(form, *kept); });
      });
    });
  }
  void OnShell() override { ShowForm(); }
  void OnSight(const Sight& sight) override {
    const bool was = std::exchange(inSight_, sight.shown);
    if (was && !inSight_) ProposedDraft().clear();
    TakeProposed();
  }

 private:
  // What another page wrote for the person goes into the field that is there now.
  void TakeProposed() {
    if (!inSight_ || ProposedDraft().empty()) return;
    if (shown_ && composerPlace_.Visibility() == xaml::Visibility::Visible && !shown_->sending) {
      const std::string draft = WithProposed(composer_.Draft(), std::exchange(ProposedDraft(), {}));
      composer_.SetDraft(draft);
      ComposerActs().draft(draft);
    } else if (formShows_) {
      const std::string draft = WithProposed(form_.Draft(), std::exchange(ProposedDraft(), {}));
      form_.SetDraft(draft);
      ActForm([draft](const FormController& c) { c.setDraft(draft); });
    }
  }

  // ---- the form ----

  template <class Taker>
  static void Restore(const Taker& controller, KeptMessage& kept) {
    const std::string message = kept.Take();
    if (!message.empty()) controller.restore(message);
  }

  void ActForm(std::function<void(const FormController&)> act) {
    if (formHolder_) formHolder_->Act(std::move(act));
  }

  // Whether there is one, and why, is the sdk's to say.
  void ShowForm() {
    const std::string& reason = host().daemon().helpReasonId;
    if (reason_ == reason) return;
    const bool opens = reason_.empty();
    reason_ = reason;
    if (reason_.empty()) {
      EndForm();
      return;
    }
    if (opens) OpenForm();
    ActForm([reason](const FormController& c) { c.setReason(reason); });
  }

  void OpenForm() {
    const auto open = [kept = kept_, opened = formOpened_](const urnet::Api& api) {
      FormController controller = api.openSidecarSupportFormViewController(version::kString);
      if (controller) {
        controller.setOffline(HasNoNetwork());
        Restore(controller, *kept);
      }
      ++*opened;
      return controller;
    };
    if (formHolder_) {
      formHolder_->Open([openApi = host().ApiOpener(), open] {
        const urnet::Api api = openApi();
        return api ? open(api) : FormController{};
      });
    } else {
      formHolder_ = &HoldWithoutSidecar<FormController, FormSnapshot>(
          open, [this](const FormSnapshot* snapshot) { DrawForm(snapshot); });
    }
    network_ = std::make_unique<NetworkWatch>(host().MakeLoops().main, [this] {
      ActForm([](const FormController& c) { c.setOffline(HasNoNetwork()); });
    });
  }

  // Its message goes to the conversation, which may have opened before this is saved.
  void EndForm() {
    network_.reset();
    ActForm([kept = kept_, main = host().MakeLoops().main, weak = weak_from_this(), this](const FormController& c) {
      kept->Put(c.save());
      main([weak, this] {
        if (weak.lock()) Act([kept = kept_](const Controller& chat) { Restore(chat, *kept); });
      });
    });
    if (formHolder_) formHolder_->Close();
    formShows_ = false;
    form_.Hide();
  }

  void DrawForm(const FormSnapshot* snapshot) {
    formShows_ = snapshot != nullptr;
    if (!snapshot) {
      form_.Hide();
      return;
    }
    const int opened = *formOpened_;
    if (opened != formDraftOf_ || formDraftVersion_ < snapshot->draft_version) {
      formDraftOf_ = opened;
      formDraftVersion_ = snapshot->draft_version;
      form_.SetDraft(snapshot->draft);
    }
    form_.Show(*snapshot);
    TakeProposed();
  }

  // The search and the filters stay at the top, while a short conversation stands by
  // the field.
  void BuildBody() {
    LoadLook();
    controls::RowDefinition top;
    controls::RowDefinition foot;
    top.Height(xaml::GridLengthHelper::Auto());
    foot.Height(xaml::GridLengthHelper::Auto());
    body_.RowDefinitions().Append(top);
    body_.RowDefinitions().Append(controls::RowDefinition());
    body_.RowDefinitions().Append(foot);
    head_ = kit::Column::MakeHead();
    headPlace_.Child(head_->root());
    list_.view().StandAtFoot();
    controls::Grid::SetRow(list_.root(), 1);
    composerPlace_.Padding(xaml::ThicknessHelper::FromLengths(kEdge, kit::kSpaceS, kEdge, kEdge));
    composerPlace_.Child(composer_.root());
    composerPlace_.Visibility(xaml::Visibility::Collapsed);
    controls::Grid::SetRow(composerPlace_, 2);
    body_.Children().Append(headPlace_);
    body_.Children().Append(list_.root());
    body_.Children().Append(composerPlace_);
    bodySized_ = body_.SizeChanged(winrt::auto_revoke, [this](const auto&, const xaml::SizeChangedEventArgs& args) {
      composer_.Fit(args.NewSize().Height);
    });
    SetBody(body_);
  }

  // ---- the conversation ----

  void ShowHead() {
    std::vector<kit::Item> items;
    if (!shown_) {
      items.push_back(ReadItem(nullptr, {.failed = std::wstring(Loc("load_failed"))}));
      DrawHead(std::move(items));
      return;
    }
    const Snapshot& now = *shown_;
    if (now.shows_filters) {
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("support_search"),
                                           .query = winrt::to_hstring(now.query),
                                           .changed = [this](std::string query) {
                                             Act([query](const Controller& c) { c.search(query); });
                                           }}});
      AddFilters(items);
    }
    // support isn't there to write to: why, and the survey while it isn't open yet
    if (now.read && now.read->state == urnet::SidecarReadUnavailable) {
      const hstring why = ClosedWords(now.read->error_id);
      items.push_back(why.empty() ? MessageItem("closed", Loc("support_not_open"),
                                                kit::Action{.label = Loc("settings_rate_urnetwork"),
                                                            .run =
                                                                [this] {
                                                                  context().follow(Section::Account,
                                                                                   {{"settings"}, {"support"}});
                                                                }})
                                  : MessageItem("closed", why));
    } else {
      const bool filtered = now.shows_filters || !now.filter_status_id.empty();
      items.push_back(ReadItem(&now, {.empty = std::wstring(filtered ? Loc("support_no_matches")
                                                                     : Loc("support_empty_line")),
                                      .failed = std::wstring(Loc("load_failed"))}));
    }
    DrawHead(std::move(items));
  }

  // As far under the title as any page's first part. The conversation alone goes up to
  // the title.
  void DrawHead(std::vector<kit::Item> items) {
    head_->Show(std::move(items));
    headPlace_.Padding(xaml::ThicknessHelper::FromLengths(kEdge, head_->empty() ? 0 : kEdge, kEdge, 0));
  }

  // The states items stand at, each with how many.
  void AddFilters(std::vector<kit::Item>& items) {
    if (!shown_->counts) return;
    const urnet::SidecarSupportCounts& counts = *shown_->counts;
    kit::Filters filters;
    for (const auto& [status, count] : std::initializer_list<std::pair<std::string, int64_t>>{
             {urnet::SidecarSupportStatusReceived, counts.received_count},
             {urnet::SidecarSupportStatusInProgress, counts.in_progress_count},
             {urnet::SidecarSupportStatusFixed, counts.fixed_count},
             {urnet::SidecarSupportStatusNotPlanned, counts.not_planned_count},
             {urnet::SidecarSupportStatusClosed, counts.closed_count}}) {
      if (count <= 0) continue;
      filters.filters.push_back(
          {status, StatusWords(status) + L" " + CountText(count), shown_->filter_status_id == status});
    }
    if (filters.filters.empty()) return;
    filters.toggled = [this](const std::string& status, bool on) {
      Act([status = on ? status : std::string()](const Controller& c) { c.setFilter(status); });
    };
    items.push_back({.key = "filters", .part = std::move(filters)});
  }

  std::string DayOf(const Message& message) const { return winrt::to_string(DayTitle(message)); }
  hstring DayTitle(const Message& message) const {
    return shown_ && shown_->shows_days ? DayWords(message.at_millis) : hstring{};
  }

  bool Writes() const {
    return shown_ && (shown_->composer_id == urnet::SidecarSupportComposerOpen ||
                      shown_->composer_id == urnet::SidecarSupportComposerAsksFirst);
  }

  bool Busy(const Message& message) const {
    if (!shown_) return false;
    const std::vector<std::string>& ids = ValuesOf(shown_->busy_ids);
    const auto has = [&ids](const std::string& id) {
      return !id.empty() && std::find(ids.begin(), ids.end(), id) != ids.end();
    };
    return has(message.client_ref) || has(message.entry);
  }

  void DrawMessage(MessageRow& row, const kit::RowPlace& at) {
    const Message& message = list_.At(at.index);
    std::vector<hstring> sent;
    for (const auto& file : ValuesOf(message.files)) {
      sent.push_back(FactsLine({NameText(file.name), SizeText(file.byte_count)}));
    }
    if (message.has_bundle) {
      const int64_t events = message.bundle_event_count;
      sent.push_back(FactsLine({Loc("support_attach_bundle"), SayCount("support_bundle_events", events, events)}));
    }
    const bool ends = message.ends_item || !message.outbox_id.empty();
    row.Set(message, at.title, sent, ends ? FootOf(message) : MessageRow::Foot{});
  }

  MessageRow::Foot FootOf(const Message& message) {
    MessageRow::Foot foot;
    foot.number = NumberText(message.entry);
    if (message.outbox_id.empty()) {
      foot.status = StatusWords(message.status_id, message.fixed_version);
      foot.tone = StatusTone(message.status_id);
    } else if (message.outbox_id == urnet::SidecarSupportOutboxNotSent) {
      foot.status = Loc("support_status_not_sent");
      foot.tone = kit::Tone::Danger;
    } else if (message.outbox_id == urnet::SidecarSupportOutboxApproval) {
      foot.status = Loc("waiting_for_approval");
      foot.tone = kit::Tone::Caution;
    } else {
      foot.status = Loc("support_status_sending");
    }
    foot.busy = Busy(message);
    foot.menuName =
        message.entry.empty() ? Loc("more_options") : Say("support_item_actions", InSentence(message.entry));
    foot.menu = MenuOf(message);
    return foot;
  }

  std::vector<kit::Action> MenuOf(const Message& message) {
    std::vector<kit::Action> menu;
    const std::string entry = message.entry;
    const std::string sent = message.client_ref;
    if (message.can_resend) {
      menu.push_back({.label = Loc("burner_send_again"),
                      .run = [this, sent] { Act([sent](const Controller& c) { c.resend(sent); }); }});
    }
    if (message.can_reply && Writes()) {
      menu.push_back({.label = Say("support_reply_on", InSentence(entry)),
                      .run = [this, entry] { Act([entry](const Controller& c) { c.replyTo(entry); }); }});
    }
    if (message.can_discard) {
      menu.push_back(Asked(Loc("burner_discard_title"), Loc("support_discard_text"), Loc("burner_discard"),
                           [this, sent] { Act([sent](const Controller& c) { c.discard(sent); }); }));
    }
    if (message.can_delete) {
      menu.push_back(Asked(Say("support_delete_title", InSentence(entry)), Loc("support_delete_text"), Loc("delete"),
                           [this, entry] { Act([entry](const Controller& c) { c.delete_(entry); }); }));
    }
    return menu;
  }

  // A menu's entry for what can't be undone.
  kit::Action Asked(const hstring& title, const hstring& text, const hstring& label, std::function<void()> run) {
    const kit::Question question{
        .title = title, .text = text, .action = {.label = label, .run = std::move(run), .danger = true}};
    return {.label = label, .run = [this, question] { Ask(question); }, .danger = true};
  }

  // Which unread replies the person has in front of them.
  void See(const std::vector<std::string>& keys) {
    seen_ = keys.empty() ? std::pair<std::string, std::string>{} : std::pair{keys.front(), keys.back()};
    SayInView();
    for (const std::string& key : keys) {
      const Message* message = list_.Find(key);
      if (!message || !message->unread) continue;
      Act([key](const Controller& c) { c.markSeen(key); });
    }
  }

  // The first and the last row in view: without them the sdk has no link to a reply that
  // is loaded already.
  void SayInView() {
    if (!shown_ || seen_ == inView_) return;
    inView_ = seen_;
    Act([seen = seen_](const Controller& c) { c.setVisible(seen.first, seen.second); });
  }

  // ---- writing ----

  SupportComposer::Acts ComposerActs() {
    return {.draft =
                [this](std::string draft) {
                  Act([draft = std::move(draft)](const Controller& c) { c.setDraft(draft); });
                  // again from its start
                  keeping_.Stop();
                  keeping_.Start();
                },
            .send = [this] { Act([](const Controller& c) { c.send(); }); },
            .notice =
                [this] {
                  wantsNotice_ = true;
                  left_.clear();
                  ShowSheet();
                },
            .attach = [this] { Act([](const Controller& c) { c.openAttach(); }); },
            .unread = [this] { Act([](const Controller& c) { c.showUnread(); }); },
            .refresh = [this] { Refresh(); },
            .clearReply = [this] { Act([](const Controller& c) { c.clearReply(); }); },
            .removeFile =
                [this](std::string key) { Act([key = std::move(key)](const Controller& c) { c.removeFile(key); }); },
            .removeBundle = [this] { Act([](const Controller& c) { c.removeBundle(); }); }};
  }

  void SetComposer(bool shows) {
    composerPlace_.Visibility(shows ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
  }

  void ShowComposer() {
    const Snapshot& now = *shown_;
    const bool shows = !now.composer_id.empty() && now.composer_id != urnet::SidecarSupportComposerHidden;
    SetComposer(shows);
    if (!shows) return;
    // a draft of another controller, or of a newer version, is the sdk's to say
    const int opened = *opened_;
    if (opened != draftOf_ || draftVersion_ < now.draft_version) {
      draftOf_ = opened;
      draftVersion_ = now.draft_version;
      composer_.SetDraft(now.draft);
    }
    composer_.Show(now);
    TakeProposed();
  }

  // Puts the message by, on the worker.
  void Keep() {
    Act([kept = kept_](const Controller& c) { kept->Put(c.save()); });
  }

  // ---- the sheets ----

  void ShowAgentsMenu(bool shows) {
    if (std::exchange(hasMenu_, shows) == shows) return;
    std::vector<kit::Action> menu;
    if (shows) {
      menu.push_back({.label = Loc("support_agents"), .run = [this] {
                        wantsAgents_ = true;
                        left_.clear();
                        ShowSheet();
                      }});
    }
    page().SetMenu(std::move(menu));
  }

  // Which sheet the snapshot, or the person, wants open. "" for none.
  std::string WantedSheet() {
    if (!shown_) {
      wantsNotice_ = wantsAgents_ = noticeAsked_ = false;
      return {};
    }
    const Snapshot& now = *shown_;
    // one that asked closes by itself once the person has said they understand
    if (noticeAsked_ && now.notice && now.notice->acknowledged) wantsNotice_ = noticeAsked_ = false;
    if (now.asks_secret) return "secret";
    if (now.device_logs && now.device_logs->state_id == urnet::SidecarSupportDeviceLogsShown) return "logs";
    if (now.attach_open || now.bundle) return "attach";
    if (now.notice && (wantsNotice_ || now.notice_waits)) return "notice";
    if (wantsAgents_ && now.agents && now.agents->known) return "agents";
    if (now.erasure && !now.erasure->state_id.empty()) return "erasure";
    return {};
  }

  LogPartReader LogPart() {
    return [this, weak = weak_from_this()](int64_t index, std::function<void(const std::string&)> then) {
      if (!weak.lock()) return;
      Query<std::string>([index](const Controller& c) { return c.deviceLogsPart(index); }, std::move(then));
    };
  }

  SheetParts PartsOf(const std::string& sheet) {
    const Snapshot& now = *shown_;
    if (sheet == "secret") return SecretSheet(now, ask_);
    if (sheet == "logs") return DeviceLogsSheet(*now.device_logs, logsShown_, LogPart(), ask_);
    if (sheet == "notice") return NoticeSheet(now, ask_);
    if (sheet == "agents") {
      return AgentsSheet(now, ask_, automatic_, [this](bool on) {
        automaticHolder_->Act([on](const Automatic& c) { c.set(on); });
      });
    }
    if (sheet == "erasure") return ErasureSheet(*now.erasure, ask_);
    attach_.pick = [this] { Pick(); };
    attach_.showPicture = [this](const std::string& key) {
      attach_.picture = key;
      ShowSheet();
    };
    return AttachSheet(now, attach_, ask_);
  }

  // Opens the sheet that is wanted, draws the one that is open, and closes one that
  // no longer is.
  void ShowSheet() {
    const std::string wanted = WantedSheet();
    // the person closed it, and the snapshot that says so is still to come
    if (wanted != left_) left_.clear();
    if (!open_.empty() && open_ != wanted) {
      sheet_.Close();
      open_.clear();
    }
    if (wanted.empty() || wanted == left_) return;
    if (open_.empty()) {
      open_ = wanted;
      attach_.picture.clear();
      attach_.pickFailed = false;
      noticeAsked_ = wanted == "notice" && !shown_->notice->acknowledged;
      if (wanted == "logs") ++logsShown_;
    }
    if (wanted == "notice") TellNoticeOpened(*shown_->notice);
    sheet_.Show(root(), context(), PartsOf(wanted), [this, wanted] { OnSheetLeft(wanted); });
  }

  // The person closed it, or another dialog stood in its place.
  void OnSheetLeft(const std::string& sheet) {
    open_.clear();
    left_ = sheet;
    if (sheet == "secret") {
      Act([](const Controller& c) { c.keepEditing(); });
    } else if (sheet == "logs") {
      // back to what is attached, which stays as it was
      Act([](const Controller& c) { c.closeDeviceLogs(); });
    } else if (sheet == "attach") {
      Act([](const Controller& c) {
        c.closeBundle();
        c.closeAttach();
      });
    } else if (sheet == "notice") {
      wantsNotice_ = noticeAsked_ = false;
      Act([](const Controller& c) { c.closeNotice(); });
    } else if (sheet == "agents") {
      wantsAgents_ = false;
    } else if (sheet == "erasure") {
      Act([](const Controller& c) { c.closeErasure(); });
    }
    // what else waits comes when this one is gone
    ShowSheet();
  }

  // Exactly the text on screen is the one that is seen.
  void TellNoticeOpened(const urnet::SidecarDisclosureText& notice) {
    const std::string edition = std::to_string(notice.text_version) + "/" + std::to_string(notice.text_revision) +
                                "/" + notice.locale;
    if (std::exchange(noticeOpened_, edition) == edition) return;
    Act([version = notice.text_version, revision = notice.text_revision, locale = notice.locale](const Controller& c) {
      c.openedNotice(version, revision, locale);
    });
  }

  // ---- the pictures ----

  void Pick() {
    if (attach_.picking) return;
    PickFiles([this, weak = weak_from_this()](std::vector<PickedFile> files) {
      if (!weak.lock()) return;
      std::vector<std::wstring> paths;
      for (PickedFile& file : files) paths.push_back(std::move(file.path));
      CopyIn(std::move(paths));
    });
  }

  void CopyIn(std::vector<std::wstring> paths) {
    attach_.picking = true;
    attach_.pickFailed = false;
    ShowSheet();
    images_->CopyIn(std::move(paths), host().MakeLoops().main,
                    [this, weak = weak_from_this()](const std::vector<PickedImage>& picked, size_t failedCount) {
                      if (!weak.lock()) return;
                      attach_.picking = false;
                      attach_.pickFailed = 0 < failedCount;
                      for (const PickedImage& image : picked) {
                        Act([image](const Controller& c) { c.addFile(image.name, image.path); });
                      }
                      ShowSheet();
                    });
  }

  // Deletes the copies that no message names.
  void Sweep() {
    if (shown_->sending || shown_->selection_busy || attach_.picking) return;
    std::set<std::string> named;
    for (const auto* attachments : {&shown_->attached, &shown_->selection}) {
      if (!*attachments) continue;
      for (const auto& file : ValuesOf((*attachments)->files)) named.insert(file.path);
    }
    if (swept_ && *swept_ == named) return;
    swept_ = named;
    images_->Sweep(std::move(named));
  }

  std::optional<Snapshot> shown_;  // without its rows
  // how often this computer's logs were opened to be read
  int logsShown_ = 0;
  // the last of the sdk's asks to go to a row that was followed
  int64_t scrolled_ = 0;
  // the first and the last row in view, and those the controller was told of
  std::pair<std::string, std::string> seen_;
  std::pair<std::string, std::string> inView_;
  controls::Grid body_;
  xaml::FrameworkElement::SizeChanged_revoker bodySized_;
  controls::Border headPlace_;
  std::shared_ptr<kit::Column> head_;
  RowList<Message> list_;
  controls::Border composerPlace_;
  SupportComposer composer_;
  bool hasMenu_ = false;

  const std::shared_ptr<KeptMessage> kept_ = std::make_shared<KeptMessage>();
  // how many controllers were opened, so a draft is known to be another one's
  const std::shared_ptr<std::atomic<int>> opened_ = std::make_shared<std::atomic<int>>(0);
  int draftOf_ = 0;
  int64_t draftVersion_ = 0;
  dispatching::DispatcherQueueTimer keeping_{nullptr};
  dispatching::DispatcherQueueTimer::Tick_revoker keepTick_;

  bool inSight_ = false;
  // why there is no sidecar, as the form was told: "" while there is no form
  std::string reason_;
  SupportForm form_;
  bool formShows_ = false;
  ControllerHolder<FormController, FormSnapshot>* formHolder_ = nullptr;
  xaml::FrameworkElement::SizeChanged_revoker formSized_;
  std::unique_ptr<NetworkWatch> network_;
  const std::shared_ptr<std::atomic<int>> formOpened_ = std::make_shared<std::atomic<int>>(0);
  int formDraftOf_ = 0;
  int64_t formDraftVersion_ = 0;

  const std::shared_ptr<SupportImages> images_;
  std::optional<std::set<std::string>> swept_;

  const Asks ask_;
  // the sheet that is open, and the one the person closed last
  std::string open_;
  std::string left_;
  AttachView attach_;
  bool wantsNotice_ = false;
  // the notice that is open asks to be agreed to
  bool noticeAsked_ = false;
  std::string noticeOpened_;
  bool wantsAgents_ = false;
  // whether failures are reported by themselves, in the same sheet
  ControllerHolder<Automatic, AutomaticSnapshot>* automaticHolder_ = nullptr;
  std::optional<AutomaticSnapshot> automatic_;
  // last, so it closes while what it draws still stands
  SheetSlot sheet_;
};

// ---- previews ------------------------------------------------------------------

Snapshot Sample(int count) {
  Snapshot snapshot;
  snapshot.read = SampleRead(count ? "content" : "empty");
  snapshot.composer_id = urnet::SidecarSupportComposerOpen;
  snapshot.file_max_count = 3;
  snapshot.notice = SampleDisclosure();
  snapshot.notice->summary = "URnetwork's support team reads what you send. An AI agent helps sort and answer.";
  snapshot.notice->acknowledged = true;
  snapshot.agents = urnet::SidecarSupportAgents{};
  snapshot.agents->known = true;
  snapshot.shows_days = count > 12;
  urnet::SidecarSupportCounts counts;
  if (count > 100) {
    snapshot.shows_filters = true;
    counts.received_count = 3;
    counts.in_progress_count = counts.fixed_count = count / 6;
  }
  snapshot.counts = counts;
  urnet::SidecarSupportRowList rows;
  for (int i = 0; i < count; ++i) {
    const int part = i % 3;
    Message message;
    message.key = std::to_string(i);
    message.kind_id = urnet::SidecarSupportRowMessage;
    message.entry = std::to_string(100170 + i / 3);
    message.at_millis = 1'766'000'000'000 + static_cast<int64_t>(i) * 9'000'000;
    message.shows_sender = part != 0;
    if (part == 0) {
      message.sender_id = urnet::SidecarSupportSenderYou;
      message.text = "The app asks me to sign in again each morning, on the laptop alone.";
    } else if (part == 1) {
      message.sender_id = urnet::SidecarSupportSenderAgentApproved;
      message.agent_name = "fix-login";
      message.text = "The session token's refresh failed at 08:02 with a clock 4 minutes behind.";
      message.has_bundle = true;
      message.bundle_event_count = 214;
    } else {
      message.sender_id = urnet::SidecarSupportSenderSupport;
      message.text =
          "Thank you. The clock is the cause: your laptop falls behind while it sleeps. We made the check allow for "
          "that, and it is in the next version.";
      message.ends_item = message.can_reply = message.can_delete = true;
      message.status_id = i % 2 ? urnet::SidecarSupportStatusInProgress : urnet::SidecarSupportStatusFixedNext;
    }
    rows.push_back(message);
  }
  SampleRows(snapshot.list, snapshot.rows, std::move(rows));
  return snapshot;
}

Snapshot SampleOutbox() {
  Snapshot snapshot = Sample(3);
  Message waiting;
  waiting.key = "o1";
  waiting.kind_id = urnet::SidecarSupportRowOutbox;
  waiting.sender_id = urnet::SidecarSupportSenderYou;
  waiting.text = "It happened again today.";
  waiting.outbox_id = urnet::SidecarSupportOutboxNotSent;
  waiting.client_ref = "c1";
  waiting.can_resend = waiting.can_discard = true;
  urnet::SidecarSupportRowList rows = *snapshot.rows;
  rows.push_back(waiting);
  SampleRows(snapshot.list, snapshot.rows, std::move(rows));
  snapshot.banner_id = urnet::SidecarSupportBannerUnreached;
  snapshot.reply_entry = "100170";
  snapshot.draft = "Here is what the log says.\nIt began on Monday.";
  snapshot.draft_version = 1;
  snapshot.can_send = true;
  snapshot.refusal_id = urnet::SidecarSupportRefusedRate;
  snapshot.retry_at_millis = 1'766'000'000'000;
  snapshot.attached = urnet::SidecarSupportAttachments{};
  snapshot.attached->bundle_checked = true;
  return snapshot;
}

// The page where ur couldn't start.
class FormPreview final : public Screen {
 public:
  FormPreview(const ScreenContext& context, const FormSnapshot& sample)
      : Screen(context, Loc("support")),
        why_(kit::Column::Make()),
        form_({.draft = [](std::string) {}, .send = [] {}}) {
    ShowsWithoutSidecar();
    DaemonView daemon;
    daemon.state = "unavailable";
    daemon.reasonId = "start_failed";
    daemon.actionId = "retry";
    const auto nothing = [](const std::string&) {};
    why_->Show(HostStateItems(daemon, {.act = nothing, .open = nothing}));
    form_.SetDraft(sample.draft);
    form_.Show(sample);
    sized_ = root().SizeChanged(winrt::auto_revoke, [this](const auto&, const xaml::SizeChangedEventArgs& args) {
      form_.Fit(args.NewSize().Height);
    });
    SetBody(OverFoot(why_->root(), form_.root()));
  }

 private:
  const std::shared_ptr<kit::Column> why_;
  SupportForm form_;
  xaml::FrameworkElement::SizeChanged_revoker sized_;
};

void AddFormSamples(Areas& areas) {
  const auto add = [&areas](const char* name, const FormSnapshot& sample) {
    areas.AddPreview(name, {.section = Section::Support, .first = [sample](const ScreenContext& context) {
                              return std::make_shared<FormPreview>(context, sample);
                            }});
  };
  FormSnapshot empty;
  empty.state_id = urnet::SidecarSupportFormWriting;
  empty.attached = "start: start_failed, app: 2026.12.24";
  add("support-form", empty);
  FormSnapshot written = empty;
  written.draft = "Burner and Bot say that they can't start since this morning.";
  written.can_send = true;
  add("support-form-written", written);
  FormSnapshot offline = written;
  offline.offline = true;
  offline.can_send = false;
  add("support-form-offline", offline);
  FormSnapshot sending = written;
  sending.state_id = urnet::SidecarSupportFormSending;
  sending.can_send = false;
  add("support-form-sending", sending);
  FormSnapshot failed = written;
  failed.error_id = urnet::SidecarSupportFormErrorFailed;
  add("support-form-failed", failed);
  FormSnapshot unsure = written;
  unsure.error_id = urnet::SidecarSupportFormErrorUnknown;
  add("support-form-unsure", unsure);
  FormSnapshot sent = empty;
  sent.state_id = urnet::SidecarSupportFormSent;
  add("support-form-sent", sent);
}

void AddSamples(Areas& areas) {
  AddFormSamples(areas);
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    areas.AddPreview(name, {.section = Section::Support, .first = MakesSample<SupportScreen>(sample)});
  };
  add("support-talk", Sample(6));
  add("support-many", Sample(150));
  Snapshot unread = Sample(150);
  unread.counts->unread_count = 2;
  unread.unread.emplace().direction_id = urnet::SidecarSupportUnreadUp;
  add("support-unread", unread);
  add("support-empty", Sample(0));
  add("support-outbox", SampleOutbox());

  Snapshot first = Sample(0);
  first.composer_id = urnet::SidecarSupportComposerAsksFirst;
  first.notice->acknowledged = false;
  add("support-first", first);
  first.notice_waits = true;
  add("support-notice", first);

  Snapshot off;
  off.read = SampleRead("unavailable");
  add("support-not-open", off);
  Snapshot closed = Sample(3);
  closed.composer_id = urnet::SidecarSupportComposerClosed;
  closed.closed_reason_id = urnet::SidecarSupportClosedByNetwork;
  add("support-closed", closed);

  Snapshot attach = Sample(3);
  attach.attach_open = true;
  attach.selection = urnet::SidecarSupportAttachments{};
  attach.selection->bundle_checked = true;
  attach.selection->checked_count = 1;
  add("support-attach", attach);
  Snapshot bundle = attach;
  bundle.bundle = urnet::SidecarSupportBundle{};
  bundle.bundle->read = SampleRead("content");
  bundle.bundle->event_count = 214;
  bundle.bundle->omitted_count = 12;
  for (int i = 0; i < 60; ++i) {
    bundle.bundle->text += "2026-12-22T08:02:11Z session refresh failed: clock skew 241s\n";
  }
  add("support-bundle", bundle);
  Snapshot logs = attach;
  logs.device_logs = urnet::SidecarSupportDeviceLogs{};
  logs.device_logs->state_id = urnet::SidecarSupportDeviceLogsAdded;
  logs.device_logs->byte_count = 186'400;
  logs.device_logs->can_add = true;
  add("support-logs-added", logs);
  logs.device_logs->state_id = urnet::SidecarSupportDeviceLogsFailed;
  add("support-logs-failed", logs);
  Snapshot erase = Sample(3);
  erase.erasure = urnet::SidecarSupportErasure{};
  erase.erasure->state_id = urnet::SidecarSupportErasureOffered;
  erase.erasure->entry = "100170";
  erase.erasure->team_keeps_row = true;
  add("support-erase", erase);
  erase.erasure->state_id = urnet::SidecarSupportErasureRuns;
  erase.erasure->waits = true;
  add("support-erase-waits", erase);
  erase.erasure->state_id = urnet::SidecarSupportErasureDone;
  erase.erasure->waits = false;
  erase.erasure->unread_count = 2;
  add("support-erase-unread", erase);
  Snapshot secret = Sample(3);
  secret.asks_secret = true;
  secret.secret_file_name = "settings.txt";
  add("support-secret", secret);
}

}  // namespace

}  // namespace urnw::sidecar::support

namespace urnw::sidecar {

void AddSupport(Areas& areas) {
  areas.AddScreen("S1", MakesScreen<support::SupportScreen>());
  support::AddSamples(areas);
}

}  // namespace urnw::sidecar
