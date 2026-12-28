// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/AgentSettingsScreen.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Pickers.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarAgentSettingsViewController;
using Snapshot = urnet::SidecarAgentSettingsSnapshot;
using Approval = urnet::SidecarAgentApprovalRow;
using Folder = urnet::SidecarAgentFolderRow;
namespace controls = winrt::Microsoft::UI::Xaml::Controls;
using winrt::Windows::Foundation::IReference;
using winrt::Windows::Foundation::TimeSpan;

// The deadlines to choose from, in minutes; the one in force is always among them.
constexpr int64_t kDefaultMinutes[] = {15, 30, 60, 120, 240, 480};
constexpr int64_t kLongestMinutes[] = {60, 120, 240, 480, 1440};

// The day's name, 0 for Sunday, in the person's language.
hstring WeekdayName(int64_t day) {
  // Windows counts from Monday
  const auto name = LOCALE_SDAYNAME1 + static_cast<LCTYPE>((day + 6) % 7);
  wchar_t text[80] = {};
  const std::wstring language{winrt::to_hstring(PrimaryLanguage())};
  if (!::GetLocaleInfoEx(language.c_str(), name, text, 80)) ::GetLocaleInfoEx(L"en-US", name, text, 80);
  return hstring{text};
}

// A time of day with the system's picker, whose own tick takes it: `changed` gets the
// minutes from midnight.
kit::Item HourItem(std::string key, const hstring& name, int64_t minutes, std::function<void(int64_t)> changed) {
  const auto make = [changed = std::move(changed)] {
    controls::StackPanel panel;
    panel.Spacing(kit::kSpaceS);
    panel.Children().Append(kit::MakeText(L"KitBodyTextStyle"));
    controls::TimePicker clock;
    clock.HorizontalAlignment(winrt::Microsoft::UI::Xaml::HorizontalAlignment::Stretch);
    clock.SelectedTimeChanged([changed](const controls::TimePicker& clock, const auto&) {
      const auto time = clock.SelectedTime();
      const auto shown = clock.Tag().try_as<IReference<int64_t>>();
      if (!time || !shown) return;
      // what a snapshot shows is not the person's change
      const int64_t picked = std::chrono::duration_cast<std::chrono::minutes>(time.Value()).count();
      if (picked != shown.Value()) changed(picked);
    });
    panel.Children().Append(clock);
    controls::Border card;
    card.Style(kit::StyleOf(L"KitCardStyle"));
    card.Padding(winrt::Microsoft::UI::Xaml::ThicknessHelper::FromLengths(kit::kSpaceL, kit::kSpaceM, kit::kSpaceL, kit::kSpaceM));
    card.Child(panel);
    return card.as<kit::FrameworkElement>();
  };
  const auto update = [name, minutes](const kit::FrameworkElement& element) {
    const auto panel = element.as<controls::Border>().Child().as<controls::StackPanel>();
    panel.Children().GetAt(0).as<controls::TextBlock>().Text(name);
    const auto clock = panel.Children().GetAt(1).as<controls::TimePicker>();
    winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(clock, name);
    clock.Tag(winrt::box_value(minutes));
    const TimeSpan time = std::chrono::minutes(minutes);
    const auto now = clock.SelectedTime();
    if (!now || now.Value() != time) clock.SelectedTime(IReference<TimeSpan>(time));
  };
  return {.key = std::move(key), .part = kit::Custom{.make = make, .update = update}};
}

// How a repository's work is finished: where to, by a merge or a request for one.
hstring ApprovalWords(const Approval& approval) {
  return FactsLine({LeftToRight(L"\u2192 " + std::wstring{winrt::to_hstring(approval.target)}),
                    Loc(approval.practice == "merge" ? "agent_prefs_merge" : "agent_prefs_pull"),
                    PathText(approval.destination)});
}

hstring FolderWords(const Folder& folder) {
  hstring state = Loc("agent_prefs_index_unavailable");
  if (folder.state == urnet::SidecarAgentFolderReady) {
    state = Say("agent_prefs_index_totals", CountIn(folder.file_count), CountIn(folder.repository_count));
  } else if (folder.state == urnet::SidecarAgentFolderIndexing) {
    state = Loc("agent_prefs_indexing");
  }
  hstring warning;
  if (folder.warning == urnet::SidecarAgentFolderPeriodic) warning = Loc("agent_prefs_index_periodic");
  if (folder.warning == urnet::SidecarAgentFolderCache) warning = Loc("agent_prefs_index_cache");
  return FactsLine({state, warning});
}

