// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Burner/MailFileSheet.h"

#include <filesystem>
#include <mutex>
#include <system_error>
#include <utility>
#include <vector>

#include <winrt/Windows.Storage.h>
#include <winrt/Windows.System.h>

#include "Log.h"
#include "PageContext.h"
#include "Paths.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Shell/Pickers.h"
#include "Strings.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

winrt::fire_and_forget Sweep() {
  co_await winrt::resume_background();
  urnet::removeSidecarMailFiles(MailFileDirectory());
}

// The system's window for a new file made an empty one: it goes where nothing was put in it.
void RemoveEmpty(const std::wstring& path) {
  std::error_code error;
  if (std::filesystem::file_size(path, error) == 0 && !error) std::filesystem::remove(path, error);
}
winrt::fire_and_forget RemoveEmptyLater(std::wstring path) {
  co_await winrt::resume_background();
  RemoveEmpty(path);
}

// Windows copies it, so the mark that it came from outside goes along, and the sdk sees that
// it is there. `then` hears whether it was saved, and whether that disk holds such marks.
winrt::fire_and_forget CopyOut(std::wstring from, std::wstring to, Post main, std::function<void(bool, bool)> then) {
  co_await winrt::resume_background();
  std::error_code error;
  const bool stood = 0 < std::filesystem::file_size(to, error) && !error;
  const HRESULT copied = ::CopyFile2(from.c_str(), to.c_str(), nullptr);
  bool marked = false;
  if (SUCCEEDED(copied)) {
    marked = urnet::markSavedSidecarMailFile(Narrow(to));
  } else {
    LogWarn("sidecar: a file of a message was not saved: {:#x}", static_cast<uint32_t>(copied));
    // no half of it stays where there was nothing
    if (!stood) std::filesystem::remove(to, error);
  }
  main([then = std::move(then), saved = SUCCEEDED(copied), marked] { then(saved, marked); });
}

// With the program that Windows has for such a file. From the UI thread, where `then` is told.
winrt::fire_and_forget OpenFile(std::wstring path, std::function<void(bool opened)> then) {
  bool opened = false;
  try {
    const auto file = co_await winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(path);
    opened = co_await winrt::Windows::System::Launcher::LaunchFileAsync(file);
  } catch (const winrt::hresult_error& error) {
    LogWarn("sidecar: a file of a message did not open: {:#x}", static_cast<uint32_t>(error.code()));
  }
  then(opened);
}

// Its name says one kind of file and its content is another.
hstring OtherKind(const urnet::SidecarMailFile& file) {
  if (!NamesBothKinds(file.format, file.name_format)) return Loc("burner_file_other_kind");
  return Say("burner_file_name_says", InSentence(file.name_format), InSentence(file.format));
}

}  // namespace

std::string MailFileDirectory() { return Narrow((StorageRoot(/*isService=*/false) / L"mail_files").wstring()); }

void ClearMailFiles() {
  // the shell may be made again while a message is open
  static std::once_flag once;
  std::call_once(once, [] { Sweep(); });
}

MailFileSheet::MailFileSheet(kit::FrameworkElement over, const ScreenContext& context, Post main, Ways ways)
    : over_(std::move(over)), context_(context), main_(std::move(main)), ways_(std::move(ways)) {}

MailFileSheet::~MailFileSheet() { Close(); }

void MailFileSheet::Open(const urnet::SidecarMailFile& file) {
  Close();
  ++number_;
  file_ = file;
  Draw();
}

void MailFileSheet::Close() {
  if (!file_) return;
  sheet_.Close();
  Left();
}

void MailFileSheet::Left() {
  ++number_;
  // what is on its way is for nobody now. One that was opened stays until the page is left:
  // its program reads it when it likes
  if (std::exchange(reading_, false)) ways_.drop();
  file_.reset();
  busy_ = Act::None;
  path_.clear();
  unmarked_ = false;
  said_ = {};
}

void MailFileSheet::ShowRead(const Copy& copy) {
  if (file_ && (!copy || copy->path.empty())) NotRead(copy);
}

void MailFileSheet::Draw() {
  if (!file_) return;
  const urnet::SidecarMailFile& file = *file_;
  const hstring name = NameText(file.name);
  const bool wrong = file.disagrees || file.runs;
  SheetParts parts{.title = name.empty() ? Loc("burner_attachment") : name, .leave = Loc("close")};
  parts.items.push_back({.key = "facts", .part = kit::Note{FactsLine({NameText(file.format), SizeText(file.byte_count)})}});
  if (file.disagrees) AddSaid(parts.items, "kind", OtherKind(file), kit::Tone::Danger);
  if (file.runs) AddSaid(parts.items, "runs", Loc("burner_file_runs"), kit::Tone::Danger);
  const auto act = [this](const char* key, Act which, void (MailFileSheet::*run)()) {
    return kit::Action{.label = Loc(key),
                       .run = [this, run] { (this->*run)(); },
                       .enabled = busy_ == Act::None || busy_ == which,
                       .busy = busy_ == which};
  };
  kit::Action save = act("save", Act::Save, &MailFileSheet::Save);
  if (file.can_open) {
    parts.items.push_back({.key = "save", .part = kit::Actions{{std::move(save)}}});
    parts.action = act("migration_bar_open", Act::Open, &MailFileSheet::OpenIt);
  } else {
    // the one way on, and no more than that where something is wrong with it
    save.plain = wrong;
    parts.action = std::move(save);
  }
  AddSaid(parts.foot, "said", reading_ ? Loc("burner_file_reading") : said_, reading_ ? kit::Tone::Neutral : tone_);
  if (unmarked_) AddSaid(parts.foot, "unmarked", Loc("burner_file_unmarked"), kit::Tone::Neutral);
  sheet_.Show(over_, context_, std::move(parts), [this] { Left(); });
}

