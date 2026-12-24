// Memory (T30): what was kept from checked runs and what the person prefers, one line
// for each, all of one a press away.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <optional>

#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Shell/TextCard.h"

namespace urnw::sidecar::settings {
namespace {

using Controller = urnet::SidecarMemoryViewController;
using Snapshot = urnet::SidecarMemorySnapshot;
using Entry = urnet::SidecarMemoryRow;
using kit::hstring;

// The search and the kinds stand over a list too long to read at once.
constexpr int64_t kSearchFrom = 13;
constexpr int kEditorLines = 4;

hstring KindWords(const std::string& kind) {
  if (kind == urnet::SidecarMemoryPreference) return Loc("amp_preference");
  if (kind == urnet::SidecarMemorySuccess) return Loc("amp_worked");
  if (kind == urnet::SidecarMemoryRepair) return Loc("amp_repair");
  return Loc("plan_other");
}

hstring Problem(const std::string& reason) {
  if (reason.empty()) return {};
  if (reason == urnet::SidecarMemoryChanged) return Loc("amp_memory_changed");
  if (reason == urnet::SidecarMemoryNotAllowed) return Loc("models_not_allowed");
  if (reason == urnet::SidecarMemoryOffline) return Loc("load_failed");
  if (reason == urnet::SidecarMemoryTextInvalid) return Loc("amp_text_invalid");
  return Loc("connected_apps_unconfirmed");
}

class MemoryScreen final : public ListScreen<Controller, Snapshot, Entry> {
 public:
  explicit MemoryScreen(const ScreenContext& context)
      : ListScreen(context, Loc("amp_memory"), Loc("load_failed"),
                   {.row = [this](const Entry& entry) { return RowOf(entry); }},
                   {.atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewest(at); }); }}) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openMemoryViewController(api); });
  }

  // For a preview.
  void OpenSample(const std::string& key) { OpenEntry(key); }

 protected:
  void Draw(const Snapshot* snapshot) override {
    canAct_ = snapshot && snapshot->can_act;
    std::vector<kit::Item> head;
    int64_t held = 0;
    if (snapshot) {
      // without a read nobody knows whether it is on, and before the first record there is
      // no place that could keep it
      if (IsRead(*snapshot) && !snapshot->no_vault) {
        const auto change = [this](bool on) { Act([on](const Controller& c) { c.setEnabled(on); }); };
        head.push_back({.key = "enabled",
                        .part = kit::Group{{{.key = "enabled",
                                             .title = Loc("amp_memory"),
                                             .supporting = Loc("amp_memory_line"),
                                             .end = kit::End::Switch(snapshot->enabled, change),
                                             .enabled = canAct_}}}});
      }
      const hstring problem = Problem(snapshot->failed_reason);
      if (!problem.empty()) head.push_back(MessageItem("problem", problem));
      held = snapshot->preference_count + snapshot->success_count + snapshot->repair_count;
      if (kSearchFrom <= held) AddSearch(head, *snapshot);
    }
    const bool waits =
        snapshot && snapshot->read && snapshot->read->error_id == urnet::SidecarMemoryWaitingForDevice;
    head.push_back(ReadItem(snapshot, {.empty = std::wstring(Loc("amp_nothing_remembered")),
                                       .failed = std::wstring(Loc(waits ? "plans_waiting_for_copy" : "load_failed"))}));
    if (snapshot && snapshot->no_match) {
      head.push_back({.key = "none", .part = kit::Note{Say("amp_none_found", InSentence(snapshot->query))}});
    }
    ShowList(snapshot, std::move(head));

    // what is shown now is what is erased: the sdk refuses anything remembered since
    erasable_ = canAct_ && 0 < held ? snapshot->revision : std::string();
    ShowMenu();
    if (open_) {
      if (const Entry* entry = list().Find(open_->key)) {
        open_ = *entry;
      } else if (!snapshot || HoldsAll(*snapshot)) {
        open_.reset();
      }
    }
    if (open_) {
      ShowEntry();
    } else {
      CloseEntry();
    }
  }

 private:
  static bool IsRead(const Snapshot& snapshot) {
    return HasContent(snapshot) || (snapshot.read && snapshot.read->state == urnet::SidecarReadEmpty);
  }

  // An entry that isn't among the rows is gone, and not only out of sight.
  static bool HoldsAll(const Snapshot& snapshot) {
    return snapshot.query.empty() && snapshot.kind.empty() && snapshot.list && !snapshot.list->has_older &&
           !snapshot.list->has_newer;
  }

  kit::Row RowOf(const Entry& entry) {
    return {.key = entry.key,
            .title = NameText(entry.text),
            .supporting = FactsLine({KindWords(entry.kind), AgoText(entry.time_millis)}),
            .end = kit::End::Go(),
            .press = [this, key = entry.key] { OpenEntry(key); }};
  }

  void AddSearch(std::vector<kit::Item>& head, const Snapshot& snapshot) {
    kind_ = snapshot.kind;
    kit::Filters kinds;
    kinds.toggled = [this](const std::string& kind, bool on) {
      kind_ = on ? kind : std::string();
      Search();
    };
    const auto add = [&](const char* kind, int64_t count) {
      if (count == 0) return;
      kinds.filters.push_back(
          {.key = kind, .label = FactsLine({KindWords(kind), CountText(count)}), .on = kind_ == kind});
    };
    add(urnet::SidecarMemoryPreference, snapshot.preference_count);
    add(urnet::SidecarMemorySuccess, snapshot.success_count);
    add(urnet::SidecarMemoryRepair, snapshot.repair_count);
    if (1 < kinds.filters.size()) head.push_back({.key = "kinds", .part = std::move(kinds)});
    head.push_back({.key = "search",
                    .part = kit::Search{.name = Loc("amp_search"),
                                        .query = winrt::to_hstring(snapshot.query),
                                        .changed = [this](std::string query) {
                                          query_ = std::move(query);
                                          Search();
                                        }}});
  }

  void Search() {
    Act([kind = kind_, query = query_](const Controller& c) { c.search(kind, query); });
  }

  void ShowMenu() {
    if (erasable_.empty()) {
      page().SetMenu({});
      return;
    }
    page().SetMenu({{.label = Loc("amp_erase_all"), .run = [this] { AskEraseAll(); }, .danger = true}});
  }

  void AskEraseAll() {
    Ask({.title = Loc("amp_erase_all_title"),
         .text = Loc("amp_erase_all_body"),
         .action = {.label = Loc("amp_erase_all"),
                    .run = [this, revision = erasable_] {
                      Act([revision](const Controller& c) { c.eraseAll(revision); });
                    },
                    .danger = true}});
  }

  void OpenEntry(const std::string& key) {
    const Entry* entry = list().Find(key);
    if (!entry) return;
    open_ = *entry;
    typedOf_ = 0;
    ShowEntry();
  }

  void CloseEntry() {
    open_.reset();
    CloseInner();
  }

  // A preference can be changed; what a check found can only be erased.
  void ShowEntry() {
    const Entry& entry = *open_;
    // a new version is what the person now changes; the same one keeps their words
    if (typedOf_ != entry.version) {
      typedOf_ = entry.version;
      typed_ = entry.text;
      ++fill_;
    }
    OpenInner(entry.key, KindWords(entry.kind), [this] { CloseEntry(); });
    std::vector<kit::Item> items;
    if (entry.can_change) {
      items.push_back({.key = "editor",
                       .part = kit::Field{.label = Loc("amp_preference"),
                                          .text = winrt::to_hstring(entry.text),
                                          .fill = fill_,
                                          .lines = kEditorLines,
                                          .enabled = canAct_,
                                          .edited = [this](std::string text) {
                                            typed_ = std::move(text);
                                            ShowEntryAct();
                                          }}});
    } else {
      items.push_back(TextCard("text", {NameText(entry.text)}));
    }
    std::vector<hstring> why;
    for (const std::string& part : {entry.why, entry.how, entry.passed_check}) {
      if (!part.empty()) why.push_back(NameText(part));
    }
    if (!why.empty()) items.push_back(TextCard("why", std::move(why)));
    if (entry.ambiguous) items.push_back({.key = "ambiguous", .part = kit::Note{Loc("amp_ambiguous")}});
    items.push_back({.key = "untrusted", .part = kit::Note{Loc("bot_run_untrusted_text")}});
    items.push_back({.key = "erase",
                     .part = kit::Actions{{{.label = Loc("amp_erase"),
                                            .run =
                                                [this, key = entry.key, version = entry.version] {
                                                  Act([key, version](const Controller& c) { c.erase(key, version); });
                                                  CloseEntry();
                                                },
                                            .danger = true,
                                            .enabled = canAct_}}}});
    ShowInner(std::move(items));
    ShowEntryAct();
  }

  void ShowEntryAct() {
    if (!open_) return;
    if (!open_->can_change || typed_ == open_->text) {
      inner().SetFoot({});
      return;
    }
    const bool blank = typed_.find_first_not_of(" \t\r\n") == std::string::npos;
    inner().SetFoot({{.label = Loc("save"),
                     .run =
                         [this, key = open_->key, version = open_->version] {
                           Act([key, version, text = typed_](const Controller& c) {
                             c.changePreference(key, version, text);
                           });
                           CloseEntry();
                         },
                     .enabled = canAct_ && !blank}});
  }

  bool canAct_ = false;
  // all of it, as shown; "" where nothing can be erased
  std::string erasable_;
  std::string kind_;
  std::string query_;
  // the open one as last read, for a long list lets go of rows out of sight, and what
  // is typed over the version of it that is shown
  std::optional<Entry> open_;
  std::string typed_;
  int64_t typedOf_ = 0;
  int64_t fill_ = 0;
};