hstring SettingErrorWords(const std::string& errorId) {
  if (errorId == urnet::SidecarAgentErrorChanged) return Loc("agent_prefs_moved");
  if (errorId == urnet::SidecarAgentErrorOffline) return Loc("compute_pay_offline");
  if (errorId == urnet::SidecarAgentErrorFolder) return Loc("agent_prefs_folder_refused");
  return Loc("models_change_failed");
}

class AgentSettingsScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit AgentSettingsScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("bot_harness_title")),
        review_([this](const std::string&) { return ReviewSheet(*shown_->review); },
                [this](const std::string&) { Act([](const Controller& c) { c.cancelReview(); }); }) {
    LoadLook();
  }

  void OpenController() {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openAgentSettingsViewController(api);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    Show(Items());
    review_.Show(root(), context(), shown_ && shown_->review ? "review-" + shown_->review->kind : "");
  }

 private:
  static ReadWords Words() {
    const std::wstring unread{Loc("agent_prefs_unavailable")};
    return {.empty = unread, .failed = unread};
  }
  static bool IsRead(const std::optional<urnet::SidecarReadState>& read) {
    return read && (read->state == urnet::SidecarReadContent || read->state == urnet::SidecarReadEmpty);
  }

  std::vector<kit::Item> Items() {
    std::vector<kit::Item> items;
    if (!shown_) return {ReadItem(nullptr, Words())};
    const Snapshot& now = *shown_;
    AddLastChange(items);
    items.push_back(ReadItem(&now, Words()));
    // nothing below is known yet, or can be: why stands once
    if (!HasContent(now)) return items;
    items.push_back(
        {.key = "instructions",
         .part = kit::Group{{{.key = "to-instructions",
                              .title = Loc("agent_prefs_instructions"),
                              .supporting = now.instructions_byte_count == 0
                                                ? Loc("none")
                                                : Loc("agent_prefs_changed") + L" " +
                                                      AgoText(now.instructions_changed_millis),
                              .end = kit::End::Go(),
                              .press = [this] { this->context().open({"T34", ""}); }},
                             {.key = "to-git",
                              .title = Loc("git_title"),
                              .supporting = Loc("git_row"),
                              .end = kit::End::Go(),
                              .press = [this] { this->context().open({"T78", ""}); }}}}});
    AddDefaults(items);
    AddDigest(items);
    AddFolders(items);
    AddApprovals(items);
    return items;
  }

  // What the last change came to: Undo for a while, or why it was not kept.
  void AddLastChange(std::vector<kit::Item>& items) {
    if (!shown_->error_id.empty()) {
      items.push_back(NoticeItem("failed", SettingErrorWords(shown_->error_id), kit::Tone::Danger,
                                 [this] { Act([](const Controller& c) { c.clearError(); }); }));
    } else if (!shown_->undo_setting.empty()) {
      items.push_back(
          {.key = "undo-" + shown_->undo_setting,
           .part = kit::Group{{{.key = "undo-row",
                                .title = Loc("agent_prefs_saved"),
                                .end = kit::End::Act({.label = Loc("burner_undo"), .run = [this] {
                                                        Act([](const Controller& c) { c.undo(); });
                                                      }})}}}});
    }
  }

  // ---- what a run takes where nothing else says ----

  // One of a few. Where there is nowhere to keep it, the one in force alone; a value this
  // app doesn't know is left as it is.
  void AddChoice(std::vector<kit::Item>& items, const std::string& id, const hstring& title, const hstring& help,
                 const std::string& chosen, std::vector<kit::Option> options,
                 std::function<void(const std::string&)> choose) {
    items.push_back({.key = id + "-title", .part = kit::SectionTitle{title}});
    const auto found = std::ranges::find(options, chosen, &kit::Option::key);
    if (found == options.end()) {
      items.push_back({.key = id + "-update", .part = kit::Note{Loc("agent_prefs_update")}});
    } else if (!shown_->can_change) {
      items.push_back({.key = id + "-shown",
                       .part = kit::Group{{{.key = id + "-row", .title = found->label, .enabled = false}}}});
    } else {
      items.push_back({.key = id,
                       .part = kit::Choice{.name = title,
                                           .options = std::move(options),
                                           .chosenKey = chosen,
                                           .chosen = std::move(choose)}});
    }
    items.push_back({.key = id + "-help", .part = kit::Note{help}});
  }

  void AddDefaults(std::vector<kit::Item>& items) {
    const Snapshot& now = *shown_;
    AddChoice(items, "hedge", Loc("agent_prefs_hedge"), Loc("agent_prefs_hedge_help"), now.hedge,
              {{urnet::SidecarAgentHedgeAuto, Loc("auto")},
               {urnet::SidecarAgentHedgeOn, Loc("on")},
               {urnet::SidecarAgentHedgeOff, Loc("off")}},
              [this](const std::string& hedge) { Act([hedge](const Controller& c) { c.setHedge(hedge); }); });
    AddChoice(items, "busy", Loc("agent_prefs_busy"), Loc("agent_prefs_busy_help"), now.when_busy,
              {{urnet::SidecarAgentWhenBusyAuto, Loc("auto")},
               {urnet::SidecarAgentWhenBusyNewSession, Loc("bot_run_new_session")},
               {urnet::SidecarAgentWhenBusyQueue, Loc("bot_run_queue")}},
              [this](const std::string& busy) { Act([busy](const Controller& c) { c.setWhenBusy(busy); }); });
    // limits this app doesn't know
    if (now.default_minutes == 0) return;
    kit::Group deadlines;
    deadlines.rows.push_back(DeadlineRow(
        "deadline-default", Loc("bot_deadline_default"), {std::begin(kDefaultMinutes), std::end(kDefaultMinutes)},
        now.default_minutes,
        [this](int64_t minutes) { Act([minutes](const Controller& c) { c.setDefaultMinutes(minutes); }); }));
    deadlines.rows.push_back(DeadlineRow(
        "deadline-longest", Loc("bot_deadline_maximum"), {std::begin(kLongestMinutes), std::end(kLongestMinutes)},
        now.proposal_cap_minutes,
        [this](int64_t minutes) { Act([minutes](const Controller& c) { c.setProposalCapMinutes(minutes); }); }));
    deadlines.rows.push_back({.key = "first-pass",
                              .title = Loc("bot_deadline_notify"),
                              .whole = true,
                              .end = kit::End::Switch(now.notify_first_pass,
                                                      [this](bool on) {
                                                        Act([on](const Controller& c) { c.setNotifyFirstPass(on); });
                                                      }),
                              .enabled = now.can_change});
    items.push_back({.key = "deadlines", .part = std::move(deadlines)});
    items.push_back({.key = "deadline-help", .part = kit::Note{Loc("agent_prefs_deadline_help")}});
  }

  kit::Row DeadlineRow(std::string key, const hstring& title, std::vector<int64_t> choices, int64_t chosen,
                       const std::function<void(int64_t)>& choose) {
    choices.push_back(chosen);
    std::ranges::sort(choices);
    choices.erase(std::ranges::unique(choices).begin(), choices.end());
    std::vector<kit::Action> actions;
    for (const int64_t minutes : choices) {
      actions.push_back({.label = MinutesText(minutes),
                         .run = [choose, minutes] { choose(minutes); },
                         .checked = minutes == chosen});
    }
    return {.key = std::move(key),
            .title = title,
            .whole = true,
            .supporting = MinutesText(chosen),
            .end = kit::End::Menu(std::move(actions)),
            .enabled = shown_->can_change};
  }

  // ---- what is read for the work left open ----

  void AddDigest(std::vector<kit::Item>& items) {
    items.push_back(PartReadItem("digest-read", shown_->digest_read, Words()));
    if (!IsRead(shown_->digest_read)) return;
    const Snapshot& now = *shown_;
    kit::Group digest;
    digest.rows.push_back({.key = "digest-on",
                           .title = Loc("agent_prefs_digest"),
                           .whole = true,
                           .supporting = Loc("agent_prefs_digest_help"),
                           .end = kit::End::Switch(now.digest_on, [this](bool on) {
                             SetDigest(on, shown_->digest_day, shown_->digest_hour * 60 + shown_->digest_minute);
                           })});
    if (now.digest_on) {
      std::vector<kit::Action> days;
      for (int64_t day = 0; day < 7; ++day) {
        days.push_back({.label = WeekdayName(day),
                        .run =
                            [this, day] {
                              SetDigest(true, day, shown_->digest_hour * 60 + shown_->digest_minute);
                            },
                        .checked = day == now.digest_day});
      }
      digest.rows.push_back({.key = "digest-day",
                             .title = Loc("agent_prefs_digest_day"),
                             .supporting = WeekdayName(now.digest_day),
                             .end = kit::End::Menu(std::move(days))});
    }
    items.push_back({.key = "digest", .part = std::move(digest)});
    if (!now.digest_on) return;
    items.push_back(HourItem("digest-time", Loc("agent_prefs_digest_time"),
                             now.digest_hour * 60 + now.digest_minute, [this](int64_t minutes) {
                               if (shown_) SetDigest(true, shown_->digest_day, minutes);
                             }));
  }

  void SetDigest(bool on, int64_t day, int64_t minutes) {
    Act([=](const Controller& c) { c.setDigest(on, day, minutes / 60, minutes % 60); });
  }

  void AddFolders(std::vector<kit::Item>& items) {
    items.push_back({.key = "folders-title", .part = kit::SectionTitle{Loc("agent_prefs_folders")}});
    items.push_back(PartReadItem("folders-read", shown_->folders_read, Words()));
    if (IsRead(shown_->folders_read)) {
      kit::Group folders;
      for (const Folder& folder : ValuesOf(shown_->folders)) {
        folders.rows.push_back({.key = "folder-" + folder.path,
                                .title = PathText(folder.path),
                                .code = true,
                                .whole = true,
                                .supporting = FolderWords(folder),
                                .end = kit::End::Act({.label = Loc("remove"),
                                                      .run =
                                                          [this, path = folder.path] {
                                                            Act([path](const Controller& c) {
                                                              c.askRemoveFolder(path);
                                                            });
                                                          },
                                                      .danger = true})});
      }
      if (!folders.rows.empty()) items.push_back({.key = "folders", .part = std::move(folders)});
      kit::Actions acts;
      if (shown_->more_folders) {
        acts.actions.push_back({.label = Loc("bot_run_show_more"), .run = [this] {
                                  Act([](const Controller& c) { c.loadMoreFolders(); });
                                }});
      }
      acts.actions.push_back({.label = Loc("agent_prefs_add"), .run = [this] {
                                PickFolder([this, weak = weak_from_this()](std::string path) {
                                  // the page may be gone by then
                                  const auto alive = weak.lock();
                                  if (!alive) return;
                                  Act([path](const Controller& c) { c.addFolder(path); });
                                });
                              }});
      items.push_back({.key = "folder-acts", .part = std::move(acts)});
    }
    items.push_back({.key = "folders-help", .part = kit::Note{Loc("agent_prefs_folders_help")}});
  }

  // A standing approval is given in a Finish (T36), and taken back here.
  void AddApprovals(std::vector<kit::Item>& items) {
    // unread is not none: what still stands is said, or that it couldn't be read
    const bool isRead = IsRead(shown_->approvals_read);
    if (isRead && ValuesOf(shown_->approvals).empty()) return;
    items.push_back({.key = "standing-title", .part = kit::SectionTitle{Loc("agent_prefs_standing")}});
    items.push_back(PartReadItem("standing-read", shown_->approvals_read, Words()));
    if (!isRead) return;
    kit::Group group;
    for (const Approval& approval : *shown_->approvals) {
      kit::Row row{.key = "approval-" + approval.key,
                   .title = NameText(approval.repository),
                   .whole = true,
                   .supporting = ApprovalWords(approval)};
      row.end = approval.standing ? kit::End::Act({.label = Loc("agent_prefs_revoke"),
                                                   .run =
                                                       [this, key = approval.key] {
                                                         Act([key](const Controller& c) { c.askRevoke(key); });
                                                       },
                                                   .danger = true})
                                  : kit::End::Value(Loc("off"));
      group.rows.push_back(std::move(row));
    }
    items.push_back({.key = "standing", .part = std::move(group)});
    if (!shown_->more_approvals) return;
    items.push_back({.key = "more-approvals",
                     .part = kit::Actions{.actions = {{.label = Loc("bot_run_show_more"), .run = [this] {
                                                         Act([](const Controller& c) { c.loadMoreApprovals(); });
                                                       }}}}});
  }

  // Before a change that costs more, or that can't be put back.
  SheetParts ReviewSheet(const urnet::SidecarAgentSettingsReview& review) {
    SheetParts sheet;
    const auto run = [this, revision = review.revision] {
      Act([revision](const Controller& c) { c.confirm(revision); });
    };
    if (review.kind == urnet::SidecarAgentReviewHedge) {
      sheet.title = Loc("agent_prefs_hedge");
      sheet.items.push_back({.key = "asks", .part = kit::Words{Loc("agent_prefs_hedge_help")}});
      sheet.action = {.label = Loc("on"), .run = run};
    } else if (review.kind == urnet::SidecarAgentReviewRevoke) {
      sheet.title = Loc("agent_prefs_standing");
      if (review.approval) {
        sheet.items.push_back({.key = "asks",
                               .part = kit::Words{Paragraphs({NameText(review.approval->repository),
                                                              ApprovalWords(*review.approval)})}});
      }
      sheet.action = {.label = Loc("agent_prefs_revoke"), .run = run, .danger = true};
    } else {
      sheet.title = Loc("remove");
      sheet.items.push_back({.key = "asks", .part = kit::Words{PathText(review.path), kit::WordsUse::Code}});
      sheet.action = {.label = Loc("remove"), .run = run, .danger = true};
    }
    return sheet;
  }

  std::optional<Snapshot> shown_;
  // last, so it closes while what it draws still stands
  OneSheet review_;
};

