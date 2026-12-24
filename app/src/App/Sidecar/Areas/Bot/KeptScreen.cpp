// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/KeptScreen.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/GitWords.h"
#include "Sidecar/Areas/Settings/ApprovalParts.h"
#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

using kit::hstring;
using pages::Loc;

namespace {

using Controller = urnet::SidecarKeptViewController;
using Snapshot = urnet::SidecarKeptSnapshot;
using Folder = urnet::SidecarKeptFolder;
using Repository = urnet::SidecarKeptRepository;
using Push = urnet::SidecarKeptPush;

// Why an act on a folder was refused: its own reasons, else a git host's.
hstring RefusalWords(const std::string& id) {
  if (id == urnet::SidecarKeptRefusedBusy) return Loc("kept_refused_busy");
  if (id == urnet::SidecarKeptRefusedNotListed) return Loc("kept_refused_not_listed");
  if (id == urnet::SidecarKeptRefusedNothing) return Loc("kept_refused_nothing");
  if (id == urnet::SidecarKeptRefusedChanged) return Loc("kept_refused_changed");
  if (id == urnet::SidecarKeptRefusedHost) return Loc("kept_refused_refused");
  if (id == urnet::SidecarKeptRefusedUncertain) return Loc("kept_refused_uncertain");
  // there is no host to name here, and the page of hosts shows the two keys
  if (id == urnet::SidecarGitRefusedHostChanged) return Loc("git_refused_host_unknown");
  return GitRefusalWords(id);
}

hstring FolderName(const Folder& folder) {
  return folder.name.empty() ? Loc("kept_unnamed") : NameText(folder.name);
}

hstring RepositoryName(const Repository& repository) {
  return repository.name.empty() ? Loc("kept_made_here") : PathText(repository.name);
}

// How much of it is nowhere else.
hstring WorkWords(const Repository& repository) {
  return FactsLine({CountOf("kept_commits", repository.commit_count), CountOf("kept_files", repository.file_count)});
}

hstring WayWords(const std::string& way) {
  if (way == urnet::SidecarKeptSaves) return Loc("kept_saves");
  if (way == urnet::SidecarKeptPushes) return Loc("kept_pushes");
  // a way that this version doesn't know offers nothing
  return Loc("kept_stays");
}

// What the last act came to, "" for none.
hstring NoticeWords(const Snapshot& now) {
  const std::string& id = now.notice_id;
  hstring said;
  if (id == urnet::SidecarKeptNoticeDeleted) {
    return Say("kept_deleted", now.notice_name.empty() ? InSentence(Loc("kept_unnamed")) : InSentence(now.notice_name));
  }
  if (id == urnet::SidecarKeptNoticePushed) {
    said = Say("kept_pushed", InSentence(PathText(now.notice_name)));
  } else if (id == urnet::SidecarKeptNoticeIsThere) {
    said = Say("kept_is_there", InSentence(PathText(now.notice_name)));
  } else if (id == urnet::SidecarKeptNoticeRefused) {
    said = RefusalWords(now.refusal_id);
  } else if (id == urnet::SidecarKeptNoticeCheck) {
    said = Loc("git_check");
  } else {
    return {};
  }
  return now.notice_folder_gone ? Paragraphs({said, Loc("kept_gone")}) : said;
}

kit::Tone NoticeTone(const std::string& id) {
  return id == urnet::SidecarKeptNoticeRefused || id == urnet::SidecarKeptNoticeCheck ? kit::Tone::Danger
                                                                                     : kit::Tone::Good;
}

std::string RepositoryRow(const std::string& folder, const std::string& directory) {
  return "repository-" + folder + "\n" + directory;
}

class KeptScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit KeptScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("kept_title")),
        sheet_([this](const std::string&) { return DeleteSheet(*FolderOf(deleting_)); },
               [this](const std::string&) { AskDelete({}); }) {
    LoadLook();
  }

  void OpenController() {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openKeptViewController(api); });
  }

  void ShowKeptSample(const Snapshot& sample, const std::string& deleting) {
    deleting_ = deleting;
    ShowSample(sample);
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (shown_ && !shown_->notice_id.empty()) deleting_.clear();
    DrawAll();
  }

 private:
  void DrawAll() {
    Show(Items());
    DrawPush();
    const bool asks = shown_ && FolderOf(deleting_);
    sheet_.Show(root(), context(), asks ? "delete\n" + deleting_ : std::string());
  }

  bool IsIdle() const { return shown_->act_id.empty(); }
  const Folder* FolderOf(const std::string& key) const {
    for (const Folder& folder : ValuesOf(shown_->folders)) {
      if (folder.key == key) return &folder;
    }
    return nullptr;
  }
  void AskDelete(const std::string& key) {
    deleting_ = key;
    if (!key.empty()) Forget();
    DrawAll();
  }
  // What is said of the last act isn't said of the next one.
  void Forget() {
    shown_->notice_id.clear();
    Act([](const Controller& c) { c.dismissNotice(); });
  }

  // ---- the folders ----

  std::vector<kit::Item> Items() {
    std::vector<kit::Item> items;
    if (shown_) {
      if (const hstring words = NoticeWords(*shown_); !words.empty() && !shown_->push) {
        items.push_back(NoticeItem("notice", words, NoticeTone(shown_->notice_id),
                                   [this] { Act([](const Controller& c) { c.dismissNotice(); }); }));
      }
    }
    ReadWords words{.empty = std::wstring(Loc("kept_empty")), .failed = std::wstring(Loc("load_failed"))};
    if (shown_ && shown_->read && !shown_->read->error_id.empty()) {
      words.unavailable = std::wstring(RefusalWords(shown_->read->error_id));
    }
    items.push_back(ReadItem(shown_ ? &*shown_ : nullptr, words));
    if (!shown_ || !HasContent(*shown_)) return items;
    if (shown_->disk_low) items.push_back(MessageItem("disk", Loc("kept_disk_low")));
    items.push_back({.key = "about", .part = kit::Note{Loc("kept_note")}});
    for (const Folder& folder : ValuesOf(shown_->folders)) AddFolder(items, folder);
    return items;
  }

  void AddFolder(std::vector<kit::Item>& items, const Folder& folder) {
    const bool free = !folder.busy && IsIdle();
    const bool isActs = shown_->act_key == folder.key;
    items.push_back({.key = "folder-title-" + folder.key, .part = kit::SectionTitle{FolderName(folder)}});
    kit::Group group;
    kit::Row about{.key = "folder-" + folder.key,
                   .title = 0 < folder.kept_at_millis ? AgoText(folder.kept_at_millis) : FolderName(folder),
                   .supporting = FactsLine({folder.former ? Loc("kept_former") : hstring{},
                                            folder.unread ? Loc("kept_unread") : hstring{},
                                            folder.busy ? Loc("kept_busy") : hstring{}})};
    about.end = isActs && shown_->act_id == urnet::SidecarKeptActDelete
                    ? kit::End::Busy(Loc("delete"))
                    : kit::End::Act({.label = Loc("delete"),
                                     .run = [this, key = folder.key] { AskDelete(key); },
                                     .danger = true,
                                     .enabled = free});
    group.rows.push_back(std::move(about));
    if (!folder.path.empty()) {
      group.rows.push_back({.key = "path-" + folder.key, .title = PathText(folder.path), .code = true, .whole = true});
    }
    for (const Repository& repository : ValuesOf(folder.repositories)) {
      kit::Row row{.key = RepositoryRow(folder.key, repository.directory),
                   .title = RepositoryName(repository),
                   .whole = true,
                   .supporting = FactsLine({WorkWords(repository), WayWords(repository.way_id)})};
      if (repository.way_id == urnet::SidecarKeptPushes) {
        row.end = isActs && shown_->act_id == urnet::SidecarKeptActReviewPush
                      ? kit::End::Busy(Loc("kept_push_review"))
                      : kit::End::Act({.label = Loc("kept_push_review"),
                                       .run =
                                           [this, key = folder.key, directory = repository.directory] {
                                             Act([key, directory](const Controller& c) { c.reviewPush(key, directory); });
                                           },
                                       .enabled = free});
      }
      group.rows.push_back(std::move(row));
    }
    items.push_back({.key = "folder-rows-" + folder.key, .part = std::move(group)});
  }

  // ---- the push ----

  // Drawn as an agent's push is, with Push in the place of Approve. The controller offers
  // none that this version can't say whole.
  void DrawPush() {
    if (!shown_ || !shown_->push || !shown_->push->detail) {
      CloseInner();
      push_ = nullptr;
      digest_.clear();
      return;
    }
    const Push& push = *shown_->push;
    if (!push_ || digest_ != push.digest) {
      digest_ = push.digest;
      push_ = settings::AskedPage::Make([this](std::vector<kit::Action> foot) { inner().SetFoot(std::move(foot)); });
    }
    const auto close = [this] { Act([](const Controller& c) { c.closePush(); }); };
    OpenInner(RepositoryRow(push.folder_key, push.directory) + "\n" + push.digest, Loc("kept_push_review"), close,
              push_->root());
    std::vector<kit::Item> items;
    if (const hstring words = NoticeWords(*shown_); !words.empty()) {
      AddSaid(items, "notice", words, NoticeTone(shown_->notice_id));
    }
    settings::AddApprovalRequest(items, *push.detail);
    push_->Show(std::move(items),
                {.request = settings::ApprovalAsked(*push.detail),
                 .warnings = settings::ApprovalWarningsOf(*push.detail)},
                {{.label = Loc("kept_push_send"),
                  .run =
                      [this, digest = push.digest] {
                        // it sends what was on the screen, or nothing
                        Act([digest](const Controller& c) { c.sendPush(digest); });
                      },
                  .enabled = IsIdle(),
                  .busy = shown_->act_id == urnet::SidecarKeptActPush,
                  .agrees = true},
                 {.label = Loc("cancel"), .run = close, .plain = true}});
  }

  // The page of a push marks its repository's row.
  void Mark(const std::string& rowKey) override {
    const size_t end = rowKey.rfind('\n');
    ControllerScreen::Mark(end == std::string::npos ? rowKey : rowKey.substr(0, end));
  }

  // ---- a folder's end ----

  // What is lost, by name, before it is: nobody can bring it back.
  SheetParts DeleteSheet(const Folder& folder) {
    SheetParts sheet{.title = Loc("kept_delete_ask"), .asked = AskedBy(folder, {"busy"})};
    sheet.items.push_back({.key = "note", .part = kit::Words{Loc("kept_delete_note")}});
    sheet.items.push_back({.key = "name", .part = kit::Words{FolderName(folder), kit::WordsUse::Heading}});
    int number = 0;
    for (const Repository& repository : ValuesOf(folder.repositories)) {
      sheet.items.push_back({.key = "lost-" + std::to_string(++number),
                             .part = kit::Words{FactsLine({RepositoryName(repository), WorkWords(repository)})}});
    }
    if (folder.unread) sheet.items.push_back({.key = "unread", .part = kit::Words{Loc("kept_unread")}});
    sheet.action = {.label = Loc("delete"),
                    .run = [this, key = folder.key] { Act([key](const Controller& c) { c.deleteFolder(key); }); },
                    .danger = true,
                    .enabled = !folder.busy && IsIdle(),
                    .busy = shown_->act_id == urnet::SidecarKeptActDelete,
                    .agrees = true};
    return sheet;
  }

  std::optional<Snapshot> shown_;
  // the folder that the question is about
  std::string deleting_;
  std::shared_ptr<settings::AskedPage> push_;
  std::string digest_;
  // last, so it closes while what it draws still stands
  OneSheet sheet_;
};

