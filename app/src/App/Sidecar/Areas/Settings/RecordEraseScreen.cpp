// "Erase from the record" (owner decision 1614). The sdk finds, counts, erases and checks
// (sidecar_record_erase_view_controller.go): the review of what goes and what stays IS the
// question, so there is no second one, and Erase is called by the person's press on its button
// and by nothing else.
//
// A session's name is a person's or a model's text: plain, one line and no link, and it is in
// no log and in no window's title.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Settings/RecordErase.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Core/RecordEraseWords.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::settings {
namespace {

using Controller = urnet::SidecarRecordEraseViewController;
using Snapshot = urnet::SidecarRecordEraseSnapshot;
using Plan = urnet::SidecarRecordErasePlan;
using Found = urnet::SidecarRecordEraseRow;
using kit::hstring;
using Items = std::vector<kit::Item>;

constexpr const char* kSession = "session";
constexpr const char* kMessage = "message";
constexpr const char* kEntry = "entry";

hstring OneLine(const std::string& label) {
  std::wstring line{NameText(label)};
  std::replace_if(line.begin(), line.end(), [](wchar_t at) { return at == L'\n' || at == L'\r'; }, L' ');
  return hstring{line};
}

hstring ErrorWords(const std::string& id) {
  if (id.empty()) return {};
  const hstring storage = StorageWords(id, {});
  return storage.empty() ? Loc(EraseErrorKey(id)) : storage;
}

hstring TitleOf(const std::string& subject) {
  if (subject == urnet::SidecarRecordEraseSession) return Loc("record_erase_session_title");
  if (subject == urnet::SidecarRecordEraseMessage) return Loc("record_erase_message_title");
  return Loc("record_erase_entry_title");
}

kit::Item SaidItem(const char* at, const hstring& words) { return {.key = at, .part = kit::Words{words}}; }

// It is on its way, and nothing can stop it.
kit::Item WorkingItem(const char* at, const hstring& words) {
  kit::Row row{.key = at, .title = words, .whole = true, .end = kit::End::Busy(words), .says = words};
  return {.key = at, .part = kit::Group{{std::move(row)}}};
}

// What goes or what stays, a line each, all of it on the page. `dim`: of the choice before.
void AddLines(Items& items, const std::string& key, const hstring& title,
              const std::optional<urnet::SidecarRecordEraseLineList>& lines, EraseLineWords (*wordsOf)(std::string_view),
              std::vector<hstring> more, bool dim) {
  kit::Group group;
  const auto add = [&](const std::string& of, const hstring& words) {
    if (!words.empty()) group.rows.push_back({.key = key + "-" + of, .title = words, .whole = true, .enabled = !dim});
  };
  for (const auto& line : ValuesOf(lines)) {
    const EraseLineWords words = wordsOf(line.id);
    // one that this app has no words for is left out
    if (words.key) add(line.id, words.counts ? SayCount(words.key, line.count, bot::CountIn(line.count)) : Loc(words.key));
  }
  for (const hstring& words : more) add("more-" + std::to_string(group.rows.size()), words);
  if (group.rows.empty()) return;
  items.push_back({.key = key + "-title", .part = kit::SectionTitle{title}});
  items.push_back({.key = key, .part = std::move(group)});
}

class RecordEraseScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit RecordEraseScreen(const ScreenContext& context) : ControllerScreen(context, Loc("record_erase_title")) {}

