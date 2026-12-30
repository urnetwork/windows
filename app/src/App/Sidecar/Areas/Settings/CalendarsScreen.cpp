// Calendars (DESIGN-UI.md B18): those that the person's agents may use, adding one,
// taking one away, which one new events go to, and the events of the coming days. It is a
// page of Settings, and Mail tools leads to it.
//
// An event's words are other people's: an invitation puts anybody's text into a calendar.
// They are drawn as text and lead nowhere.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Settings/SecretField.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Areas/Settings/EventWords.h"
#include "Sidecar/Core/CalendarWords.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::settings {
namespace {

using Controller = urnet::SidecarCalendarsViewController;
using Snapshot = urnet::SidecarCalendarsSnapshot;
using Calendar = urnet::SidecarCalendarRow;
using Adding = urnet::SidecarCalendarAdd;
using Found = urnet::SidecarCalendarFound;
using Account = urnet::SidecarCalendarAccount;
using Event = urnet::SidecarCalendarEvent;
using kit::hstring;

hstring WordsOr(const char* key) { return key ? Loc(key) : hstring{}; }

// Under its day, in the list.
hstring TimeOf(const Event& event) {
  const int64_t day = NoonOf(event.day);
  if (!event.all_day) {
    return Between(TimeOn(event.start_millis, day),
                   event.end_millis <= event.start_millis ? std::wstring{} : TimeOn(event.end_millis, day));
  }
  const hstring all = Loc("settings_calendar_all_day");
  if (event.last_day == event.day) return all;
  return FactsLine({all, Between(InSentence(DayText(day)), InSentence(DayText(NoonOf(event.last_day))))});
}

// On its own page.
hstring WhenOf(const Event& event) {
  return EventWhen(event.all_day, event.day, event.last_day, event.start_millis, event.end_millis);
}

hstring TitleOf(const Event& event) {
  return event.title.empty() ? Loc("calendar_events_untitled") : NameText(event.title);
}

hstring LabelOf(const Calendar& calendar) {
  return NameText(calendar.label.empty() ? calendar.calendar : calendar.label);
}

// How the last act went, "" for nothing to say.
hstring Notice(const Snapshot& snapshot) {
  const std::wstring name = InSentence(snapshot.notice_name);
  if (snapshot.notice_id == urnet::SidecarCalendarNoticeNone) return {};
  if (snapshot.notice_id == urnet::SidecarCalendarNoticeSaved) return Say("calendar_notice_saved", name);
  if (snapshot.notice_id == urnet::SidecarCalendarNoticeRemoved) return Say("calendar_notice_removed", name);
  if (snapshot.notice_id == urnet::SidecarCalendarNoticeRefused) {
    return WordsOr(CalendarErrorKey(snapshot.notice_error_id, false));
  }
  return Say("calendar_notice_check", name);
}

// How the check reached the server, where that is not simply through the network as asked,
// "" for nothing to say. The network's rules come before the person's choice.
const char* OverKey(const Adding& add) {
  if (add.over_id == urnet::SidecarCalendarOverDevice) {
    return add.own_connection ? "calendar_add_over_is_device" : "calendar_add_over_rule_device";
  }
  if (!add.own_connection) return nullptr;
  if (add.over_id == urnet::SidecarCalendarOverNetwork) return "calendar_add_over_rule_network";
  if (add.over_id == urnet::SidecarCalendarOverPrivate) return "calendar_add_over_private";
  return nullptr;
}

class CalendarsScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit CalendarsScreen(const ScreenContext& context) : ControllerScreen(context, Loc("calendar_links_title")) {}