// ---- previews ------------------------------------------------------------------

Repository SampleRepository(const char* directory, const char* name, int64_t commits, int64_t files, const char* way) {
  Repository repository;
  repository.directory = directory;
  repository.name = name;
  repository.commit_count = commits;
  repository.file_count = files;
  repository.way_id = way;
  return repository;
}

Folder SampleFolder(const char* id, const char* name) {
  Folder folder;
  folder.key = id;
  folder.name = name;
  folder.path = "C:\\Users\\dana\\AppData\\Local\\URnetwork\\sessions\\" + folder.key;
  folder.kept_at_millis = 1'765'700'000'000;
  return folder;
}

Snapshot Sample() {
  Snapshot now;
  now.version = 1;
  now.read = SampleRead(urnet::SidecarReadContent);
  Folder work = SampleFolder("s1", "Fix the login test under clock skew");
  work.repositories = {
      SampleRepository("limiter", "code.example/acme/rate-limiter", 3, 0, urnet::SidecarKeptPushes),
      SampleRepository("scripts", "git.example/acme/tools/deployment-scripts", 1, 4, urnet::SidecarKeptStays),
      SampleRepository("notes", "", 0, 12, urnet::SidecarKeptStays)};
  Folder busy = SampleFolder("s2", "");
  busy.busy = true;
  busy.repositories = {SampleRepository("site", "code.example/acme/site", 2, 1, urnet::SidecarKeptSaves)};
  Folder former = SampleFolder("s3", "Prices by country");
  former.former = former.unread = true;
  now.folders = {work, busy, former};
  now.count = 3;
  return now;
}

