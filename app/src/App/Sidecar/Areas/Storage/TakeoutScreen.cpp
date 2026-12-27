// Storage > Take everything out (ST21): a copy of what the person has that opens with
// ordinary programs, in a folder of theirs. It isn't sealed, and the page says so before the
// button. Only the person starts it: their press opens the folder's window, and ur asks for
// this computer's unlock itself. Nothing is chosen ahead, saved logins least of all.
//
// Folders are the person's own: text, and in no log.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Storage/Storage.h"
#include "Sidecar/Core/TakeoutWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Pickers.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::storage {

using kit::hstring;

namespace {

using Controller = urnet::SidecarTakeoutViewController;
using Snapshot = urnet::SidecarTakeoutSnapshot;
using Items = std::vector<kit::Item>;

// What isn't in the copy, before the person asks for all of it.
constexpr size_t kLeftShown = 3;

hstring LeftText(const urnet::SidecarTakeoutLeft& left) {
  const TakeoutLeftWords words = TakeoutLeftKey(left.left_id);
  if (!words.key) return {};
  return words.counted ? SayCount(words.key, left.count, left.count) : Loc(words.key);
}

// A part, or a folder or a repository in one, that can't be read whole. "" for a part that this
// app doesn't know.
hstring MissingText(const urnet::SidecarTakeoutMissing& missing) {
  const char* part = TakeoutPartKey(missing.part_id);
  if (missing.name.empty()) return part ? Loc(part) : hstring{};
  if (!part) return bot::PathText(missing.name);
  return Say("takeout_missing_named", InSentence(Loc(part)), InSentence(bot::PathText(missing.name)));
}

// "" for nothing, and where the person closed the unlock.
hstring ErrorText(const std::string& id) {
  const std::string kind = urnet::sidecarUnlockKindOf(id);
  if (kind == urnet::SidecarUnlockKindQuiet) return {};
  const char* key = kind == urnet::SidecarUnlockKindNone ? TakeoutErrorKey(id) : TakeoutUnlockKey(id);
  return key ? Loc(key) : hstring{};
}

hstring About(int64_t byteCount, bool about) {
  return about ? Say("takeout_size_about", SizeInSentence(byteCount)) : SizeText(byteCount);
}

hstring ProgressText(const Snapshot& now) {
  return Say("takeout_progress", SizeInSentence(now.done_byte_count), SizeInSentence(now.total_byte_count));
}

class TakeoutScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TakeoutScreen(const ScreenContext& context) : ControllerScreen(context, Loc("takeout_title")) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTakeoutViewController(api); },
         // each time the page comes into sight the logins are off, and what there is is counted
         [](const Controller& c) {
           c.setLogins(false);
           c.measure();
         });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    now_ = snapshot ? *snapshot : Snapshot();
    isThere_ = snapshot != nullptr;
    face_ = snapshot ? TakeoutFaceOf(now_.state_id) : TakeoutFace::Unknown;
    if (face_ != TakeoutFace::Ask) picked_.reset();
    if (!AsksWord()) word_.clear();
    if (asked_ != now_.asks_word) {
      asked_ = now_.asks_word;
      word_.clear();
      ++wordFill_;
    }
    BeginWithPicked();
    DrawPage();
  }

  // A folder that was picked before the person left begins nothing once they are back.
  void OnSight(const Sight& sight) override {
    if (!sight.shown) picked_.reset();
  }

 private:
  void DrawPage() {
    const std::wstring unread{Loc("storage_unread")};
    Items items{ReadItem(isThere_ ? &now_ : nullptr, {.empty = unread, .failed = unread})};
    if (now_.read_only && face_ != TakeoutFace::Unknown) {
      items.push_back({.key = "ended", .part = kit::Note{Loc("takeout_plan_ended")}});
    }
    if (face_ == TakeoutFace::Ask) AddAsk(items);
    if (face_ == TakeoutFace::Running) AddRunning(items);
    if (face_ == TakeoutFace::Stopped) AddStopped(items);
    if (face_ == TakeoutFace::Done) AddDone(items);
    AddWord(items);
    AddError(items);
    Show(std::move(items));
    DrawFoot();
  }

  // ---- before it ----

  void AddAsk(Items& items) {
    items.push_back({.key = "about", .part = kit::Note{Loc("takeout_about")}});
    kit::Group parts;
    for (const auto& part : ValuesOf(now_.parts)) {
      const char* name = TakeoutPartKey(part.part_id);
      if (!name) continue;
      parts.rows.push_back({.key = "part-" + part.part_id,
                            .title = Loc(name),
                            .whole = true,
                            .end = kit::End::Value(FactsLine({0 < part.count ? CountText(part.count) : hstring{},
                                                              // nothing of it could be read, so its size isn't known
                                                              part.unread && part.byte_count == 0
                                                                  ? hstring{}
                                                                  : About(part.byte_count, part.about)}))});
    }
    // where counting failed it says so under the page, with Retry
    if (now_.state_id != urnet::SidecarTakeoutStateReady && now_.error_id.empty()) {
      parts.rows.push_back({.key = "counting",
                            .title = Loc("takeout_measuring"),
                            .whole = true,
                            .end = kit::End::Busy(Loc("takeout_measuring"))});
    }
    if (!parts.rows.empty()) items.push_back({.key = "parts", .part = std::move(parts)});
    if (KnowsRoom() && now_.has_room) {
      items.push_back({.key = "whole",
                       .part = kit::Note{Say("takeout_needs", SizeInSentence(now_.need_byte_count),
                                             SizeInSentence(now_.free_byte_count))}});
    } else if (0 < now_.byte_count) {
      items.push_back({.key = "whole", .part = kit::Note{About(now_.byte_count, now_.about)}});
    }
    AddMissing(items, "takeout_missing_now");
    AddLeft(items);
    if (now_.can_logins) {
      items.push_back(
          {.key = "logins",
           .part = kit::Group{{{.key = "logins-row",
                                .title = Loc("takeout_logins"),
                                .whole = true,
                                .supporting = Loc("takeout_logins_warning"),
                                .end = kit::End::Switch(now_.logins,
                                                        [this](bool include) {
                                                          Press([include](const Controller& c) {
                                                            c.setLogins(include);
                                                          });
                                                        }),
                                .enabled = !IsBeginning()}}}});
    }
    items.push_back({.key = "plain", .part = kit::Attention{.title = Loc("takeout_plain")}});
  }

  // What belongs in the copy and can't be read: before the button of one made now, and in place
  // of "ready" over one that has ended. The warning itself is never folded away.
  void AddMissing(Items& items, const char* key) {
    if (now_.missing_count <= 0) return;
    items.push_back({.key = "missing-title", .part = kit::Attention{.title = Loc(key)}});
    std::vector<kit::Row> all;
    for (const auto& missing : ValuesOf(now_.missing)) {
      const hstring text = MissingText(missing);
      if (text.empty()) continue;
      kit::Row row{.key = "missing-" + std::to_string(all.size()), .title = text, .whole = true};
      if (0 < missing.count) row.supporting = SayCount("takeout_missing_count", missing.count, missing.count);
      if (0 < missing.byte_count) row.end = kit::End::Value(SizeText(missing.byte_count));
      all.push_back(std::move(row));
    }
    const size_t listed = all.size();
    const size_t shown = TakeoutMissingRows(listed, allMissing_);
    kit::Group rows;
    rows.rows.assign(std::make_move_iterator(all.begin()),
                     std::make_move_iterator(all.begin() + static_cast<ptrdiff_t>(shown)));
    if (shown < listed) {
      rows.rows.push_back({.key = "missing-more", .title = Loc("bot_run_show_more"), .press = [this] {
                             allMissing_ = true;
                             DrawPage();
                           }});
    }
    if (!rows.rows.empty()) items.push_back({.key = "missing", .part = std::move(rows)});
    // the file that names them all is in the copy: before it there is none
    const int64_t more = TakeoutMissingMore(now_.missing_count, listed, shown);
    if (face_ == TakeoutFace::Done && 0 < more) {
      items.push_back({.key = "missing-rest", .part = kit::Note{SayCount("takeout_missing_more", more, more)}});
    }
  }

  void AddLeft(Items& items) {
    kit::Group rows;
    for (const auto& left : ValuesOf(now_.left)) {
      const hstring text = LeftText(left);
      if (text.empty()) continue;
      if (!allLeft_ && rows.rows.size() == kLeftShown) {
        rows.rows.push_back({.key = "left-more", .title = Loc("bot_run_show_more"), .press = [this] {
                               allLeft_ = true;
                               DrawPage();
                             }});
        break;
      }
      rows.rows.push_back({.key = "left-" + left.left_id, .title = text, .whole = true});
    }
    if (rows.rows.empty()) return;
    items.push_back({.key = "left-title", .part = kit::SectionTitle{Loc("takeout_left_title")}});
    items.push_back({.key = "left", .part = std::move(rows)});
  }

  // Whether the room in the folder that was picked is known.
  bool KnowsRoom() const { return !now_.place.empty() && !now_.reading_place && 0 <= now_.free_byte_count; }

  // ---- during and after it ----

  void AddRunning(Items& items) {
    const char* part = TakeoutPartKey(now_.running_part_id);
    const hstring activity = now_.state_id == urnet::SidecarTakeoutStateWaiting ? Loc("takeout_waiting")
                             : part ? Say("takeout_running", InSentence(Loc(part)))
                                    : Loc("storage_export_copying");
    items.push_back(
        {.key = "progress",
         .part = kit::ProgressLines{.progress = kit::ProgressOfCount(now_.done_byte_count, 0, now_.total_byte_count),
                                    .words = ProgressText(now_),
                                    .activity = activity}});
  }

  void AddStopped(Items& items) {
    items.push_back({.key = "stopped-title", .part = kit::SectionTitle{Loc("takeout_stopped")}});
    items.push_back({.key = "stopped", .part = kit::Note{Loc("takeout_stopped_line")}});
    items.push_back(
        {.key = "start-over",
         .part = kit::Actions{.actions = {{.label = Loc("takeout_start_over"),
                                           .run = [this] { Press([](const Controller& c) { c.clearStopped(); }); },
                                           .enabled = !IsBeginning()}}}});
  }

  void AddDone(Items& items) {
    if (0 < now_.missing_count) {
      AddMissing(items, "takeout_missing_done");
    } else {
      items.push_back({.key = "done-title", .part = kit::SectionTitle{Loc("takeout_done")}});
    }
    if (!now_.done) return;
    const urnet::SidecarTakeoutDone& done = *now_.done;
    items.push_back({.key = "done", .part = kit::Note{Say("takeout_done_line", SizeInSentence(done.byte_count))}});
    if (0 < done.unread_count) {
      items.push_back({.key = "unread",
                       .part = kit::Note{SayCount("takeout_left_unread", done.unread_count, done.unread_count)}});
    }
    if (!done.folder.empty()) {
      items.push_back({.key = "folder",
                       .part = kit::Group{{{.key = "folder-row", .title = bot::PathText(done.folder), .whole = true}}}});
    }
  }

  // ---- the word, and why nothing was done ----

  // A computer that can't ask for its unlock has a word typed instead.
  bool AsksWord() const {
    return !now_.asks_word.empty() && (face_ == TakeoutFace::Ask || face_ == TakeoutFace::Stopped);
  }
  bool HasWord() const { return now_.asks_word.empty() || !word_.empty(); }

  // The folder that was picked stays while the word is typed: the copy begins there, and no
  // other window opens.
  bool HasPlace() const { return AsksWord() && !now_.place.empty() && now_.can_begin; }

  void AddWord(Items& items) {
    if (!AsksWord()) return;
    if (HasPlace()) {
      const std::string& name = now_.place_name.empty() ? now_.place : now_.place_name;
      items.push_back(
          {.key = "place",
           .part = kit::Group{{{.key = "place-row", .title = bot::PathText(name), .whole = true}}}});
    }
    items.push_back({.key = "word",
                     .part = kit::Field{.label = Say("takeout_type_word", InSentence(NameText(asked_))),
                                        .fill = wordFill_,
                                        .enabled = !IsBeginning(),
                                        .exact = true,
                                        .edited = [this](std::string text) {
                                          word_ = std::move(text);
                                          DrawPage();
                                        }}});
  }

  void AddError(Items& items) {
    hstring why = ErrorText(noPath_ ? std::string(urnet::SidecarTakeoutErrorFolder) : now_.error_id);
    if (why.empty() && face_ == TakeoutFace::Ask && KnowsRoom() && !now_.has_room) {
      why = Say("takeout_no_room", SizeInSentence(now_.need_byte_count), SizeInSentence(now_.free_byte_count));
    }
    if (why.empty()) return;
    std::optional<kit::Action> again;
    if (face_ == TakeoutFace::Ask && !noPath_ && now_.place.empty() &&
        now_.state_id != urnet::SidecarTakeoutStateReady) {
      again = kit::Action{.label = Loc("retry"), .run = [this] { Press([](const Controller& c) { c.measure(); }); }};
    }
    items.push_back(MessageItem("error", why, std::move(again)));
  }

  // ---- the buttons ----

  bool IsBeginning() const { return picked_.has_value() || !now_.act_id.empty(); }

  void DrawFoot() {
    const bool rests = !IsBeginning();
    std::vector<kit::Action> foot;
    if (face_ == TakeoutFace::Ask) {
      foot.push_back({.label = Loc("takeout_begin"),
                      .run =
                          [this] {
                            if (HasPlace()) {
                              Press([word = word_](const Controller& c) { c.begin(word); });
                              return;
                            }
                            ChooseFolder([this](const std::string& path) {
                              picked_ = Picked{path, now_.version};
                              Press([path](const Controller& c) { c.choosePlace(path, ""); });
                              DrawPage();
                            });
                          },
                      .enabled = now_.state_id == urnet::SidecarTakeoutStateReady && rests && HasWord(),
                      .busy = !rests});
      // another one in its place, which begins nothing
      if (HasPlace()) {
        foot.push_back({.label = Loc("storage_export_choose"),
                        .run =
                            [this] {
                              ChooseFolder([this](const std::string& path) {
                                Press([path](const Controller& c) { c.choosePlace(path, ""); });
                              });
                            },
                        .enabled = rests});
      }
    } else if (face_ == TakeoutFace::Running) {
      foot.push_back({.label = Loc("cancel"),
                      .run = [this] { Press([](const Controller& c) { c.cancel(); }); },
                      .enabled = now_.can_cancel && rests,
                      .busy = now_.act_id == urnet::SidecarTakeoutActCancel,
                      .plain = true});
    } else if (face_ == TakeoutFace::Stopped) {
      foot.push_back({.label = Loc("takeout_go_on"),
                      .run = [this] { GoOn(""); },
                      .enabled = now_.can_go_on && rests && HasWord(),
                      .busy = now_.act_id == urnet::SidecarTakeoutActGoOn});
      if (TakeoutFolderMoved(now_.error_id)) {
        foot.push_back({.label = Loc("storage_export_choose"),
                        .run = [this] { ChooseFolder([this](const std::string& path) { GoOn(path); }); },
                        .enabled = rests && HasWord()});
      }
    } else if (face_ == TakeoutFace::Done) {
      const kit::Action close{.label = Loc("done"),
                              .run = [this] { Press([](const Controller& c) { c.clearDone(); }); },
                              .plain = true};
      if (now_.done && !now_.done->folder.empty()) {
        foot.push_back({.label = Loc("takeout_open_folder"),
                        .run = [folder = now_.done->folder] { ShowFolder(folder, L"README.txt"); }});
      }
      foot.push_back(close);
    }
    page().SetFoot(std::move(foot));
  }

  void GoOn(const std::string& path) {
    Press([path, word = word_](const Controller& c) { c.goOn(path, "", word); });
  }

  // The folder was picked: the copy begins once the page's snapshot is of it.
  void BeginWithPicked() {
    if (!picked_) return;
    const TakeoutStart start = TakeoutStartOf({.isPlace = now_.place == picked_->path,
                                               .isReading = now_.reading_place,
                                               .canBegin = now_.can_begin && now_.act_id.empty(),
                                               .hasError = !now_.error_id.empty() && now_.version != picked_->version});
    if (start == TakeoutStart::Wait) return;
    picked_.reset();
    if (start == TakeoutStart::Begin) Press([word = word_](const Controller& c) { c.begin(word); });
  }

  // Whatever the person does next, the folder that had no path here is a thing of the past.
  void Press(std::function<void(const Controller&)> act) {
    noPath_ = false;
    Act(std::move(act));
  }

  // The person's press alone opens the window, and what they choose there goes to `then`.
  void ChooseFolder(std::function<void(const std::string& path)> then) {
    PickFolder([this, weak = weak_from_this(), then = std::move(then)](std::string path) {
      if (!weak.lock()) return;
      // one on a phone or a camera has no path to write to
      noPath_ = path.empty();
      if (noPath_) {
        DrawPage();
      } else {
        then(path);
      }
    });
  }

  struct Picked {
    std::string path;
    // the snapshot's as it was picked
    int64_t version = 0;
  };

  Snapshot now_;
  bool isThere_ = false;
  TakeoutFace face_ = TakeoutFace::Unknown;
  std::optional<Picked> picked_;
  bool noPath_ = false;
  bool allLeft_ = false;
  bool allMissing_ = false;
  // the word that is asked for, what was typed of it, and which field it is in
  std::string asked_;
  std::string word_;
  int64_t wordFill_ = 0;
};