Snapshot Sample(int count) {
  Snapshot snapshot;
  snapshot.read = SampleRead(0 < count ? "content" : "empty");
  snapshot.enabled = true;
  snapshot.can_act = true;
  snapshot.revision = "1";
  urnet::SidecarMemoryRowList rows;
  const char* kinds[] = {urnet::SidecarMemoryPreference, urnet::SidecarMemorySuccess, urnet::SidecarMemoryRepair};
  const char* texts[] = {"Write commit messages in the past tense.",
                         "The tests need the build folder outside the checkout.",
                         "A stale lock file stopped the build; removing it fixed that."};
  for (int i = 0; i < count; ++i) {
    Entry entry;
    entry.key = std::to_string(i);
    entry.version = 1;
    entry.kind = kinds[i % 3];
    entry.text = texts[i % 3];
    entry.can_change = i % 3 == 0;
    entry.why = "From the run fix-login.";
    if (i % 3 != 0) entry.passed_check = "All 214 tests passed.";
    entry.ambiguous = i == 2;
    entry.untrusted = true;
    entry.time_millis = 1'766'000'000'000;
    rows.push_back(entry);
  }
  snapshot.preference_count = (count + 2) / 3;
  snapshot.success_count = (count + 1) / 3;
  snapshot.repair_count = count / 3;
  SampleRows(snapshot.list, snapshot.rows, std::move(rows));
  return snapshot;
}

}  // namespace