  void Connect() {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openCalendarsViewController(api); },
         [](const Controller& c) {
           const Zone zone = LocalZone();
           c.setTimeZone(zone.name, zone.offsetSeconds);
         });
  }

  // For a preview: the calendar or the event that is open.
  void OpenSample(const std::string& key) {
    open_ = key;
    ShowPage();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    if (shown_ && HasContent(*shown_)) SetAgainOfRoute();
    DrawList();
    ShowPage();
  }

 private:
  // One that Connected services led here for: its form, once.
  void SetAgainOfRoute() {
    if (std::exchange(cameFor_, true) || !Find(ValuesOf(shown_->calendars), route().argument)) return;
    open_ = route().argument;
    Act([key = open_](const Controller& c) { c.setAgain(key); });
  }

  bool Idle() const { return shown_->act_id == urnet::SidecarCalendarActNone; }

  template <class Row>
  static const Row* Find(const std::vector<Row>& rows, const std::string& key) {
    const auto found = std::find_if(rows.begin(), rows.end(), [&](const Row& row) { return row.key == key; });
    return key.empty() || found == rows.end() ? nullptr : &*found;
  }

  // ---- the calendars, and what is in them ----

  void AddNotice(std::vector<kit::Item>& items) {
    const hstring notice = shown_ ? Notice(*shown_) : hstring{};
    if (notice.empty()) return;
    items.push_back(MessageItem("notice", notice, kit::Action{.label = Loc("dismiss"), .run = [this] {
                                                                Act([](const Controller& c) { c.dismissNotice(); });
                                                              }}));
  }

  void DrawList() {
    std::vector<kit::Item> items;
    AddNotice(items);
    ReadWords words;
    words.empty = Localized("calendar_links_empty");
    words.failed = Localized("calendar_links_failed");
    words.notAllowed = Localized("calendar_links_refused");
    items.push_back(ReadItem(shown_ ? &*shown_ : nullptr, words));
    const std::string state = shown_ && shown_->read ? shown_->read->state : std::string();
    if (state != urnet::SidecarReadContent && state != urnet::SidecarReadEmpty) {
      page().SetFoot({});
      Show(std::move(items));
      return;
    }
    std::vector<kit::Row> rows;
    for (const Calendar& calendar : ValuesOf(shown_->calendars)) rows.push_back(RowOf(calendar));
    if (rows.empty()) {
      items.push_back({.key = "intro", .part = kit::Note{Loc("calendar_add_intro")}});
    } else {
      items.push_back({.key = "calendars", .part = kit::Group{std::move(rows)}});
      if (!shown_->can_add) items.push_back({.key = "full", .part = kit::Note{Loc("calendar_add_full")}});
      AddEvents(items);
    }
    Show(std::move(items));
    page().SetFoot({{.label = Loc("calendar_add"),
                     .run =
                         [this] {
                           open_.clear();
                           Act([](const Controller& c) { c.openAdd(); });
                         },
                     .enabled = shown_->can_add && Idle()}});
  }

  void OpenRow(const std::string& key) {
    Act([](const Controller& c) { c.closeAdd(); });
    open_ = key;
    ShowPage();
  }

  kit::Row RowOf(const Calendar& calendar) {
    const char* state = CalendarStateKey(calendar.state_id);
    const hstring label = LabelOf(calendar);
    const hstring own = NameText(calendar.calendar);
    kit::Row row{.key = calendar.key,
                 .title = label,
                 .supporting = state ? Loc(state)
                                     : FactsLine({own == label ? hstring{} : own, NameText(calendar.host),
                                                  calendar.writable ? hstring{} : Loc("calendar_links_read_only"),
                                                  calendar.is_default ? Loc("calendar_links_default") : hstring{},
                                                  calendar.own_connection ? Loc("calendar_row_own_connection")
                                                                          : hstring{}}),
                 .end = kit::End::Go(),
                 .press = [this, key = calendar.key] { OpenRow(key); }};
    if (shown_->act_key == calendar.key) row.end = kit::End::Busy(label);
    return row;
  }

  void AddEvents(std::vector<kit::Item>& items) {
    items.push_back({.key = "events-title", .part = kit::SectionTitle{.text = Loc("calendar_events_title")}});
    const int64_t days = shown_->day_count;
    ReadWords words;
    words.empty = std::wstring(Say("calendar_events_empty", days));
    words.failed = Localized("calendar_events_failed");
    words.unavailable = Localized("calendar_events_unavailable");
    items.push_back(PartReadItem("events-read", shown_->events_read, words));
    std::string day;
    std::vector<kit::Row> rows;
    const auto put = [&] {
      if (rows.empty()) return;
      items.push_back({.key = "day-title:" + day, .part = kit::SectionTitle{.text = DayText(NoonOf(day))}});
      items.push_back({.key = "day:" + day, .part = kit::Group{std::exchange(rows, {})}});
    };
    for (const Event& event : ValuesOf(shown_->events)) {
      if (event.day != day) {
        put();
        day = event.day;
      }
      rows.push_back({.key = event.key,
                      .title = TitleOf(event),
                      .supporting = FactsLine({TimeOf(event), NameText(event.calendar_label), NameText(event.place),
                                               event.declined ? Loc("calendar_events_declined") : hstring{}}),
                      .end = kit::End::Go(),
                      .press = [this, key = event.key] { OpenRow(key); }});
    }
    put();
    if (shown_->truncated) items.push_back({.key = "more-events", .part = kit::Note{Loc("calendar_events_truncated")}});
    if (shown_->can_show_later || shown_->showing_later) {
      items.push_back({.key = "later",
                       .part = kit::Actions{{{.label = Loc("calendar_events_later"),
                                              .run = [this] { Act([](const Controller& c) { c.showLater(); }); },
                                              .enabled = shown_->can_show_later,
                                              .busy = shown_->showing_later}}}});
    }
    // events are not written by hand here
    items.push_back({.key = "events-change", .part = kit::Note{Loc("calendar_events_change_note")}});
  }

  // ---- the page beside them ----

  // What is being added, or the calendar or the event that is open, or neither.
  void ShowPage() {
    const bool adds = shown_ && shown_->add;
    if (!adds) EndAdding();
    if (adds) {
      ShowAdding(*shown_->add);
    } else if (const Calendar* calendar = shown_ ? Find(ValuesOf(shown_->calendars), open_) : nullptr) {
      ShowCalendar(*calendar);
    } else if (const Event* event = shown_ ? Find(ValuesOf(shown_->events), open_) : nullptr) {
      ShowEvent(*event);
    } else {
      open_.clear();
      CloseInner();
    }
  }

  void Close() {
    open_.clear();
    ShowPage();
  }

  void ShowCalendar(const Calendar& calendar) {
    const std::string key = calendar.key;
    const bool idle = Idle();
    const auto runs = [&](const char* act) { return shown_->act_id == act && shown_->act_key == key; };
    OpenInner(key, LabelOf(calendar), [this] { Close(); });
    std::vector<kit::Item> items;
    AddNotice(items);
    if (const char* state = CalendarStateKey(calendar.state_id)) {
      kit::Attention wrong{.title = Loc(state)};
      if (calendar.state_id == urnet::SidecarCalendarRejected) {
        wrong.actions.push_back({.label = Loc("calendar_row_set_again"),
                                 .run = [this, key] { Act([key](const Controller& c) { c.setAgain(key); }); },
                                 .enabled = idle});
      } else if (calendar.state_id == urnet::SidecarCalendarNeedsConnection) {
        wrong.actions.push_back(ToConnections());
      }
      items.push_back({.key = "state", .part = std::move(wrong)});
    }
    kit::Facts facts;
    if (const hstring own = NameText(calendar.calendar); !own.empty()) {
      facts.facts.push_back({Loc("calendar_events_calendar"), own});
    }
    if (!calendar.host.empty()) facts.facts.push_back({Loc("calendar_add_server"), NameText(calendar.host)});
    if (!facts.facts.empty()) items.push_back({.key = "facts", .part = std::move(facts)});
    items.push_back({.key = "access",
                     .part = kit::Note{Loc(calendar.writable ? "calendar_links_writable" : "calendar_links_read_only")}});
    if (calendar.is_default) {
      items.push_back({.key = "is-default", .part = kit::Note{Loc("calendar_links_default")}});
    }
    std::vector<kit::Action> acts;
    if (calendar.writable && !calendar.is_default) {
      acts.push_back({.label = Loc("calendar_add_default"),
                      .run = [this, key] { Act([key](const Controller& c) { c.setDefault(key); }); },
                      .enabled = idle,
                      .busy = runs(urnet::SidecarCalendarActDefault)});
    }
    acts.push_back({.label = Loc("remove"),
                    .run = [this, key] { AskToRemove(key); },
                    .danger = true,
                    .enabled = idle,
                    .busy = runs(urnet::SidecarCalendarActRemove)});
    items.push_back({.key = "acts", .part = kit::Actions{std::move(acts)}});
    ShowInner(std::move(items));
    inner().SetFoot({});
  }

  void AskToRemove(const std::string& key) {
    const Calendar* calendar = shown_ ? Find(ValuesOf(shown_->calendars), key) : nullptr;
    if (!calendar) return;
    hstring text = Loc("calendar_remove_note");
    if (calendar->form_id == urnet::SidecarCalendarFormCaldav) {
      text = text + L"\n\n" + Say("calendar_remove_note_password", InSentence(calendar->host));
    }
    Ask({.title = Say("calendar_remove_title", InSentence(LabelOf(*calendar))),
         .text = text,
         .action = {.label = Loc("remove"),
                    .run = [this, key] { Act([key](const Controller& c) { c.remove(key); }); },
                    .danger = true}});
  }

  void ShowEvent(const Event& event) {
    OpenInner(event.key, TitleOf(event), [this] { Close(); });
    kit::Facts facts{{{Loc("calendar_events_when"), WhenOf(event)}}};
    const auto add = [&facts](const char* label, const hstring& value) {
      if (!value.empty()) facts.facts.push_back({Loc(label), value});
    };
    add("calendar_events_calendar", NameText(event.calendar_label));
    add("settings_calendar_location", NameText(event.place));
    add("calendar_events_organizer", NameText(event.organizer));
    if (0 < event.people_count) add("settings_calendar_attendees", hstring{CountText(event.people_count)});
    std::vector<kit::Item> items;
    items.push_back({.key = "facts", .part = std::move(facts)});
    const hstring marks = FactsLine({event.repeats ? Loc("calendar_events_repeats") : hstring{},
                                     event.declined ? Loc("calendar_events_declined") : hstring{}});
    if (!marks.empty()) items.push_back({.key = "marks", .part = kit::Note{marks}});
    if (!event.notes.empty()) {
      items.push_back({.key = "notes-title", .part = kit::SectionTitle{.text = Loc("settings_calendar_description")}});
      items.push_back({.key = "notes", .part = kit::Words{winrt::to_hstring(event.notes)}});
    }
    ShowInner(std::move(items));
    inner().SetFoot({});
  }

  kit::Action ToConnections() {
    return {.label = Loc("settings_connected_services"),
            .run = [this] { context().follow(Section::Account, {{"settings"}, {"connected_services"}}); }};
  }

  // ---- adding one ----

  void EndAdding() {
    if (!secret_) return;
    secret_->Clear();
    // its field may still be in its handler
    root().DispatcherQueue().TryEnqueue([ended = std::exchange(secret_, nullptr)] {});
    held_ = false;
  }

  void ShowAdding(const Adding& add) {
    if (!secret_) {
      secret_ = std::make_shared<SecretField>(
          SecretField::Settings{.changed = [this] { ShowPage(); }, .entered = [this] { Check(); }});
      ++fill_;
      form_ = add.form_id;
      name_.clear();
    }
    if (std::exchange(form_, add.form_id) != add.form_id) {
      ++fill_;
      secret_->Clear();
    }
    // the controller let go of it: the page was hidden, or it was given up
    if (std::exchange(held_, add.has_secret) && !add.has_secret) secret_->Clear();
    OpenInner("add", Loc(add.is_set_again ? "calendar_row_set_again" : "calendar_add"),
              [this] { Act([](const Controller& c) { c.back(); }); });
    std::vector<kit::Item> items;
    std::vector<kit::Action> foot;
    if (add.step_id == urnet::SidecarCalendarStepForm) {
      AddForms(items, add);
    } else if (add.step_id == urnet::SidecarCalendarStepDetails) {
      AddDetails(items, add);
      foot.push_back({.label = Loc("continue_txt"),
                      .run = [this] { Check(); },
                      .enabled = CanCheck(add) || add.checking,
                      .busy = add.checking});
    } else if (add.step_id == urnet::SidecarCalendarStepKey) {
      items.push_back({.key = "key",
                       .part = kit::Attention{.title = Loc("calendar_add_key_title"),
                                              .text = Say("calendar_add_key_note", InSentence(add.host)),
                                              .command = winrt::to_hstring(add.key_hex)}});
      foot.push_back({.label = Loc("calendar_add_key_confirm"),
                      .run = [this, key = add.key_hex] { Act([key](const Controller& c) { c.confirmKey(key); }); },
                      .busy = add.checking,
                      .plain = true});
    } else if (add.step_id == urnet::SidecarCalendarStepReview) {
      AddReview(items, add);
      const bool saves = shown_->act_id == urnet::SidecarCalendarActSave;
      foot.push_back({.label = Loc(add.is_set_again ? "save" : "add"),
                      .run = [this] { Act([](const Controller& c) { c.save(); }); },
                      .enabled = add.can_save || saves,
                      .busy = saves});
    }
    ShowInner(std::move(items));
    inner().SetFoot(std::move(foot));
  }

  void AddForms(std::vector<kit::Item>& items, const Adding& add) {
    items.push_back({.key = "forms-title", .part = kit::SectionTitle{.text = Loc("calendar_add_form_title")}});
    std::vector<kit::Row> rows;
    for (const std::string& form : ValuesOf(add.form_ids)) {
      const char* title = CalendarFormKey(form);
      // a kind that this app doesn't know yet has no page here
      if (!title) continue;
      const bool byPassword = form == urnet::SidecarCalendarFormCaldav;
      rows.push_back({.key = "form-" + form,
                      .title = Loc(title),
                      .supporting = byPassword ? Loc("calendar_add_form_caldav_note") : hstring{},
                      .end = kit::End::Go(),
                      .press = [this, form] { Act([form](const Controller& c) { c.chooseForm(form); }); }});
    }
    items.push_back({.key = "forms", .part = kit::Group{std::move(rows)}});
  }

  static bool ByAccount(const Adding& add) {
    return add.form_id == urnet::SidecarCalendarFormGoogle || add.form_id == urnet::SidecarCalendarFormMicrosoft;
  }

  // The controller gets the secret only with the press, so whether there is one is asked
  // here.
  bool CanCheck(const Adding& add) const {
    if (add.checking || !Idle()) return false;
    if (add.can_check || ByAccount(add)) return add.can_check;
    return !secret_->empty() &&
           (add.form_id == urnet::SidecarCalendarFormIcs || (!add.address.empty() && !add.username.empty()));
  }

  void Check() {
    if (!shown_ || !shown_->add || !secret_ || !CanCheck(*shown_->add)) return;
    if (ByAccount(*shown_->add) || secret_->empty()) {
      Act([](const Controller& c) { c.check(); });
      return;
    }
    // it stays in the field, for one that has to be corrected
    Act([secret = secret_->Read()](const Controller& c) {
      c.setSecret(secret->data(), secret->size());
      c.check();
    });
  }

  void AddDetails(std::vector<kit::Item>& items, const Adding& add) {
    const bool enabled = !add.checking;
    const bool byAddress = add.form_id == urnet::SidecarCalendarFormIcs;
    const hstring error = WordsOr(CalendarErrorKey(add.error_id, byAddress));
    if (ByAccount(add)) {
      AddAccounts(items, add);
      AddSaid(items, "error", error, kit::Tone::Danger);
    } else if (byAddress) {
      items.push_back(secret_->Of("calendar-secret", Loc("calendar_add_address"),
                                  error.empty() ? Loc("calendar_add_address_note") : error,
                                  error.empty() ? kit::Tone::Neutral : kit::Tone::Danger, enabled));
    } else {
      const bool wrongServer = add.error_id == urnet::SidecarCalendarErrorAddress;
      const bool rejected = add.error_id == urnet::SidecarCalendarErrorRejected;
      items.push_back({.key = "address",
                       .part = kit::Field{.label = Loc("calendar_add_server"),
                                          .text = winrt::to_hstring(add.address),
                                          .fill = fill_,
                                          .enabled = enabled,
                                          .line = wrongServer ? error : Loc("calendar_add_server_note"),
                                          .tone = wrongServer ? kit::Tone::Danger : kit::Tone::Neutral,
                                          .edited =
                                              [this](std::string text) {
                                                Act([text](const Controller& c) { c.setAddress(text); });
                                              },
                                          .entered = [this] { Check(); }}});
      items.push_back({.key = "username",
                       .part = kit::Field{.label = Loc("hotspot_proxy_username"),
                                          .text = winrt::to_hstring(add.username),
                                          .fill = fill_,
                                          .enabled = enabled,
                                          .edited =
                                              [this](std::string text) {
                                                Act([text](const Controller& c) { c.setUsername(text); });
                                              },
                                          .entered = [this] { Check(); }}});
      items.push_back(secret_->Of("calendar-secret", Loc("calendar_add_password"),
                                  rejected ? error : Loc("calendar_add_password_note"),
                                  rejected ? kit::Tone::Danger : kit::Tone::Neutral, enabled));
      if (!rejected && !wrongServer) AddSaid(items, "error", error, kit::Tone::Danger);
    }
    if (add.can_choose_connection) AddConnectionChoice(items, add, enabled);
    if (add.checking) AddSaid(items, "checking", Loc("calendar_add_checking"), kit::Tone::Neutral);
  }

  // Through the network, or over this device's own connection. Only the person chooses.
  void AddConnectionChoice(std::vector<kit::Item>& items, const Adding& add, bool enabled) {
    items.push_back({.key = "over-title", .part = kit::SectionTitle{.text = Loc("calendar_add_over_title")}});
    const auto choice = [&](const char* key, const char* title, const char* note, bool own) {
      return kit::Row{.key = key,
                      .title = Loc(title),
                      .whole = true,
                      .supporting = Loc(note),
                      .end = kit::End::Choice(add.own_connection == own),
                      .enabled = enabled,
                      .press = [this, own] { Act([own](const Controller& c) { c.setOwnConnection(own); }); }};
    };
    items.push_back({.key = "over",
                     .part = kit::Group{{choice("over-network", "calendar_add_over_network",
                                                "calendar_add_over_network_note", false),
                                         choice("over-device", "calendar_add_over_device",
                                                "calendar_add_over_device_note", true)}}});
  }

  void AddAccounts(std::vector<kit::Item>& items, const Adding& add) {
    items.push_back({.key = "accounts-title", .part = kit::SectionTitle{.text = Loc("calendar_add_account_title")}});
    const std::vector<Account>& accounts = ValuesOf(add.accounts);
    if (accounts.empty()) {
      const std::string state = add.accounts_read ? add.accounts_read->state : std::string();
      if (state == urnet::SidecarReadContent || state == urnet::SidecarReadEmpty) {
        items.push_back(MessageItem("accounts-none", Loc("calendar_add_account_none"), ToConnections()));
      } else {
        ReadWords words;
        words.failed = Localized("load_failed");
        items.push_back(PartReadItem("accounts-read", add.accounts_read, words));
      }
      return;
    }
    std::vector<kit::Row> rows;
    for (const Account& account : accounts) {
      rows.push_back({.key = "account-" + account.key,
                      .title = NameText(account.label),
                      .supporting = NameText(account.account_name),
                      .end = kit::End::Choice(account.key == add.account_key),
                      .enabled = !add.checking,
                      .press = [this, key = account.key] { Act([key](const Controller& c) { c.chooseAccount(key); }); }});
    }
    items.push_back({.key = "accounts", .part = kit::Group{std::move(rows)}});
  }

  void AddReview(std::vector<kit::Item>& items, const Adding& add) {
    const bool enabled = Idle();
    items.push_back({.key = "found-title", .part = kit::SectionTitle{.text = Loc("calendar_add_found_title")}});
    std::vector<kit::Row> rows;
    for (const Found& found : ValuesOf(add.found)) {
      rows.push_back({.key = "found-" + found.key,
                      .title = NameText(found.name),
                      .supporting = Loc(found.writable ? "calendar_links_writable" : "calendar_links_read_only"),
                      .end = kit::End::Choice(found.key == add.found_key),
                      .enabled = enabled,
                      .press = [this, key = found.key] { Act([key](const Controller& c) { c.chooseFound(key); }); }});
    }
    items.push_back({.key = "found", .part = kit::Group{std::move(rows)}});
    const Found* chosen = Find(ValuesOf(add.found), add.found_key);
    if (chosen && chosen->is_shared) {
      items.push_back({.key = "shared", .part = kit::Note{Loc("approval_note_check_calendar_shared")}});
    }
    if (!add.is_set_again) AddName(items, add, enabled);
    if (add.can_be_default) {
      items.push_back({.key = "default",
                       .part = kit::Group{{{.key = "default",
                                            .title = Loc("calendar_add_default"),
                                            .end = kit::End::Switch(add.is_default,
                                                                    [this](bool on) {
                                                                      Act([on](const Controller& c) { c.setAddDefault(on); });
                                                                    }),
                                            .enabled = enabled}}}});
    }
    if (const char* reach = CalendarReachKey(add.reach_id)) {
      items.push_back({.key = "reach", .part = kit::Note{Loc(reach)}});
    }
    if (const char* over = OverKey(add)) items.push_back({.key = "over-how", .part = kit::Note{Loc(over)}});
    std::wstring hosts;
    for (const std::string& host : ValuesOf(add.hosts)) {
      if (!hosts.empty()) hosts += L", ";
      hosts += InSentence(host);
    }
    if (!hosts.empty()) items.push_back({.key = "hosts", .part = kit::Note{Say("calendar_add_hosts", hosts)}});
    AddSaid(items, "error", WordsOr(CalendarErrorKey(add.error_id, add.form_id == urnet::SidecarCalendarFormIcs)),
            kit::Tone::Danger);
  }

  void AddName(std::vector<kit::Item>& items, const Adding& add, bool enabled) {
    const char* wrong = CalendarLabelErrorKey(add.label_error_id);
    // what the sdk makes of what was typed
    const bool becomes = !name_.empty() && name_ != add.label;
    const hstring line = wrong     ? Loc(wrong)
                         : becomes ? Say("calendar_add_name_becomes", InSentence(add.label))
                                   : Loc("calendar_add_name_note");
    items.push_back({.key = "name",
                     .part = kit::Field{.label = Loc("name_label"),
                                        .text = winrt::to_hstring(name_),
                                        .fill = fill_,
                                        .placeholder = winrt::to_hstring(add.label),
                                        .enabled = enabled,
                                        .line = line,
                                        .tone = wrong ? kit::Tone::Danger : kit::Tone::Neutral,
                                        .edited =
                                            [this](std::string text) {
                                              name_ = text;
                                              Act([text](const Controller& c) { c.setName(text); });
                                            },
                                        .entered = [this] { Act([](const Controller& c) { c.save(); }); }}});
  }

  std::optional<Snapshot> shown_;
  // the calendar or the event that is open
  std::string open_;
  // what the route names was looked for
  bool cameFor_ = false;
  // only while one is added
  std::shared_ptr<SecretField> secret_;
  // the controller has the secret
  bool held_ = false;
  std::string form_;
  // as it was typed
  std::string name_;
  int64_t fill_ = 0;
};