  void OpenController() {
    const std::vector<std::string> ids = bot::IdsOf(route().argument);
    const auto id = [&ids](size_t at) { return at < ids.size() ? ids[at] : std::string(); };
    opened_ = !ids.empty();
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openRecordEraseViewController(api); },
         [kind = id(0), of = id(1), entries = id(2)](const Controller& c) {
           if (kind == kSession) c.openSession(of);
           if (kind == kMessage) c.openMessage(of, entries);
           if (kind == kEntry) c.openTeamEntry(of, entries);
         });
  }

 protected:
  // the review takes the place of what was found: what goes is all there is to look at
  bool InnerBeside() const override { return false; }

  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    const std::string step = shown_ ? shown_->step : std::string();
    if (step != urnet::SidecarRecordEraseStepReview) said_.reset();
    Show(FindItems());
    if (!shown_ || step.empty() || step == urnet::SidecarRecordEraseStepFind) {
      CloseInner();
      return;
    }
    const bool asks = step == urnet::SidecarRecordEraseStepPlanning || step == urnet::SidecarRecordEraseStepReview;
    OpenInner("erase", asks && shown_->plan ? TitleOf(shown_->plan->subject) : Loc("record_erase_title"), [this] { Leave(); });
    ShowInner(StepItems());
  }

 private:
  // Back to finding. A page that was opened from a session, a message or a flagged entry is
  // left, and so is one whose erasure is under way: that goes on.
  void Leave() {
    const bool runs = shown_ && (shown_->step == urnet::SidecarRecordEraseStepErasing ||
                                 shown_->step == urnet::SidecarRecordEraseStepChecking);
    if (opened_ || runs) {
      context().back();
      return;
    }
    Act([](const Controller& c) { c.back(); });
  }

  // ---- finding ----

  Items FindItems() {
    Items items;
    items.push_back({.key = "line", .part = kit::Note{Loc("record_erase_line")}});
    if (shown_) {
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("record_erase_search"),
                                           .query = winrt::to_hstring(shown_->query),
                                           .changed = [this](std::string query) {
                                             Act([query = std::move(query)](const Controller& c) { c.setQuery(query); });
                                           }}});
    }
    items.push_back(ReadItem(shown_ ? &*shown_ : nullptr, {}));
    if (!shown_ || !HasContent(*shown_)) return items;
    AddSearchLine(items);
    kit::Group rows;
    for (const Found& row : ValuesOf(shown_->rows)) rows.rows.push_back(RowOf(row));
    if (!rows.rows.empty()) {
      items.push_back({.key = "found", .part = std::move(rows)});
    } else if (shown_->query.empty()) {
      items.push_back(MessageItem("none", Loc("record_erase_empty")));
    } else if (shown_->search != urnet::SidecarSessionSearchRunning) {
      items.push_back(MessageItem("none", Loc("record_erase_no_match")));
    }
    if (0 < shown_->more_count) {
      items.push_back({.key = "more",
                       .part = kit::Note{SayCount("record_erase_more", shown_->more_count, bot::CountIn(shown_->more_count))}});
    }
    return items;
  }

  // How the search through what was said stands. The names are found without it.
  void AddSearchLine(Items& items) {
    const std::string& search = shown_->search;
    if (search == urnet::SidecarSessionSearchRunning) {
      items.push_back({.key = "searching", .part = kit::Read{.skeletonRowCount = 1}});
    } else if (search == urnet::SidecarSessionSearchPartial) {
      items.push_back({.key = "search-partial", .part = kit::Note{Loc("record_erase_search_partial")}});
    } else if (search == urnet::SidecarSessionSearchFailed || search == urnet::SidecarSessionSearchUnavailable) {
      items.push_back(MessageItem(
          "search-failed", Loc("record_erase_search_failed"),
          kit::Action{.label = Loc("retry"), .run = [this] { Act([](const Controller& c) { c.searchAgain(); }); }}));
    }
  }

  kit::Row RowOf(const Found& found) {
    kit::Row row{.key = found.key, .end = kit::End::Go()};
    row.press = [this, key = found.key] { Act([key](const Controller& c) { c.choose(key); }); };
    if (found.kind == urnet::SidecarRecordEraseEntry) {
      row.title = Say("record_erase_entry", InSentence(found.key));
      row.whole = true;
      return row;
    }
    row.title = found.label.empty() ? Loc("record_erase_session_unnamed") : OneLine(found.label);
    row.supporting = FactsLine({found.device_name.empty() ? hstring{} : NameText(found.device_name),
                                found.last_millis == 0 ? hstring{} : DateTimeText(found.last_millis),
                                found.byte_count == 0 ? hstring{} : SizeText(found.byte_count),
                                found.helper ? Loc("record_erase_helper") : hstring{},
                                found.in_use ? Loc("record_erase_in_use") : hstring{}});
    return row;
  }

  // ---- what goes, and what came of it ----

  Items StepItems() {
    const Snapshot& now = *shown_;
    const std::string& step = now.step;
    Items items;
    if (step == urnet::SidecarRecordEraseStepPlanning) {
      items.push_back(WorkingItem("counting", Loc("record_erase_counting")));
      if (now.plan) AddPlan(items, *now.plan, false);
    } else if (step == urnet::SidecarRecordEraseStepReview) {
      if (now.plan) AddPlan(items, *now.plan, true);
    } else if (step == urnet::SidecarRecordEraseStepErasing) {
      items.push_back(WorkingItem("erasing", Loc("record_erase_working")));
    } else if (step == urnet::SidecarRecordEraseStepChecking) {
      items.push_back(WorkingItem("checking", Loc("record_erase_checking")));
    } else if (step == urnet::SidecarRecordEraseStepDone) {
      AddErased(items);
      if (now.plan && now.plan->can_take_team) AddTeam(items);
    } else if (step == urnet::SidecarRecordEraseStepGoesOn) {
      AddGoesOn(items);
    } else if (step == urnet::SidecarRecordEraseStepRefused) {
      AddFailure(items, now.can_retry ? "retry" : nullptr);
    } else if (step == urnet::SidecarRecordEraseStepPartial) {
      items.push_back(SaidItem("partial", Loc("record_erase_partial")));
      if (now.erased_count != 0) AddErased(items);
      if (now.pending_count != 0) AddGoesOn(items);
      if (now.left_count != 0) {
        items.push_back(SaidItem("left", SayCount("record_erase_left", now.left_count, bot::CountIn(now.left_count))));
      }
      AddFailure(items, "retry");
    } else if (step == urnet::SidecarRecordEraseStepFailed) {
      items.push_back(SaidItem("failed", Loc("record_erase_failed")));
      AddFailure(items, "retry");
    } else {
      // also a step of a later sdk: what became of it isn't known here
      items.push_back(SaidItem("unsure", Loc("record_erase_unsure")));
      AddFailure(items, "waiting_look_again");
    }
    return items;
  }

  void AddErased(Items& items) const {
    const auto count = shown_->erased_count;
    items.push_back(SaidItem("erased", SayCount("record_erase_done", count, bot::CountIn(count))));
  }
  void AddGoesOn(Items& items) const {
    const auto count = shown_->pending_count;
    items.push_back(SaidItem("goes-on", SayCount("record_erase_goes_on", count, bot::CountIn(count))));
  }

  // Why, and what counts again or looks again: it erases nothing.
  void AddFailure(Items& items, const char* retry) {
    if (const hstring why = ErrorWords(shown_->error_id); !why.empty()) items.push_back(SaidItem("why", why));
    if (!retry) return;
    items.push_back({.key = "retry",
                     .part = kit::Actions{{{.label = Loc(retry),
                                            .run = [this] { Act([](const Controller& c) { c.retry(); }); }}}}});
  }

  // `stands`: it is the count of what is chosen now. While it is counted again the last one is
  // dimmed, its switches in use, and there is no button.
  void AddPlan(Items& items, const Plan& plan, bool stands) {
    const hstring about = FactsLine({plan.label.empty() ? hstring{} : OneLine(plan.label),
                                     plan.device_name.empty() ? hstring{} : NameText(plan.device_name),
                                     plan.last_millis == 0 ? hstring{} : DateTimeText(plan.last_millis)});
    if (!about.empty()) items.push_back({.key = "about", .part = kit::Note{about}});
    if (plan.team) items.push_back(SaidItem("team", Loc("record_erase_team_line")));
    if (plan.subject == urnet::SidecarRecordEraseMessage) {
      items.push_back(SaidItem("whole", Loc("record_erase_message_whole")));
    }
    if (plan.can_choose_scope) AddScope(items, plan);
    if (plan.helper_count != 0) {
      kit::Row helpers{.key = "helpers",
                       .title = SayCount("record_erase_helpers", plan.helper_count, bot::CountIn(plan.helper_count)),
                       .whole = true};
      helpers.end = kit::End::Switch(plan.with_helpers,
                                     [this](bool on) { Act([on](const Controller& c) { c.setHelpers(on); }); });
      items.push_back({.key = "helpers", .part = kit::Group{{std::move(helpers)}}});
    }
    std::vector<hstring> more;
    if (const auto others = plan.others_count) more.push_back(SayCount("record_erase_others", others, bot::CountIn(others)));
    if (const auto before = plan.before_count) more.push_back(SayCount("record_erase_before", before, bot::CountIn(before)));
    AddLines(items, "goes", Loc("record_erase_goes"), plan.goes, EraseGoesWords, std::move(more), !stands);
    AddLines(items, "stays", Loc("record_erase_stays"), plan.stays, EraseStaysWords, {}, !stands);
    if (!stands) return;
    if (plan.can_take_session) {
      items.push_back({.key = "take-session",
                       .part = kit::Actions{{{.label = Loc("record_erase_take_session"),
                                              .run = [this] { Act([](const Controller& c) { c.takeSession(); }); },
                                              .plain = true}}}});
    }
    if (plan.can_take_team) AddTeam(items);
    AddYes(items, plan.revision);
  }

  void AddScope(Items& items, const Plan& plan) {
    kit::Choice choice{.name = Loc("record_erase_scope"), .chosenKey = plan.scope_id};
    choice.options = {{.key = urnet::SidecarRecordEraseScopeAll, .label = Loc("record_erase_scope_all")},
                      {.key = urnet::SidecarRecordEraseScopeContext, .label = Loc("record_erase_scope_context")},
                      {.key = urnet::SidecarRecordEraseScopeFiles, .label = Loc("record_erase_scope_blobs")}};
    choice.chosen = [this](const std::string& scope) { Act([scope](const Controller& c) { c.chooseScope(scope); }); };
    items.push_back({.key = "scope-title", .part = kit::SectionTitle{Loc("record_erase_scope")}});
    items.push_back({.key = "scope", .part = std::move(choice)});
  }

  void AddTeam(Items& items) {
    items.push_back({.key = "take-team",
                     .part = kit::Actions{{{.label = Loc("record_erase_take_team"),
                                            .run = [this] { Act([](const Controller& c) { c.takeTeam(); }); },
                                            .plain = true}}}});
  }

  // Last, under all that goes and all that stays. It takes one press for what is drawn, and
  // Enter never presses it by itself: it isn't the page's own button.
  void AddYes(Items& items, int64_t revision) {
    if (!shown_->can_erase) return;
    items.push_back(SaidItem("undone", Loc("record_erase_undone")));
    items.push_back({.key = "erase",
                     .part = kit::Actions{{{.label = Loc("record_erase_yes"),
                                            .run = [this, revision] { Erase(revision); },
                                            .danger = true,
                                            .busy = said_ == revision,
                                            .plain = true}}}});
  }

  void Erase(int64_t revision) {
    if (!shown_ || !shown_->plan || shown_->plan->revision != revision || said_ == revision) return;
    said_ = revision;
    ShowInner(StepItems());
    Act([revision](const Controller& c) { c.erase(revision); });
  }

  std::optional<Snapshot> shown_;
  // it was opened on one thing, and Back leaves the page
  bool opened_ = false;
  // the count that the person said yes to, until the sdk answers
  std::optional<int64_t> said_;
};