void AddMemory(Areas& areas) {
  areas.AddScreen("memory", MakesScreen<MemoryScreen>());
  const auto add = [&areas](const char* name, const Snapshot& sample, const std::string& open) {
    areas.AddPreview(name, {.section = Section::Account, .detail = [sample, open](const ScreenContext& context) {
                              auto screen = std::make_shared<MemoryScreen>(context);
                              screen->ShowSample(sample);
                              if (!open.empty()) screen->OpenSample(open);
                              return screen;
                            }});
  };
  add("memory", Sample(5), "");
  add("memory-many", Sample(150), "");
  add("memory-none", Sample(0), "");
  add("memory-preference", Sample(5), "0");
  add("memory-repair", Sample(5), "2");
  Snapshot refused = Sample(5);
  refused.failed_reason = urnet::SidecarMemoryChanged;
  add("memory-changed", refused, "");
  Snapshot before = Sample(0);
  before.no_vault = true;
  before.can_act = false;
  add("memory-before", before, "");
  Snapshot waiting = Sample(0);
  waiting.read = SampleRead(urnet::SidecarReadFailed);
  waiting.read->error_id = urnet::SidecarMemoryWaitingForDevice;
  waiting.can_act = false;
  add("memory-waiting", waiting, "");
  waiting.read->error_id = urnet::SidecarStorageSwitchingWaits;
  waiting.read->error_device_name = "Dana's laptop";
  add("memory-moving", waiting, "");
}

}  // namespace urnw::sidecar::settings