// ---- its previews ----

Calendar SampleCalendar(const char* key, const char* label, const char* form, bool writable) {
  Calendar calendar;
  calendar.key = key;
  calendar.label = label;
  calendar.calendar = "Sam's calendar";
  calendar.host = "caldav.example.com";
  calendar.form_id = form;
  calendar.writable = writable;
  return calendar;
}

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.can_add = true;
  Calendar home = SampleCalendar("1", "home", urnet::SidecarCalendarFormCaldav, true);
  home.is_default = true;
  Calendar work = SampleCalendar("2", "work", urnet::SidecarCalendarFormCaldav, true);
  work.state_id = urnet::SidecarCalendarRejected;
  home.own_connection = true;
  Calendar team = SampleCalendar("3", "team", urnet::SidecarCalendarFormGoogle, true);
  team.state_id = urnet::SidecarCalendarNeedsConnection;
  Calendar holidays = SampleCalendar("4", "holidays", urnet::SidecarCalendarFormIcs, false);
  snapshot.calendars = urnet::SidecarCalendarRowList{home, work, team, holidays};
  snapshot.events_read = SampleRead("content");
  snapshot.day_count = 30;
  snapshot.can_show_later = true;
  Event train;
  train.key = "e1";
  train.calendar_label = "home";
  train.title = "Train to Hamburg";
  train.day = train.last_day = "2026-01-05";
  train.start_millis = 1'767'600'000'000;
  train.end_millis = train.start_millis + 5'400'000;
  train.place = "Platform 4";
  train.organizer = "Dana Lee";
  train.people_count = 3;
  train.notes = "Seats 41 and 42.";
  Event market = train;
  market.key = "e2";
  market.title = "";
  market.declined = market.repeats = true;
  Event holiday;
  holiday.key = "e3";
  holiday.calendar_label = "holidays";
  holiday.title = "Holiday";
  holiday.day = "2026-01-06";
  holiday.last_day = "2026-01-08";
  holiday.all_day = true;
  snapshot.events = urnet::SidecarCalendarEventList{train, market, holiday};
  return snapshot;
}