urnet::SidecarApprovalField SampleLine(const char* label, const char* text) {
  urnet::SidecarApprovalField field;
  field.label_id = label;
  field.name = label;
  field.text = text;
  return field;
}

Snapshot SamplePush() {
  Snapshot now = Sample();
  Push& push = now.push.emplace();
  push.folder_key = "s1";
  push.directory = "limiter";
  push.digest = "d1";
  push.detail.emplace();
  push.detail->kind_id = "request";
  push.detail->action_id = "git_push";
  push.detail->fields = urnet::SidecarApprovalFieldList{
      SampleLine(urnet::SidecarApprovalFieldRepository, "git@code.example:acme/rate-limiter.git"),
      SampleLine(urnet::SidecarApprovalFieldBranch, "fix-login"),
      SampleLine(urnet::SidecarApprovalFieldCommitNow, "3f9c2ab17d40"),
      SampleLine(urnet::SidecarApprovalFieldCommitAfter, "90be44d1c5a7")};
  return now;
}

}  // namespace

void AddKept(Areas& areas) {
  areas.AddScreen("T85", [](const ScreenContext& context) {
    auto screen = std::make_shared<KeptScreen>(context);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, Snapshot sample, const char* deleting = "") {
    AddBotPreview(areas, name, {}, [sample = std::move(sample), deleting](const ScreenContext& context) {
      auto screen = std::make_shared<KeptScreen>(context);
      screen->ShowKeptSample(sample, deleting);
      return screen;
    });
  };
  add("bot.kept", Sample());
  Snapshot none;
  none.version = 1;
  none.read = SampleRead(urnet::SidecarReadEmpty);
  add("bot.kept-none", none);
  none.read = SampleRead(urnet::SidecarReadFailed, "none", true);
  add("bot.kept-failed", std::move(none));
  Snapshot pushed = Sample();
  pushed.disk_low = true;
  pushed.notice_id = urnet::SidecarKeptNoticePushed;
  pushed.notice_name = "code.example/acme/site";
  pushed.notice_folder_gone = true;
  add("bot.kept-pushed", std::move(pushed));
  Snapshot refused = SamplePush();
  add("bot.kept-push", refused);
  refused.notice_id = urnet::SidecarKeptNoticeRefused;
  refused.refusal_id = urnet::SidecarKeptRefusedChanged;
  add("bot.kept-push-refused", std::move(refused));
  add("bot.kept-delete", Sample(), "s1");
}

}  // namespace urnw::sidecar::bot
