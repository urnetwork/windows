// Old versions of files (ST19, owner decision 1451): the places whose files have them, how much
// room they take, and deleting them. The files stay as they are now.
//
// Only the person deletes. Nothing is chosen for them, no file and no time, and the button
// waits until they read what goes and what stays of exactly that file or folder, and typed its
// name. The paths are other people's words too.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Storage/Storage.h"
#include "Sidecar/Core/OldVersionsWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::storage {

using kit::hstring;

namespace {

using Controller = urnet::SidecarOldVersionsViewController;
using Snapshot = urnet::SidecarOldVersionsSnapshot;
using Place = urnet::SidecarOldVersionsPlace;
using Folder = urnet::SidecarOldVersionsFolder;
using Choice = urnet::SidecarOldVersionsChoice;
using Deletion = urnet::SidecarOldVersionsDeletion;

// The files of a folder that the check names before the rest folds.
constexpr size_t kNamedFiles = 10;

hstring PlaceName(const Place& place) {
  return place.name.empty() ? Say("old_versions_unnamed", InSentence(place.short_id)) : NameText(place.name);
}

hstring CountWords(const char* what, int64_t count) {
  return 0 < count ? SayCount(what, count, count) : hstring{};
}

hstring SizeWords(const char* what, int64_t byteCount) {
  return 0 < byteCount ? Say(what, SizeInSentence(byteCount)) : hstring{};
}

class OldVersionsScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit OldVersionsScreen(const ScreenContext& context) : ControllerScreen(context, Loc("old_versions_title")) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openOldVersionsViewController(api);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    now_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    const bool inPlace = now_ && now_->folder && now_->folder->place;
    Show(PlaceItems(inPlace));
    if (inPlace) {
      DrawFolder(*now_->folder);
    } else {
      CloseInner();
    }
    DrawCheck();
    // what it says to what is typed follows the time that was chosen
    if (!check_.empty()) AskWhetherItCan();
  }

 private:
  using Items = std::vector<kit::Item>;

  // ---- the places ----

  Items PlaceItems(bool inPlace) {
    const Snapshot* now = now_ ? &*now_ : nullptr;
    Items items;
    if (now && !inPlace) AddDone(items, *now);
    items.push_back({.key = "intro", .part = kit::Note{Loc("old_versions_intro")}});
    items.push_back(ReadItem(now, WordsOf(now ? now->read : std::nullopt, Loc("old_versions_none"))));
    if (!now) return items;
    kit::Group places;
    for (const Place& place : ValuesOf(now->places)) {
      places.rows.push_back({.key = place.key,
                             .title = PlaceName(place),
                             .end = kit::End::Go(),
                             .press = [this, key = place.key] { Act([key](const Controller& c) { c.openPlace(key); }); }});
    }
    if (!places.rows.empty()) items.push_back({.key = "places", .part = std::move(places)});
    if (now->places_unread) items.push_back({.key = "places-unread", .part = kit::Note{Loc("old_versions_places_unread")}});
    if (now->has_git) items.push_back({.key = "git", .part = kit::Note{Loc("old_versions_git")}});
    return items;
  }

  // A read's error in the page's own words.
  static ReadWords WordsOf(const std::optional<urnet::SidecarReadState>& read, const hstring& empty) {
    const char* error = OldVersionsErrorKey(read ? read->error_id : std::string());
    const std::wstring failed{Loc(error ? error : "old_versions_error_unavailable")};
    return {.empty = std::wstring(empty), .failed = failed, .unavailable = failed};
  }

  // What came of the last one.
  void AddDone(Items& items, const Snapshot& now) {
    if (!now.done) return;
    hstring words = now.done->now ? Loc("old_versions_done_now")
                                  : Say("old_versions_done_week", InSentence(DateTimeText(now.done->runs_at_millis)));
    if (now.done->small_files_stay) words = bot::Paragraphs({words, Loc("old_versions_done_small")});
    items.push_back(MessageItem("done", bot::Paragraphs({bot::PathText(now.done->path), words}),
                                kit::Action{.label = Loc("dismiss"), .run = [this] {
                                              Act([](const Controller& c) { c.clearDone(); });
                                            }}));
  }

  // ---- a place's files ----

  void DrawFolder(const Folder& folder) {
    const Place& place = *folder.place;
    OpenInner(place.key, folder.path.empty() ? PlaceName(place) : bot::PathText(folder.path),
              [this, atTop = folder.path.empty(), up = folder.parent_path] {
                Act([atTop, up](const Controller& c) {
                  if (atTop) {
                    c.closePlace();
                  } else {
                    c.openFolder(up);
                  }
                });
              });
    Items items;
    AddDone(items, *now_);
    if (place.locked) items.push_back({.key = "locked", .part = kit::Note{Loc("old_versions_locked")}});
    const bool counting = !folder.read || folder.read->state == urnet::SidecarReadLoading;
    if (counting) items.push_back({.key = "counting", .part = kit::Note{Loc("old_versions_counting")}});
    items.push_back(PartReadItem("files-read", folder.read, WordsOf(folder.read, Loc("old_versions_empty"))));
    if (folder.read && folder.read->state == urnet::SidecarReadContent) {
      if (!folder.counted) items.push_back({.key = "uncounted", .part = kit::Note{Loc("old_versions_uncounted")}});
      if (0 < folder.byte_count) {
        items.push_back({.key = "total", .part = kit::Note{SizeWords("old_versions_total", folder.byte_count)}});
      }
      kit::Group files;
      for (const auto& row : ValuesOf(folder.rows)) files.rows.push_back(RowOf(row, place.locked));
      if (!files.rows.empty()) items.push_back({.key = "files", .part = std::move(files)});
      if (folder.has_more) {
        items.push_back({.key = "more",
                         .part = kit::Actions{{{.label = Loc("bot_run_show_more"),
                                                .run = [this] { Act([](const Controller& c) { c.showMore(); }); },
                                                .plain = true}}}});
      }
    }
    AddDeletions(items);
    ShowInner(std::move(items));
  }

  kit::Row RowOf(const urnet::SidecarOldVersionsRow& file, bool locked) {
    kit::Row row{.key = file.path,
                 .title = bot::PathText(file.name),
                 .supporting = FactsLine({file.removed ? Loc("old_versions_removed") : hstring{},
                                          file.is_folder ? CountWords("old_versions_files", file.file_count) : hstring{},
                                          CountWords("old_versions_count", file.version_count),
                                          SizeWords("old_versions_total", file.byte_count),
                                          file.dropping ? Loc("old_versions_dropping") : hstring{}})};
    // the check, which deletes nothing
    const auto choose = [this, path = file.path, isFolder = file.is_folder] {
      allFiles_ = false;
      Act([path, isFolder](const Controller& c) { c.choose(path, isFolder); });
    };
    if (file.is_folder) {
      row.press = [this, path = file.path] { Act([path](const Controller& c) { c.openFolder(path); }); };
      row.end = locked ? kit::End::Go() : kit::End::Menu({{.label = Loc("old_versions_delete"), .run = choose}});
    } else if (!locked) {
      row.press = choose;
      row.end = kit::End::Go();
    }
    return row;
  }

  void AddDeletions(Items& items) {
    const std::vector<Deletion>& deletions = ValuesOf(now_->deletions);
    if (deletions.empty() && !now_->deletions_unread) return;
    items.push_back({.key = "deletions-title", .part = kit::SectionTitle{Loc("old_versions_deletions")}});
    if (now_->deletions_unread) {
      items.push_back({.key = "deletions-unread", .part = kit::Note{Loc("old_versions_deletions_unread")}});
    }
    kit::Group group;
    for (const Deletion& deletion : deletions) {
      std::vector<hstring> paths;
      for (const std::string& path : ValuesOf(deletion.paths)) paths.push_back(bot::PathText(path));
      if (0 < deletion.more_path_count) paths.push_back(CountWords("old_versions_more", deletion.more_path_count));
      const char* error = OldVersionsErrorKey(deletion.error_id);
      kit::Row row{.key = "deletion-" + deletion.key,
                   .title = bot::RowLines(paths),
                   .whole = true,
                   .supporting = FactsLine({StateWords(deletion), SizeWords("old_versions_freed", deletion.freed_byte_count),
                                            error ? Loc(error) : hstring{}}),
                   .says = StateWords(deletion)};
      if (deletion.stopping) {
        row.end = kit::End::Busy(Loc("old_versions_stop"));
      } else if (deletion.can_stop) {
        row.end = kit::End::Act({.label = Loc("old_versions_stop"), .run = [this, key = deletion.key] { AskStop(key); }});
      }
      group.rows.push_back(std::move(row));
    }
    if (!group.rows.empty()) items.push_back({.key = "deletions", .part = std::move(group)});
  }

  static hstring StateWords(const Deletion& deletion) {
    const char* state = OldVersionsStateKey(deletion.state_id);
    if (!state) return {};
    if (deletion.state_id == urnet::SidecarOldVersionsStatePending) {
      return Say(state, InSentence(DateTimeText(deletion.runs_at_millis)));
    }
    return Loc(state);
  }

  void AskStop(const std::string& key) {
    Ask({.title = Loc("old_versions_stop_title"),
         .text = Loc("old_versions_stop_line"),
         .action = {.label = Loc("old_versions_stop_yes"),
                    .run = [this, key] { Act([key](const Controller& c) { c.stopDeletion(key); }); }}});
  }

  // ---- the check of one file or folder ----

  void DrawCheck() {
    const Choice* choice = now_ && now_->choice ? &*now_->choice : nullptr;
    const std::string check = choice ? choice->check_key : std::string();
    if (check != check_) {
      // what was typed was for another check
      check_ = check;
      typedName_.clear();
      typedWord_.clear();
      ++fill_;
      canDelete_ = false;
    }
    if (!choice) {
      sheet_.Close();
      return;
    }
    SheetParts parts{.title = Loc("old_versions_check_title")};
    Items& items = parts.items;
    // whole, never cut
    items.push_back({.key = "path", .part = kit::Words{bot::PathText(choice->path), kit::WordsUse::Code}});
    if (choice->checking) items.push_back({.key = "checking", .part = kit::Note{Loc("old_versions_checking")}});
    if (const char* error = OldVersionsErrorKey(choice->error_id)) {
      AddSaid(parts.foot, "error", Loc(error), kit::Tone::Danger);
      if (choice->partly) parts.foot.push_back({.key = "partly", .part = kit::Note{Loc("old_versions_partly")}});
    }
    if (!check.empty()) {
      const bool known = AddChecked(items, *choice);
      if (!known) AddSaid(parts.foot, "stays-unknown", Loc("old_versions_stays_unknown"), kit::Tone::Danger);
      parts.asked = check;
      parts.action = {.label = Loc("old_versions_delete"),
                      .run = [this, check] { Delete(check); },
                      .danger = true,
                      .enabled = known && canDelete_ && !choice->deleting,
                      .busy = choice->deleting,
                      .agrees = true};
    } else if (!choice->checking && !choice->error_id.empty()) {
      parts.action = {.label = Loc("team_leave_check_again"),
                      .run = [this, path = choice->path, isFolder = choice->is_folder] {
                        Act([path, isFolder](const Controller& c) { c.choose(path, isFolder); });
                      }};
    }
    sheet_.Show(root(), context(), std::move(parts), [this] { Act([](const Controller& c) { c.clearChoice(); }); });
  }

  // What goes, what stays, when, and the name to type. False where something stays that this
  // app has no words for.
  bool AddChecked(Items& items, const Choice& choice) {
    const bool dated = choice.oldest_at_millis != 0 && choice.newest_at_millis != 0;
    items.push_back(
        {.key = "goes",
         .part = kit::Words{bot::RowLines(
             {FactsLine({CountWords("old_versions_count", choice.version_count),
                         choice.is_folder ? CountWords("old_versions_files", choice.file_count) : hstring{}}),
              // what only this device has goes too
              CountWords("old_versions_unsent", choice.unsent_count),
              dated ? Say("old_versions_check_dates", InSentence(DayText(choice.oldest_at_millis)),
                          InSentence(DayText(choice.newest_at_millis)))
                    : hstring{},
              0 < choice.freed_byte_count ? SizeWords("old_versions_frees", choice.freed_byte_count)
                                          : Loc("old_versions_frees_none")})}});
    if (choice.is_folder) AddFiles(items, ValuesOf(choice.files));

    bool known = true;
    std::vector<hstring> stays;
    for (const std::string& id : ValuesOf(choice.stay_ids)) {
      const char* words = OldVersionsStaysKey(id);
      known = known && words;
      if (words) stays.push_back(Loc(words));
    }
    if (0 < choice.shared_byte_count) stays.push_back(SizeWords("old_versions_shared", choice.shared_byte_count));
    if (0 < choice.kept_byte_count) stays.push_back(SizeWords("old_versions_kept", choice.kept_byte_count));
    if (!stays.empty()) {
      items.push_back({.key = "stays-title", .part = kit::SectionTitle{Loc("old_versions_stays")}});
      items.push_back({.key = "stays", .part = kit::Words{bot::Paragraphs(stays)}});
    }

    const bool enabled = !choice.deleting;
    items.push_back({.key = "when-title", .part = kit::SectionTitle{Loc("old_versions_when")}});
    items.push_back({.key = "when",
                     .part = kit::Choice{.name = Loc("old_versions_when"),
                                         .options = {{urnet::SidecarOldVersionsWhenWeek, Loc("old_versions_when_week"), {}},
                                                     {urnet::SidecarOldVersionsWhenNow, Loc("old_versions_when_now"), {}}},
                                         .chosenKey = choice.when_id,
                                         .chosen = [this, enabled](const std::string& when) {
                                           if (!enabled) return;
                                           Act([when](const Controller& c) { c.setWhen(when); });
                                         }}});
    items.push_back({.key = "type-name",
                     .part = kit::Field{.label = Say("old_versions_type_name", InSentence(bot::PathText(choice.confirm_name))),
                                        .text = winrt::to_hstring(typedName_),
                                        .fill = fill_,
                                        .enabled = enabled,
                                        .exact = true,
                                        .edited = [this](std::string text) {
                                          typedName_ = std::move(text);
                                          Typed();
                                        }}});
    if (!choice.confirm_word.empty()) {
      items.push_back({.key = "type-word",
                       .part = kit::Field{.label = Say("old_versions_type_word", InSentence(choice.confirm_word)),
                                          .text = winrt::to_hstring(typedWord_),
                                          .fill = fill_,
                                          .enabled = enabled,
                                          .exact = true,
                                          .edited = [this](std::string text) {
                                            typedWord_ = std::move(text);
                                            Typed();
                                          }}});
    }
    return known;
  }

  void AddFiles(Items& items, const std::vector<urnet::SidecarOldVersionsCheckedFile>& files) {
    kit::Group group;
    const size_t shown = allFiles_ ? files.size() : std::min(files.size(), kNamedFiles);
    for (size_t i = 0; i < shown; ++i) {
      group.rows.push_back({.key = "goes-" + files[i].path,
                            .title = bot::PathText(files[i].path),
                            .whole = true,
                            .supporting = FactsLine({CountWords("old_versions_count", files[i].version_count),
                                                     files[i].removed ? Loc("old_versions_removed") : hstring{}})});
    }
    if (shown < files.size()) {
      group.rows.push_back({.key = "goes-all",
                            .title = Loc("bot_agents_show_all"),
                            .end = kit::End::Go(CountText(static_cast<int64_t>(files.size()))),
                            .press = [this] {
                              allFiles_ = true;
                              DrawCheck();
                            }});
    }
    if (!group.rows.empty()) items.push_back({.key = "goes-files", .part = std::move(group)});
  }

  // Off until the sdk has said that this text is the one.
  void Typed() {
    if (std::exchange(canDelete_, false)) DrawCheck();
    AskWhetherItCan();
  }

  // It is asked in the order of what was typed, and an answer to an older text is none.
  void AskWhetherItCan() {
    const int64_t asked = ++asked_;
    Act([asked, check = check_, name = typedName_, word = typedWord_, main = host().MakeLoops().main,
         weak = weak_from_this(), this](const Controller& c) {
      const bool can = c.canDelete(check, name, word);
      main([asked, can, weak, this] {
        const auto self = weak.lock();
        if (!self || asked != asked_ || can == canDelete_) return;
        canDelete_ = can;
        DrawCheck();
      });
    });
  }

  // As it was typed. The sdk looks at it once more, and sends it once.
  void Delete(const std::string& check) {
    Act([check, name = typedName_, word = typedWord_](const Controller& c) { c.delete_(check, name, word); });
  }

  std::optional<Snapshot> now_;
  // the check that the fields are of
  std::string check_;
  std::string typedName_;
  std::string typedWord_;
  int64_t fill_ = 0;
  int64_t asked_ = 0;
  bool canDelete_ = false;
  // of a folder's check
  bool allFiles_ = false;
  // last, so it closes while what it draws still stands
  SheetSlot sheet_;
};

