// Files shared by link with the people and devices of the network (owner decision 1433): the
// links, and the two sheets over them, which make one and open one. Bridge leads here from
// under its devices, whose list can have nothing longer under it.
//
// A link lets in whoever of the network has it. It is never drawn, logged or kept: it goes
// from the sdk to the clipboard or to the system's share window, on the person's press.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Settings/SecretField.h"
#include "Sidecar/Core/FileLinkWords.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Pickers.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;

namespace {

using Controller = urnet::SidecarFileLinksViewController;
using Snapshot = urnet::SidecarFileLinksSnapshot;
using Link = urnet::SidecarFileLink;

constexpr int64_t kUses[] = {urnet::SidecarFileLinkUsesOnce, urnet::SidecarFileLinkUsesTen,
                             urnet::SidecarFileLinkUsesAny};
constexpr std::pair<int64_t, const char*> kLives[] = {{urnet::SidecarFileLinkHour, "filelink_hour"},
                                                      {urnet::SidecarFileLinkDay, "filelink_day"},
                                                      {urnet::SidecarFileLinkWeek, "filelink_week"},
                                                      {urnet::SidecarFileLinkThirtyDay, "filelink_month"}};

hstring UntilWords(int64_t millis) {
  return millis <= 0 ? hstring{} : Say("bot_thr_until", InSentence(DateTimeText(millis)));
}

hstring UsesWords(int64_t uses) {
  const char* key = FileLinkUsesKey(uses);
  return key ? Loc(key) : hstring{};
}

std::string NameAt(const std::string& path) {
  const size_t slash = path.find_last_of("/\\");
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

// A copy of a secret for one call, gone with it also where that throws.
class OnceText {
 public:
  explicit OnceText(std::string text) : text_(std::move(text)) {}
  ~OnceText() { ::SecureZeroMemory(text_.data(), text_.size()); }
  OnceText(const OnceText&) = delete;
  OnceText& operator=(const OnceText&) = delete;
  const std::string& text() const { return text_; }

 private:
  std::string text_;
};

std::string TextOf(const settings::SecretPtr& secret) {
  return secret ? std::string(reinterpret_cast<const char*>(secret->data()), static_cast<size_t>(secret->size()))
                : std::string();
}

class FileLinksScreen final : public ControllerScreen<Controller, Snapshot>, private bot::Lives {
 public:
  explicit FileLinksScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("filelink_title")),
        field_({.changed =
                    [this] {
                      noLink_ = false;
                      DrawOpen();
                    },
                .entered = [this] { Get(); }}) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openFileLinksViewController(api); });
  }

  // the sheet of a new link for the person's own file, and the one that opens a link
  void Make(std::string path, std::string name) {
    // another file in the place of one that couldn't be read
    if (now_ && !now_->make_step_id.empty()) {
      now_->make_step_id.clear();
      Act([](const Controller& c) { c.closeMade(); });
    }
    making_ = Making{.path = std::move(path), .name = std::move(name)};
    DrawMake();
  }
  void OpenLink() {
    opening_ = true;
    DrawOpen();
  }

 protected:
  void Draw(const Snapshot* now) override {
    const auto ended = [&](const std::string Snapshot::* step) {
      return now_ && !((*now_).*step).empty() && (!now || (now->*step).empty());
    };
    const bool makeEnded = ended(&Snapshot::make_step_id);
    const bool openEnded = ended(&Snapshot::open_step_id);
    now_ = now ? std::optional<Snapshot>(*now) : std::nullopt;
    // the controller let go of what a sheet was about
    if (makeEnded) CloseMake();
    if (openEnded) CloseOpen();
    Show(Items());
    DrawMake();
    DrawOpen();
  }

 private:
  // the file whose link is made, which is the person's own and stays where it is
  struct Making {
    std::string path;
    std::string name;
    int64_t uses = urnet::SidecarFileLinkUsesOnce;
    int64_t millis = urnet::SidecarFileLinkDay;
  };

  // ---- the links ----

  std::vector<kit::Item> Items() {
    std::vector<kit::Item> items;
    std::vector<kit::Row> rows{{.key = "filelink-make",
                                .title = Loc("filelink_make"),
                                .supporting = Loc("filelink_row"),
                                .end = kit::End::Go(),
                                .press = [this] { Pick(); }},
                               {.key = "filelink-open",
                                .title = Loc("filelink_open"),
                                .end = kit::End::Go(),
                                .press = [this] { OpenLink(); }}};
    const Snapshot* now = now_ ? &*now_ : nullptr;
    if (now) items.push_back({.key = "acts", .part = kit::Group{std::move(rows)}});
    if (const char* why = now ? FileLinkErrorKey(now->end_error_id) : nullptr) {
      AddSaid(items, "end-failed", Loc(why), kit::Tone::Danger);
    }
    items.push_back(ReadItem(now, {.empty = std::wstring(Loc("filelink_empty")), .failed = std::wstring(Loc("load_failed"))}));
    if (!now || !HasContent(*now)) return items;
    kit::Group links;
    for (const Link& link : ValuesOf(now->links)) links.rows.push_back(LinkRow(link));
    if (!links.rows.empty()) items.push_back({.key = "links", .part = std::move(links)});
    return items;
  }

  kit::Row LinkRow(const Link& link) {
    const hstring left = link.use_left_count < 0 ? Loc("filelink_uses_any")
                                                 : Say("filelink_left", link.use_left_count);
    kit::Action end{.label = Loc("filelink_end"), .run = [this, link] { AskEnd(link); }, .busy = link.ending};
    return {.key = "filelink-" + link.id,
            .title = link.unread ? Loc("filelink_unread") : NameText(link.name),
            .whole = link.unread,
            .supporting = link.unread ? hstring{}
                                      : FactsLine({left, UntilWords(link.ends_at_millis),
                                                   link.serving ? hstring{} : Loc("filelink_waiting")}),
            .end = kit::End::Act(std::move(end))};
  }

  void AskEnd(const Link& link) {
    Ask({.title = Loc("filelink_end_title"),
         .text = Loc("filelink_end_line"),
         .action = {.label = Loc("filelink_end"),
                    .run = [this, id = link.id] { Act([id](const Controller& c) { c.endLink(id); }); },
                    .danger = true}});
  }

  // ---- a new link ----

  void Pick() {
    PickFile(Living([this](const PickedFile& file) { Make(winrt::to_string(file.path), file.name); }));
  }

  // Hands the link that was made to `use`, which keeps it nowhere.
  void UseMade(std::function<void(const hstring&)> use) {
    Query<hstring>(
        [](const Controller& c) {
          const OnceText made(c.getMadeLink());
          return winrt::to_hstring(made.text());
        },
        [use = std::move(use)](const hstring& link) {
          if (!link.empty()) use(link);
        });
  }

  void DrawMake() {
    if (!making_) {
      make_.Close();
      return;
    }
    const std::string step = now_ ? now_->make_step_id : std::string();
    SheetParts parts{.title = Loc("filelink_make")};
    if (step == urnet::SidecarFileLinkStepDone) {
      parts.title = Loc("filelink_made");
      parts.givesOnce = true;
      parts.items.push_back(WordsItem("line", Loc("filelink_made_line")));
      parts.items.push_back(WordsItem("how", Loc("filelink_made_how")));
      const hstring facts = FactsLine({UsesWords(now_->made_use_count), UntilWords(now_->made_ends_at_millis)});
      if (!facts.empty()) parts.items.push_back(NoteItem("until", facts));
      parts.items.push_back(NoteItem("keep", Loc("filelink_keep_file")));
      std::vector<kit::Action> uses{
          {.label = Loc("vless_copy_link"),
           .run = [this] { UseMade([this](const hstring& link) {
               if (Copy(link, true)) make_.Taken();
             }); }},
          {.label = Loc("filelink_send"),
           .run = [this] { UseMade([](const hstring& link) {
               SendText(std::wstring{Loc("filelink_title")}, std::wstring{link});
             }); }}};
      parts.items.push_back({.key = "uses", .part = kit::Actions{.actions = std::move(uses)}});
      parts.leave = Loc("done");
    } else {
      const bool runs = step == urnet::SidecarFileLinkStepRuns;
      parts.items.push_back(
          {.key = "file", .part = kit::Group{{{.key = "file-name", .title = NameText(making_->name), .whole = true}}}});
      parts.items.push_back(WordsItem("who", Loc("filelink_who")));
      parts.items.push_back(
          WordsItem("while", Loc(FileLinkWhileKey(now_ ? now_->while_id : std::string(urnet::SidecarFileLinkWhileComputerOn),
                                                  host().endsWithApp()))));
      parts.items.push_back(NoteItem("keep", Loc("filelink_keep_file")));
      if (runs) {
        parts.items.push_back({.key = "making",
                               .part = kit::ProgressLines{.progress = kit::ProgressOfCount(0, 0, 0),
                                                          .activity = Loc("filelink_making")}});
        // it is made all the same, and stands in the list
        parts.leave = Loc("close");
      } else {
        kit::Choice uses{.name = Loc("filelink_uses"), .chosenKey = std::to_string(making_->uses)};
        for (const int64_t count : kUses) uses.options.push_back({.key = std::to_string(count), .label = UsesWords(count)});
        uses.chosen = [this](const std::string& key) {
          if (making_) making_->uses = std::stoll(key);
          DrawMake();
        };
        kit::Choice ends{.name = Loc("filelink_ends"), .chosenKey = std::to_string(making_->millis)};
        for (const auto& [millis, words] : kLives) ends.options.push_back({.key = std::to_string(millis), .label = Loc(words)});
        ends.chosen = [this](const std::string& key) {
          if (making_) making_->millis = std::stoll(key);
          DrawMake();
        };
        parts.items.push_back(NoteItem("uses-name", uses.name));
        parts.items.push_back({.key = "uses", .part = std::move(uses)});
        parts.items.push_back(NoteItem("ends-name", ends.name));
        parts.items.push_back({.key = "ends", .part = std::move(ends)});
        const bool failed = step == urnet::SidecarFileLinkStepFailed;
        const std::string error = !failed ? "" : now_->make_error_id.empty() ? "failed" : now_->make_error_id;
        if (failed) AddSaid(parts.items, "why", Loc(FileLinkErrorKey(error)), kit::Tone::Danger);
        if (!failed || FileLinkMayTryAgain(error)) {
          parts.action = {.label = Loc(failed ? "try_again" : "filelink_make_button"), .run = [this] {
                            if (!making_) return;
                            Act([make = *making_](const Controller& c) {
                              c.makeLink(make.path, make.name, make.uses, make.millis);
                            });
                          }};
        } else {
          parts.action = {.label = Loc("filelink_choose"), .run = [this] { Pick(); }};
        }
      }
    }
    make_.Show(root(), context(), std::move(parts), [this] {
      CloseMake();
      Act([](const Controller& c) { c.closeMade(); });
    });
  }

  void CloseMake() {
    making_.reset();
    // the next one's sheet begins anew, before the controller has said so
    if (now_) now_->make_step_id.clear();
    make_.Close();
  }

  // ---- a link that somebody sent ----

  // The link in the field is the one that was fetched the last time.
  bool IsAsBefore() const {
    const settings::SecretPtr typed = field_.Read();
    return link_ && typed && !path_.empty() && typed->size() == link_->size() &&
           std::equal(typed->data(), typed->data() + typed->size(), link_->data());
  }

  void Get() {
    if (!opening_ || field_.empty() || (now_ && now_->open_step_id == urnet::SidecarFileLinkStepRuns)) return;
    settings::SecretPtr typed = field_.Read();
    {
      const OnceText text(TextOf(typed));
      noLink_ = !urnet::sidecarIsFileLink(text.text());
    }
    if (noLink_) {
      DrawOpen();
      return;
    }
    const bool again = now_ && now_->open_step_id == urnet::SidecarFileLinkStepFailed &&
                       FileLinkMayTryAgain(now_->open_error_id) && IsAsBefore();
    link_ = std::move(typed);
    if (again) {
      GetTo(path_);
      return;
    }
    // the system's window asks for one ending at least: "." is a file without
    PickNewFile(L"", L".", std::wstring{Loc("filelink_name")}, Living([this](const std::wstring& path) {
                  // the system made an empty file there, and the link's goes only where there is none
                  std::error_code failed;
                  const std::filesystem::path place(path);
                  if (std::filesystem::file_size(place, failed) == 0 && !failed) std::filesystem::remove(place, failed);
                  if (opening_) GetTo(winrt::to_string(path));
                }));
  }

  void GetTo(std::string path) {
    path_ = std::move(path);
    Act([link = link_, path = path_](const Controller& c) {
      const OnceText text(TextOf(link));
      c.openLink(text.text(), path);
    });
  }

  void DrawOpen() {
    if (!opening_) {
      open_.Close();
      return;
    }
    const std::string step = now_ ? now_->open_step_id : std::string();
    SheetParts parts{.title = Loc("filelink_open")};
    if (step == urnet::SidecarFileLinkStepDone) {
      parts.title = Loc("filelink_got");
      parts.items.push_back(
          {.key = "file", .part = kit::Group{{{.key = "got-name", .title = NameText(NameAt(path_)), .whole = true}}}});
      parts.leave = Loc("done");
    } else if (step == urnet::SidecarFileLinkStepRuns) {
      const int64_t done = now_->open_byte_count;
      const int64_t total = now_->open_total_byte_count;
      parts.items.push_back(
          {.key = "file", .part = kit::Group{{{.key = "getting-name", .title = NameText(NameAt(path_)), .whole = true}}}});
      parts.items.push_back(
          {.key = "getting",
           .part = kit::ProgressLines{
               .progress = kit::ProgressOfCount(done, 0, total),
               .words = 0 < total ? Say("storage_move_device_progress", SizeInSentence(done), SizeInSentence(total))
                                  : hstring{},
               .activity = Loc("filelink_getting")}});
    } else {
      const bool failed = step == urnet::SidecarFileLinkStepFailed;
      const std::string error = !failed ? "" : now_->open_error_id.empty() ? "failed" : now_->open_error_id;
      const char* why = noLink_ ? "filelink_error_no_link" : FileLinkErrorKey(error);
      parts.items.push_back(field_.Of("link", Loc("filelink_paste"), why ? Loc(why) : hstring{},
                                      why ? kit::Tone::Danger : kit::Tone::Neutral));
      parts.items.push_back(NoteItem("name-line", Loc("filelink_name_line")));
      const bool again = !noLink_ && FileLinkMayTryAgain(error);
      parts.action = {.label = Loc(again ? "try_again" : "filelink_get"), .run = [this] { Get(); }, .enabled = !field_.empty()};
    }
    open_.Show(root(), context(), std::move(parts), [this] {
      CloseOpen();
      // what had come of it goes too; a file that is saved stays
      Act([](const Controller& c) { c.closeOpened(); });
    });
  }

  void CloseOpen() {
    opening_ = false;
    noLink_ = false;
    link_.reset();
    path_.clear();
    if (now_) now_->open_step_id.clear();
    open_.Close();
    // it tells that it is empty, with the sheet gone
    field_.Clear();
  }

  std::optional<Snapshot> now_;
  std::optional<Making> making_;
  bool opening_ = false;
  // what was typed is no link
  bool noLink_ = false;
  // what is fetched, and where it goes: the same two go on after a failure
  settings::SecretPtr link_;
  std::string path_;
  settings::SecretField field_;
  // last, so they close while what they draw still stands
  SheetSlot make_;
  SheetSlot open_;
};