// ---- previews ------------------------------------------------------------------

Approval SampleApproval(const char* id, const char* repository, const char* practice, bool standing) {
  Approval approval;
  approval.key = id;
  approval.repository = repository;
  approval.destination = "github.com/example/" + approval.repository;
  approval.target = "main";
  approval.practice = practice;
  approval.standing = standing;
  return approval;
}

Folder SampleFolder(const char* path, const char* state) {
  Folder folder;
  folder.path = path;
  folder.state = state;
  return folder;
}

Snapshot Sample() {
  Snapshot now;
  now.version = 1;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.can_change = true;
  now.instructions_byte_count = 412;
  now.instructions_changed_millis = 1'765'700'000'000;
  now.hedge = urnet::SidecarAgentHedgeAuto;
  now.when_busy = urnet::SidecarAgentWhenBusyAuto;
  now.default_minutes = 60;
  now.proposal_cap_minutes = 480;
  now.notify_first_pass = true;
  now.digest_read = now.folders_read = now.approvals_read = SampleRead(urnet::SidecarReadContent);
  now.digest_on = true;
  now.digest_day = 1;
  now.digest_hour = 9;
  now.digest_minute = 30;
  Folder work = SampleFolder("C:\\Users\\dana\\projects", urnet::SidecarAgentFolderReady);
  work.file_count = 48'210;
  work.repository_count = 14;
  Folder drive = SampleFolder("D:\\archive\\2025\\client work\\reports and drafts", urnet::SidecarAgentFolderReady);
  drive.file_count = 1'204;
  drive.warning = urnet::SidecarAgentFolderPeriodic;
  now.folders = {work, drive, SampleFolder("C:\\Users\\dana\\notes", urnet::SidecarAgentFolderIndexing)};
  now.folder_count = 3;
  now.approvals = {SampleApproval("a1", "rate-limiter", "merge", true),
                   SampleApproval("a2", "website", "pull_request", false)};
  now.approval_count = 2;
  return now;
}