void MailFileSheet::Say(const hstring& words, kit::Tone tone) {
  busy_ = Act::None;
  said_ = words;
  tone_ = tone;
  Draw();
}

void MailFileSheet::NotRead(const Copy& copy) {
  const std::string error = copy ? copy->error_id : std::string();
  if (error == urnet::SidecarMailFileCopyGone) {
    Say(Loc("burner_gone"), kit::Tone::Danger);
  } else if (error == urnet::SidecarMailFileCopyOffline) {
    const std::wstring receiver = InSentence(copy->receiver);
    Say(sidecar::Say("burner_search_device_offline",
                     receiver.empty() ? std::wstring{Loc("burner_provider_other_device")} : receiver),
        kit::Tone::Caution);
  } else {
    Say(Loc("burner_file_failed"), kit::Tone::Danger);
  }
}

bool MailFileSheet::TellsUnmarked(bool unmarked) {
  return unmarked && !std::exchange(toldUnmarked_, true);
}

// `then` gets where the copy is, while this sheet is open; "" where it couldn't be read,
// which the sheet says by then, or where it is closed.
void MailFileSheet::Read(Act act, std::function<void(const std::wstring& path, bool unmarked)> then) {
  // the one read before is gone with it
  path_.clear();
  unmarked_ = false;
  busy_ = act;
  reading_ = true;
  Draw();
  ways_.read(file_->number, [this, alive = std::weak_ptr<bool>(alive_), sheet = number_,
                             then = std::move(then)](const Copy& copy) {
    if (alive.expired() || sheet != number_) {
      then({}, false);
      return;
    }
    reading_ = false;
    if (!copy || copy->path.empty()) {
      NotRead(copy);
      then({}, false);
      return;
    }
    then(Widen(copy->path), copy->unmarked);
  });
}

// The system's window asks before it takes the place of a file.
void MailFileSheet::Save() {
  const std::wstring whole = file_->name.empty() ? std::wstring{Loc("burner_attachment")} : Widen(file_->name);
  const SaveName name = SaveNameOf(whole);
  const std::wstring kind = file_->format.empty() ? std::wstring{Loc("burner_attachment")} : Widen(file_->format);
  PickNewFile(name.stem, name.extension, kind,
              [this, alive = std::weak_ptr<bool>(alive_), sheet = number_](const std::wstring& target) {
                if (alive.expired() || sheet != number_) {
                  RemoveEmptyLater(target);
                } else {
                  SaveTo(target);
                }
              });
}

void MailFileSheet::SaveTo(const std::wstring& target) {
  Read(Act::Save, [this, target, alive = std::weak_ptr<bool>(alive_), sheet = number_](const std::wstring& path, bool) {
    if (path.empty()) {
      RemoveEmptyLater(target);
      return;
    }
    Draw();
    // it ends whether or not the sheet is still open
    CopyOut(path, target, main_, [this, alive, sheet](bool saved, bool marked) {
      // with the sheet closed, the person may have asked for another file by now: that, or
      // the page's end, lets this copy go
      if (alive.expired() || sheet != number_) return;
      ways_.drop();
      unmarked_ = saved && TellsUnmarked(!marked);
      Say(Loc(saved ? "burner_file_saved" : "burner_file_save_failed"), saved ? kit::Tone::Good : kit::Tone::Danger);
    });
  });
}

void MailFileSheet::OpenIt() {
  if (!path_.empty()) {
    Launch();
    return;
  }
  Read(Act::Open, [this](const std::wstring& path, bool unmarked) {
    if (path.empty()) return;
    path_ = path;
    if (TellsUnmarked(unmarked)) {
      // no warning comes before it opens: the person reads this, and presses once more
      unmarked_ = true;
      Say({});
    } else {
      Launch();
    }
  });
}

void MailFileSheet::Launch() {
  busy_ = Act::Open;
  Draw();
  OpenFile(path_, [this, alive = std::weak_ptr<bool>(alive_), sheet = number_](bool opened) {
    if (alive.expired() || sheet != number_) return;
    Say(opened ? hstring{} : Loc("something_went_wrong"), kit::Tone::Danger);
  });
}

}  // namespace urnw::sidecar::burner