// ---- to look at with no account ------------------------------------------------------

Snapshot SampleReady() {
  Snapshot now;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.state_id = urnet::SidecarTakeoutStateReady;
  const auto part = [&now](const char* id, int64_t count, int64_t byteCount, bool about = false) {
    urnet::SidecarTakeoutPart one;
    one.part_id = id;
    one.count = count;
    one.byte_count = byteCount;
    one.about = about;
    if (!now.parts) now.parts.emplace();
    now.parts->push_back(one);
  };
  part(urnet::SidecarTakeoutPartFiles, 1'204, 3'100'000'000);
  part(urnet::SidecarTakeoutPartRepositories, 6, 420'000'000, true);
  part(urnet::SidecarTakeoutPartMail, 8'310, 940'000'000);
  part(urnet::SidecarTakeoutPartSessions, 57, 38'000'000);
  part(urnet::SidecarTakeoutPartPrograms, 4, 12'000'000);
  part(urnet::SidecarTakeoutPartSettings, 21, 96'000);
  const auto left = [&now](const char* id, int64_t count = 0) {
    urnet::SidecarTakeoutLeft one;
    one.left_id = id;
    one.count = count;
    if (!now.left) now.left.emplace();
    now.left->push_back(one);
  };
  left(urnet::SidecarTakeoutLeftOldVersions, 312);
  left(urnet::SidecarTakeoutLeftElsewhere, 2);
  left(urnet::SidecarTakeoutLeftCalendars);
  left(urnet::SidecarTakeoutLeftPasskeys);
  left(urnet::SidecarTakeoutLeftLogins);
  now.byte_count = now.need_byte_count = 4'510'096'000;
  now.about = true;
  now.free_byte_count = -1;
  now.can_logins = true;
  now.login_count = 84;
  return now;
}

// Six rows, and three more that only the copy's own file names.
void AddSampleMissing(Snapshot& now) {
  const auto missing = [&now](const char* part, const char* name, int64_t count, int64_t byteCount) {
    urnet::SidecarTakeoutMissing one;
    one.part_id = part;
    one.name = name;
    one.count = count;
    one.byte_count = byteCount;
    if (!now.missing) now.missing.emplace();
    now.missing->push_back(one);
  };
  missing(urnet::SidecarTakeoutPartMail, "", 0, 0);
  missing(urnet::SidecarTakeoutPartFiles, "Photos", 214, 1'900'000'000);
  missing(urnet::SidecarTakeoutPartFiles,
          "A folder with a very long name of its own that goes on for more than a line of the page", 1, 0);
  missing(urnet::SidecarTakeoutPartRepositories, "render-server", 0, 38'000'000);
  missing(urnet::SidecarTakeoutPartRepositories, "site", 0, 0);
  missing(urnet::SidecarTakeoutPartSessions, "", 12, 0);
  now.missing_count = 9;
}

void AddTakeoutPreviews(Areas& areas) {
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account, .detail = MakesSample<TakeoutScreen>(std::move(sample))});
  };
  const Snapshot ready = SampleReady();
  add("takeout", ready);
  Snapshot counting = ready;
  counting.state_id = urnet::SidecarTakeoutStateCounting;
  counting.parts->resize(2);
  counting.byte_count = 0;
  add("takeout-counting", counting);
  Snapshot part = ready;
  AddSampleMissing(part);
  add("takeout-missing", part);
  Snapshot full = ready;
  full.logins = true;
  full.place = "D:\\Backup";
  full.free_byte_count = 1'200'000'000;
  add("takeout-no-room", full);
  Snapshot typed = ready;
  typed.can_logins = false;
  typed.read_only = true;
  typed.asks_word = "copy";
  typed.place = "D:\\Backup";
  typed.free_byte_count = 90'000'000'000;
  typed.has_room = typed.can_begin = true;
  typed.error_id = urnet::SidecarTakeoutErrorTyped;
  add("takeout-word", typed);

  Snapshot running;
  running.read = SampleRead(urnet::SidecarReadContent);
  running.state_id = urnet::SidecarTakeoutStateRunning;
  running.running_part_id = urnet::SidecarTakeoutPartMail;
  running.done_byte_count = 3'700'000'000;
  running.total_byte_count = 4'510'096'000;
  running.can_cancel = true;
  add("takeout-running", running);
  running.state_id = urnet::SidecarTakeoutStateWaiting;
  add("takeout-waiting", running);
  Snapshot stopped = running;
  stopped.state_id = urnet::SidecarTakeoutStateStopped;
  stopped.can_cancel = false;
  stopped.can_go_on = true;
  add("takeout-stopped", stopped);
  stopped.error_id = urnet::SidecarTakeoutErrorFolderGone;
  add("takeout-folder-gone", stopped);
  Snapshot done;
  done.read = SampleRead(urnet::SidecarReadContent);
  done.state_id = urnet::SidecarTakeoutStateDone;
  done.done = urnet::SidecarTakeoutDone{};
  done.done->folder = "D:\\Backup\\ur-takeout-example-2026-12-27";
  done.done->byte_count = 4'498'000'000;
  done.done->file_count = 9'614;
  done.done->unread_count = 3;
  add("takeout-done", done);
  AddSampleMissing(done);
  add("takeout-done-missing", done);
}

}  // namespace

hstring TakeoutLine(const std::optional<urnet::SidecarTakeoutSnapshot>& now) {
  switch (now ? TakeoutFaceOf(now->state_id) : TakeoutFace::Unknown) {
    case TakeoutFace::Running:
      return ProgressText(*now);
    case TakeoutFace::Stopped:
      return Loc("takeout_stopped");
    case TakeoutFace::Done:
      // one that isn't whole is not called ready: its page says what it goes without
      return Loc(0 < now->missing_count ? "takeout_incomplete" : "takeout_done");
    case TakeoutFace::Ask:
    case TakeoutFace::Unknown:
      break;
  }
  return Loc(now && now->read_only ? "takeout_plan_ended" : "takeout_row_line");
}

void AddTakeout(Areas& areas) {
  areas.AddScreen(kTakeout, MakesScreen<TakeoutScreen>());
  AddTakeoutPreviews(areas);
}

}  // namespace urnw::sidecar::storage