Snapshot SampleReview(const char* kind) {
  Snapshot now = Sample();
  now.review.emplace();
  now.review->revision = "r1";
  now.review->kind = kind;
  now.review->path = now.folders->at(1).path;
  now.review->approval = now.approvals->front();
  return now;
}

}  // namespace

void AddAgentSettings(Areas& areas) {
  const Areas::Factory make = [](const ScreenContext& context) {
    auto screen = std::make_shared<AgentSettingsScreen>(context);
    screen->OpenController();
    return screen;
  };
  areas.AddScreen("T72", make);
  // Settings opens its pages by the row
  areas.AddScreen("agents", make);
  const auto add = [&areas](const char* name, Snapshot sample) {
    AddBotPreview(areas, name, {}, MakesSample<AgentSettingsScreen>(std::move(sample)));
  };
  add("bot.agent-settings", Sample());
  Snapshot saved = Sample();
  saved.undo_setting = urnet::SidecarAgentSettingHedge;
  add("bot.agent-settings-saved", std::move(saved));
  Snapshot refused = Sample();
  refused.error_setting = urnet::SidecarAgentSettingFolder;
  refused.error_id = urnet::SidecarAgentErrorFolder;
  add("bot.agent-settings-refused", std::move(refused));
  add("bot.agent-settings-hedge", SampleReview(urnet::SidecarAgentReviewHedge));
  add("bot.agent-settings-revoke", SampleReview(urnet::SidecarAgentReviewRevoke));
  add("bot.agent-settings-remove", SampleReview(urnet::SidecarAgentReviewRemove));
}

}  // namespace urnw::sidecar::bot