// ---- to look at with no account ------------------------------------------------------

constexpr int64_t kMegabyte = 1'000'000;
constexpr int64_t kSampleTime = 1'766'000'000'000;

Place SamplePlace(const char* id, const char* name) {
  Place place;
  place.key = id;
  place.name = name;
  place.short_id = "a81f27c0";
  return place;
}

Snapshot SamplePlaces() {
  Snapshot now;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.places = urnet::SidecarOldVersionsPlaceList{SamplePlace("1", "Documents"), SamplePlace("2", "Northwind"),
                                                  SamplePlace("3", "")};
  now.has_git = true;
  return now;
}

urnet::SidecarOldVersionsRow SampleFile(const char* path, int64_t versions, int64_t bytes, int64_t files = 0) {
  urnet::SidecarOldVersionsRow row;
  row.path = row.name = path;
  row.is_folder = 0 < files;
  row.file_count = files;
  row.version_count = versions;
  row.byte_count = bytes;
  return row;
}

Snapshot SampleFiles() {
  Snapshot now = SamplePlaces();
  Folder folder;
  folder.place = now.places->front();
  folder.read = SampleRead(urnet::SidecarReadContent);
  folder.counted = folder.has_more = true;
  folder.byte_count = 4'100 * kMegabyte;
  auto gone = SampleFile("holiday.mov", 3, 900 * kMegabyte);
  gone.removed = true;
  auto dropping = SampleFile("report.docx", 41, 12 * kMegabyte);
  dropping.dropping = true;
  folder.rows = urnet::SidecarOldVersionsRowList{SampleFile("Photos", 212, 3'100 * kMegabyte, 96), gone, dropping};
  now.folder = folder;
  Deletion waits;
  waits.key = "1";
  waits.state_id = urnet::SidecarOldVersionsStatePending;
  waits.runs_at_millis = kSampleTime;
  waits.can_stop = true;
  waits.paths = urnet::StringList{"Archive/2024", "report.docx", "notes.txt"};
  waits.more_path_count = 4;
  Deletion done = waits;
  done.key = "2";
  done.state_id = urnet::SidecarOldVersionsStateDone;
  done.can_stop = false;
  done.paths = urnet::StringList{"video.mp4"};
  done.more_path_count = 0;
  done.freed_byte_count = 640 * kMegabyte;
  now.deletions = urnet::SidecarOldVersionsDeletionList{waits, done};
  return now;
}

Snapshot SampleCheck(const char* when) {
  Snapshot now = SampleFiles();
  Choice choice;
  choice.path = "Photos";
  choice.is_folder = true;
  choice.check_key = "1";
  choice.file_count = 96;
  choice.version_count = 212;
  choice.oldest_at_millis = kSampleTime - int64_t{200} * 24 * 60 * 60 * 1000;
  choice.newest_at_millis = kSampleTime;
  choice.freed_byte_count = 3'000 * kMegabyte;
  choice.shared_byte_count = 40 * kMegabyte;
  choice.unsent_count = 3;
  urnet::SidecarOldVersionsCheckedFileList files;
  for (int i = 1; i <= 14; ++i) {
    urnet::SidecarOldVersionsCheckedFile file;
    file.path = "Photos/IMG_" + std::to_string(1000 + i) + ".jpg";
    file.version_count = 2 + i % 3;
    files.push_back(file);
  }
  choice.files = files;
  choice.stay_ids = urnet::StringList{urnet::SidecarOldVersionsStaySmallFiles, urnet::SidecarOldVersionsStayOffline};
  choice.when_id = when;
  choice.confirm_name = "Photos";
  if (choice.when_id == urnet::SidecarOldVersionsWhenNow) choice.confirm_word = "DELETE";
  now.choice = choice;
  return now;
}

}  // namespace

void AddOldVersions(Areas& areas) {
  areas.AddScreen(kOldVersions, MakesScreen<OldVersionsScreen>());
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<OldVersionsScreen>(sample),
                            .at = {{kOldVersions, ""}}});
  };
  add("old-versions", SamplePlaces());
  Snapshot none = SamplePlaces();
  none.places.reset();
  none.read = SampleRead(urnet::SidecarReadEmpty);
  add("old-versions-none", none);
  add("old-versions-files", SampleFiles());
  Snapshot counting = SampleFiles();
  counting.folder->read = SampleRead(urnet::SidecarReadLoading);
  counting.folder->rows.reset();
  counting.deletions.reset();
  add("old-versions-counting", counting);
  add("old-versions-check", SampleCheck(urnet::SidecarOldVersionsWhenNone));
  add("old-versions-check-now", SampleCheck(urnet::SidecarOldVersionsWhenNow));
  auto unknown = SampleCheck(urnet::SidecarOldVersionsWhenNone);
  unknown.choice->stay_ids->push_back("something_new");
  add("old-versions-check-unknown", unknown);
  Snapshot refused = SampleCheck(urnet::SidecarOldVersionsWhenNone);
  refused.choice->check_key.clear();
  refused.choice->error_id = urnet::SidecarOldVersionsErrorChanged;
  add("old-versions-check-again", refused);
  Snapshot done = SampleFiles();
  done.done = urnet::SidecarOldVersionsDone{};
  done.done->path = "Photos";
  done.done->runs_at_millis = kSampleTime;
  done.done->small_files_stay = true;
  add("old-versions-done", done);
}

}  // namespace urnw::sidecar::storage