Snapshot SampleAdding(const char* step, const char* form) {
  Snapshot snapshot = Sample();
  Adding add;
  add.step_id = step;
  add.form_id = form;
  add.form_ids = urnet::StringList{urnet::SidecarCalendarFormGoogle, urnet::SidecarCalendarFormMicrosoft,
                                   urnet::SidecarCalendarFormCaldav, urnet::SidecarCalendarFormIcs};
  add.host = "caldav.example.com";
  if (add.form_id == urnet::SidecarCalendarFormCaldav) {
    add.address = add.host;
    add.username = "sam@example.com";
  }
  snapshot.add = std::move(add);
  return snapshot;
}

}  // namespace

void AddCalendars(Areas& areas) {
  areas.AddScreen("calendars", [](const ScreenContext& context) -> std::shared_ptr<Screen> {
    auto screen = std::make_shared<CalendarsScreen>(context);
    screen->Connect();
    return screen;
  });
  const auto show = [&areas](const char* name, const Snapshot& sample, const std::string& open = {}) {
    areas.AddPreview(name, {.section = Section::Account, .detail = [sample, open](const ScreenContext& context) {
                              auto screen = std::make_shared<CalendarsScreen>(context);
                              screen->ShowSample(sample);
                              if (!open.empty()) screen->OpenSample(open);
                              return screen;
                            }});
  };
  show("calendars", Sample());
  show("calendar", Sample(), "1");
  show("calendar-rejected", Sample(), "2");
  show("calendar-connection", Sample(), "3");
  show("calendar-event", Sample(), "e1");
  Snapshot none;
  none.read = SampleRead("empty");
  none.can_add = true;
  show("calendars-none", none);
  Snapshot refused;
  refused.read = SampleRead("not_allowed");
  show("calendars-refused", refused);
  Snapshot full = Sample();
  full.can_add = false;
  full.events.reset();
  full.events_read = SampleRead("empty");
  full.notice_id = urnet::SidecarCalendarNoticeCheck;
  full.notice_name = "work";
  show("calendars-full", full);
  show("calendar-add", SampleAdding(urnet::SidecarCalendarStepForm, ""));
  Snapshot details = SampleAdding(urnet::SidecarCalendarStepDetails, urnet::SidecarCalendarFormCaldav);
  show("calendar-add-server", details);
  Snapshot over = details;
  over.add->can_choose_connection = true;
  show("calendar-add-connection", over);
  details.add->error_id = urnet::SidecarCalendarErrorRejected;
  show("calendar-add-rejected", details);
  details.add->error_id = "";
  details.add->checking = true;
  show("calendar-add-checking", details);
  show("calendar-add-address", SampleAdding(urnet::SidecarCalendarStepDetails, urnet::SidecarCalendarFormIcs));
  Snapshot account = SampleAdding(urnet::SidecarCalendarStepDetails, urnet::SidecarCalendarFormGoogle);
  account.add->accounts_read = SampleRead("empty");
  show("calendar-add-no-account", account);
  Snapshot key = SampleAdding(urnet::SidecarCalendarStepKey, urnet::SidecarCalendarFormCaldav);
  key.add->key_hex = "4f9d0c5be1a7723806dd41c2b95e8f30a16c7d24e8b3f05917ac62de80b4f173";
  show("calendar-add-key", key);
  Snapshot review = SampleAdding(urnet::SidecarCalendarStepReview, urnet::SidecarCalendarFormCaldav);
  Found own;
  own.key = "f1";
  own.name = "Sam's calendar";
  own.writable = true;
  Found shared = own;
  shared.key = "f2";
  shared.name = "Family";
  shared.is_shared = true;
  review.add->found = urnet::SidecarCalendarFoundList{own, shared};
  review.add->found_key = "f2";
  review.add->hosts = urnet::StringList{"caldav.example.com", "p42.example.com"};
  review.add->reach_id = urnet::SidecarCalendarReachIcloud;
  review.add->label = "family";
  review.add->can_be_default = review.add->can_save = true;
  show("calendar-add-review", review);
  Snapshot direct = review;
  direct.add->own_connection = true;
  direct.add->over_id = urnet::SidecarCalendarOverDevice;
  show("calendar-add-review-device", direct);
  review.add->label_error_id = urnet::SidecarCalendarLabelTaken;
  review.add->can_save = false;
  show("calendar-add-name-taken", review);
}

}  // namespace urnw::sidecar::settings