// ---- to look at with no account ------------------------------------------------

constexpr int64_t kSampleTime = 1'766'000'000'000;

Snapshot SampleFind() {
  Snapshot now;
  now.step = urnet::SidecarRecordEraseStepFind;
  now.read = SampleRead("content");
  now.search = urnet::SidecarSessionSearchNone;
  const auto row = [](const char* key, const char* label, int64_t size) {
    Found found;
    found.key = key;
    found.kind = urnet::SidecarRecordEraseSession;
    found.label = label;
    found.device_name = "studio";
    found.last_millis = kSampleTime;
    found.byte_count = size;
    return found;
  };
  Found open = row("1", "fix-login", 4'200'000);
  open.in_use = true;
  Found helper = row("2", "", 310'000);
  helper.helper = true;
  now.rows = urnet::SidecarRecordEraseRowList{
      std::move(open), std::move(helper),
      row("3", "A session with quite a long name that somebody typed in one go\nand on a second line", 88'000'000)};
  return now;
}

Snapshot SamplePlan(const char* subject) {
  Snapshot now = SampleFind();
  now.step = urnet::SidecarRecordEraseStepReview;
  now.can_erase = true;
  Plan plan;
  plan.revision = 1;
  plan.subject = subject;
  plan.label = "fix-login";
  plan.device_name = "studio";
  plan.last_millis = kSampleTime;
  plan.scope_id = urnet::SidecarRecordEraseScopeAll;
  plan.entry_count = 57;
  const auto line = [](const char* id, int count) {
    urnet::SidecarRecordEraseLine made;
    made.id = id;
    made.count = count;
    return made;
  };
  plan.goes = urnet::SidecarRecordEraseLineList{line("messages", 24), line("files", 3), line("tools", 28), line("models", 1),
                                                line("other", 1)};
  plan.stays = urnet::SidecarRecordEraseLineList{line("runs", 1),   line("shared", 2), line("open", 0),   line("unsent", 0),
                                                 line("memory", 0), line("words", 0),  line("copies", 0), line("facts", 0)};
  now.plan = std::move(plan);
  return now;
}

void AddSamples(Areas& areas) {
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail =
                                [sample = std::move(sample)](const ScreenContext& context) {
                                  auto screen = std::make_shared<RecordEraseScreen>(context);
                                  screen->ShowSample(sample);
                                  return screen;
                                },
                            .at = {{"settings"}, {"privacy"}, {kRecordErase}}});
  };
  add("record-erase", SampleFind());
  Snapshot searched = SampleFind();
  searched.query = "login";
  searched.search = urnet::SidecarSessionSearchPartial;
  searched.more_count = 12;
  add("record-erase-searched", searched);
  Snapshot none = SampleFind();
  none.rows.reset();
  none.query = "login";
  none.search = urnet::SidecarSessionSearchFailed;
  add("record-erase-search-failed", none);
  Snapshot session = SamplePlan(urnet::SidecarRecordEraseSession);
  session.plan->can_choose_scope = session.plan->can_take_team = true;
  session.plan->helper_count = 2;
  session.plan->before_count = 4;
  add("record-erase-session", session);
  Snapshot counting = session;
  counting.step = urnet::SidecarRecordEraseStepPlanning;
  counting.can_erase = false;
  add("record-erase-counting", counting);
  Snapshot message = SamplePlan(urnet::SidecarRecordEraseMessage);
  message.plan->can_take_session = true;
  add("record-erase-message", message);
  Snapshot entry = SamplePlan(urnet::SidecarRecordEraseEntry);
  entry.plan->team = true;
  entry.plan->label.clear();
  entry.plan->others_count = 1;
  add("record-erase-entry", entry);
  const auto came = [&](const char* name, const char* step, const char* error) {
    Snapshot now = session;
    now.step = step;
    now.error_id = error;
    now.can_erase = false;
    now.can_retry = *error != '\0';
    now.erased_count = 40;
    now.pending_count = 12;
    now.left_count = 5;
    add(name, now);
  };
  came("record-erase-erasing", urnet::SidecarRecordEraseStepErasing, "");
  came("record-erase-checking", urnet::SidecarRecordEraseStepChecking, "");
  came("record-erase-done", urnet::SidecarRecordEraseStepDone, "");
  came("record-erase-goes-on", urnet::SidecarRecordEraseStepGoesOn, "");
  came("record-erase-partial", urnet::SidecarRecordEraseStepPartial, urnet::SidecarRecordEraseErrorIndex);
  came("record-erase-failed", urnet::SidecarRecordEraseStepFailed, urnet::SidecarRecordEraseErrorNotConfirmed);
  came("record-erase-refused", urnet::SidecarRecordEraseStepRefused, urnet::SidecarRecordEraseErrorTooLarge);
  came("record-erase-unsure", urnet::SidecarRecordEraseStepUnsure, urnet::SidecarRecordEraseErrorOffline);
}

}  // namespace

std::string EraseSessionArgument(const std::string& runId) { return bot::ArgumentOf({kSession, runId}); }
std::string EraseMessageArgument(const std::string& runId, const std::string& entryIds) {
  return bot::ArgumentOf({kMessage, runId, entryIds});
}
std::string EraseEntryArgument(const std::string& logId, const std::string& entryId) {
  return bot::ArgumentOf({kEntry, logId, entryId});
}

void AddRecordErase(Areas& areas) {
  areas.AddScreen(kRecordErase, [](const ScreenContext& context) {
    auto screen = std::make_shared<RecordEraseScreen>(context);
    screen->OpenController();
    return screen;
  });
  AddSamples(areas);
}

}  // namespace urnw::sidecar::settings
