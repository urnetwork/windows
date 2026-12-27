// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/CalendarOffer.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <utility>

#include <winrt/Windows.Storage.h>
#include <winrt/Windows.System.h>

#include "Log.h"
#include "PageContext.h"
#include "Paths.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/ThreadRows.h"
#include "Sidecar/Areas/GoApps/GoAppWords.h"
#include "Sidecar/Areas/Settings/EventWords.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Words.h"
#include "Strings.h"

namespace urnw::sidecar::bot {

using kit::hstring;
using pages::Loc;

namespace {

constexpr int kNoteLineCount = 3;

std::filesystem::path CalendarFileDirectory() { return StorageRoot(/*isService=*/false) / L"calendar_files"; }

winrt::fire_and_forget Sweep() {
  co_await winrt::resume_background();
  std::error_code error;
  std::filesystem::remove_all(CalendarFileDirectory(), error);
}

// Each in a folder of its own, since the program that has the last one open may hold it.
std::filesystem::path WriteEvent(const std::string& name, const std::string& content) {
  static std::atomic<uint64_t> number{0};
  const std::filesystem::path directory =
      CalendarFileDirectory() / (std::to_wstring(::GetTickCount64()) + L"-" + std::to_wstring(++number));
  std::error_code error;
  std::filesystem::create_directories(directory, error);
  // the name alone, whatever stands before it
  const std::filesystem::path path = directory / std::filesystem::path(Widen(name)).filename();
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  file.write(content.data(), static_cast<std::streamsize>(content.size()));
  file.close();
  return file ? path : std::filesystem::path{};
}

// Opens the event with the program Windows has for calendar files. From the UI thread, where
// `then` is told.
winrt::fire_and_forget OpenEvent(std::string name, std::string content, std::function<void(bool opened)> then) {
  const winrt::apartment_context ui;
  bool opened = false;
  try {
    co_await winrt::resume_background();
    const std::filesystem::path path = WriteEvent(name, content);
    co_await ui;
    if (!path.empty()) {
      const auto file = co_await winrt::Windows::Storage::StorageFile::GetFileFromPathAsync(path.wstring());
      opened = co_await winrt::Windows::System::Launcher::LaunchFileAsync(file);
    }
  } catch (const winrt::hresult_error& error) {
    LogWarn("sidecar: an event did not open: {:#x}", static_cast<uint32_t>(error.code()));
  } catch (const std::exception&) {
    LogWarn("sidecar: an event was not written");
  }
  co_await ui;
  then(opened);
}

hstring StateWords(const std::string& state) {
  if (state == urnet::SidecarCalendarOfferOpened) return Loc("calendar_offer_opened");
  if (state == urnet::SidecarCalendarOfferAdded) return Loc("calendar_offer_added");
  if (state == urnet::SidecarCalendarOfferDeclined) return Loc("calendar_offer_declined");
  return {};
}

hstring ErrorWords(const std::string& error) {
  if (error.empty()) return {};
  if (error == urnet::SidecarCalendarOfferErrorNotOpened) return Loc("calendar_offer_not_opened");
  if (error == urnet::SidecarStaleOffline) return Loc("connected_apps_unconfirmed");
  return Loc("calendar_offer_failed");
}

}  // namespace

void ClearCalendarFiles() {
  // the shell may be made again while an event is open
  static std::once_flag once;
  std::call_once(once, [] { Sweep(); });
}

CalendarOffer::CalendarOffer(SidecarHost& host)
    : host_(host),
      holder_(host.MakeLoops(), [this](const std::shared_ptr<const Snapshot>& snapshot) { Take(snapshot); }) {}

CalendarOffer::~CalendarOffer() { *living_ = false; }

void CalendarOffer::Set(const std::string& offer) {
  if (std::exchange(offer_, offer) == offer) return;
  holder_.Close();
  open_.clear();
  openedNumber_ = 0;
  Take(nullptr);
  const auto attached = host_.attached();
  if (offer.empty() || !attached) return;
  holder_.Open([attached, offer] { return attached->sidecar.openCalendarOfferViewController(*attached->api, offer); });
}

void CalendarOffer::ShowSample(Snapshot sample) { Take(std::make_shared<const Snapshot>(std::move(sample))); }

void CalendarOffer::Take(std::shared_ptr<const Snapshot> snapshot) {
  snapshot_ = std::move(snapshot);
  Draw();
  if (snapshot_ && snapshot_->file) OpenFile();
}

void CalendarOffer::OpenFile() {
  const urnet::SidecarCalendarOfferFile& file = *snapshot_->file;
  if (std::exchange(openedNumber_, file.number) == file.number) return;
  OpenEvent(file.name, file.content, [this, living = living_, offer = offer_, id = file.event_id](bool opened) {
    if (!*living || offer != offer_) return;
    holder_.Act([id, opened](const Controller& controller) {
      if (opened) {
        controller.fileOpened(id);
      } else {
        controller.fileNotOpened(id);
      }
    });
  });
}

void CalendarOffer::Draw() {
  std::vector<kit::Item> items;
  if (snapshot_) {
    for (const auto& event : ValuesOf(snapshot_->events)) AddEvent(items, event);
  }
  root().Visibility(items.empty() ? winrt::Microsoft::UI::Xaml::Visibility::Collapsed
                                  : winrt::Microsoft::UI::Xaml::Visibility::Visible);
  cards_->Show(std::move(items));
}

void CalendarOffer::AddEvent(std::vector<kit::Item>& items, const urnet::SidecarCalendarOfferEvent& event) {
  const std::string& id = event.id;
  const hstring state = StateWords(event.state_id);
  kit::Group group;
  group.rows.push_back(
      {.key = "event:" + id,
       .title = event.title.empty() ? Loc("calendar_events_untitled") : NameText(event.title),
       .whole = true,
       .supporting = RowLines({settings::EventWhen(event.all_day, event.day, event.last_day, event.start_millis,
                                                   event.end_millis),
                               FactsLine({NameText(event.place),
                                          event.repeats ? Loc("calendar_events_repeats") : hstring{}}),
                               state}),
       .says = state});
  if (!event.notes.empty()) {
    const std::optional<std::string_view> folded = FoldedLines(event.notes, kNoteLineCount, false);
    const bool open = std::ranges::find(open_, id) != open_.end();
    kit::Row notes{.key = "notes:" + id,
                   .title = NameText(folded && !open ? std::string(*folded) : event.notes),
                   .whole = true};
    if (folded) {
      notes.supporting = Loc(open ? "bot_run_show_less" : "bot_run_show_more");
      notes.press = [this, id] {
        if (std::erase(open_, id) == 0) open_.push_back(id);
        Draw();
      };
    }
    group.rows.push_back(std::move(notes));
  }
  items.push_back({.key = "card:" + id, .part = std::move(group)});
  if (!ValuesOf(event.people).empty()) {
    items.push_back({.key = "people:" + id,
                     .part = kit::Note{Say("calendar_offer_people", NamesInSentence(event.people))}});
  }
  std::vector<kit::Action> actions;
  if (event.can_add) {
    const bool again = event.state_id == urnet::SidecarCalendarOfferOpened;
    actions.push_back({.label = Loc(again ? "calendar_offer_open_again" : "add"), .run = [this, id] {
                         holder_.Act([id](const Controller& controller) { controller.add(id); });
                       }});
  }
  if (event.can_decline) {
    actions.push_back({.label = Loc("no"), .run = [this, id] {
                         holder_.Act([id](const Controller& controller) { controller.decline(id); });
                       }});
  }
  if (event.can_undo) {
    actions.push_back({.label = Loc("calendar_offer_undo"), .run = [this, id] {
                         holder_.Act([id](const Controller& controller) { controller.undo(id); });
                       }});
  }
  if (!actions.empty()) items.push_back({.key = "acts:" + id, .part = kit::Actions{.actions = std::move(actions)}});
  AddSaid(items, "error:" + id, ErrorWords(event.error_id), kit::Tone::Caution);
}

// ---- previews ----

namespace {

urnet::SidecarCalendarOfferEvent SampleEvent(const char* id, const char* state, const char* title) {
  urnet::SidecarCalendarOfferEvent event;
  event.id = id;
  event.state_id = state;
  event.title = title;
  event.day = event.last_day = "2026-12-29";
  event.start_millis = 1767002400000;
  event.end_millis = 1767006000000;
  event.can_decline = event.state_id == urnet::SidecarCalendarOfferOpen;
  event.can_add = event.can_decline || event.state_id == urnet::SidecarCalendarOfferOpened;
  event.can_undo = event.state_id == urnet::SidecarCalendarOfferDeclined;
  return event;
}

class CalendarOfferPreview final : public Screen {
 public:
  explicit CalendarOfferPreview(const ScreenContext& context)
      : Screen(context, Loc("calendar_not_added")), offer_(context.host) {
    SetBody(offer_.root());
    auto train = SampleEvent("1", urnet::SidecarCalendarOfferOpen, "Train to the coast");
    train.place = "Main station";
    train.notes = "Coach 12\nSeats 41 and 42\nThe tickets are in the mail\nChange at the harbour";
    train.people = urnet::StringList{"Dana", "Sam"};
    auto hotel = SampleEvent("2", urnet::SidecarCalendarOfferOpened, "Hotel");
    hotel.all_day = true;
    hotel.last_day = "2026-12-31";
    auto lunch = SampleEvent("3", urnet::SidecarCalendarOfferDeclined, "Lunch");
    lunch.repeats = true;
    auto home = SampleEvent("4", urnet::SidecarCalendarOfferOpen, "Train home");
    home.error_id = urnet::SidecarCalendarOfferErrorNotOpened;
    CalendarOffer::Snapshot sample;
    sample.events = urnet::SidecarCalendarOfferEventList{train, hotel, lunch, home};
    offer_.ShowSample(std::move(sample));
  }

 private:
  CalendarOffer offer_;
};

}  // namespace

void AddCalendarOfferPreviews(Areas& areas) {
  AddBotPreview(areas, "calendar-offer", {},
                [](const ScreenContext& context) { return std::make_shared<CalendarOfferPreview>(context); });
}

}  // namespace urnw::sidecar::bot