// ---- to look at with no account -------------------------------------------------------

Snapshot SampleLinks() {
  const int64_t now =
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.while_id = urnet::SidecarFileLinkWhileComputerOn;
  Link once;
  once.id = "1";
  once.name = "quarterly-report.pdf";
  once.use_count = once.use_left_count = 1;
  once.ends_at_millis = now + urnet::SidecarFileLinkHour * 5;
  once.serving = true;
  Link any = once;
  any.id = "2";
  any.name = "a-very-long-name-of-a-recording-that-somebody-made-2026-12-19.mov";
  any.use_count = 0;
  any.use_left_count = -1;
  any.ends_at_millis = now + urnet::SidecarFileLinkWeek;
  any.serving = false;
  Link unread;
  unread.id = "3";
  unread.unread = true;
  snapshot.links = urnet::SidecarFileLinkList{once, any, unread};
  snapshot.count = 3;
  return snapshot;
}

}  // namespace

void AddFileLinks(Areas& areas) {
  areas.AddScreen(kFileLinks, MakesScreen<FileLinksScreen>());
  using Opens = void (*)(FileLinksScreen&);
  const auto add = [&areas](const char* name, Snapshot sample, Opens opens = nullptr) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail =
                                [sample = std::move(sample), opens](const ScreenContext& context) {
                                  auto screen = std::make_shared<FileLinksScreen>(context);
                                  if (opens) opens(*screen);
                                  screen->ShowSample(sample);
                                  return screen;
                                },
                            .at = {{kFileLinks, ""}}});
  };
  const Opens makes = [](FileLinksScreen& screen) { screen.Make("report.pdf", "quarterly-report.pdf"); };
  const Opens opens = [](FileLinksScreen& screen) { screen.OpenLink(); };
  add("file-links", SampleLinks());
  Snapshot none = SampleLinks();
  none.read = SampleRead("empty");
  none.links.reset();
  none.count = 0;
  add("file-links-none", none);
  add("file-links-make", none, makes);
  Snapshot made = none;
  made.make_step_id = urnet::SidecarFileLinkStepRuns;
  add("file-links-making", made, makes);
  made.make_step_id = urnet::SidecarFileLinkStepDone;
  made.made_use_count = 1;
  made.made_ends_at_millis = SampleLinks().links->at(0).ends_at_millis;
  add("file-links-made", made, makes);
  made.make_step_id = urnet::SidecarFileLinkStepFailed;
  made.make_error_id = urnet::SidecarFileLinkErrorFileChanged;
  add("file-links-make-failed", made, makes);
  add("file-links-open", none, opens);
  Snapshot got = none;
  got.open_step_id = urnet::SidecarFileLinkStepRuns;
  got.open_byte_count = 412'000'000;
  got.open_total_byte_count = 1'240'000'000;
  add("file-links-getting", got, opens);
  got.open_step_id = urnet::SidecarFileLinkStepFailed;
  got.open_error_id = urnet::SidecarFileLinkErrorCutOff;
  add("file-links-open-failed", got, opens);
  got.open_error_id = urnet::SidecarFileLinkErrorSpent;
  add("file-links-spent", std::move(got), opens);
}

}  // namespace urnw::sidecar::account
