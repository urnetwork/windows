// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/RemovedDeletions.h"

#include <string>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::settings {

using kit::hstring;

namespace {

using Deletion = urnet::SidecarRemovedDeletion;

bool Waits(const std::optional<RemovedDeletionsSnapshot>& now) {
  return now && now->read && now->read->state == urnet::SidecarReadContent;
}

// Why the computer's unlock came to nothing, as at a saved password. "" where the person
// said no themselves.
hstring NotDeletedWords(const std::string& unlock) {
  const std::string kind = urnet::sidecarUnlockKindOf(unlock);
  if (kind == urnet::SidecarUnlockKindQuiet) return {};
  if (unlock == urnet::SidecarUnlockStillOpen) return Loc("unlock_still_open");
  if (unlock == urnet::SidecarUnlockTooMany) return Loc("unlock_too_many");
  if (unlock == urnet::SidecarUnlockNoDisplay) return Loc("unlock_no_display");
  if (unlock == urnet::SidecarUnlockNotSetUp) return Loc("unlock_not_set_up");
  if (kind == urnet::SidecarUnlockKindCannotAsk) return Loc("unlock_unsupported");
  return Loc("connections_refused");
}

// How the last answer went. Nothing listed is ever said to be deleted: it is still there.
hstring Notice(const RemovedDeletionsSnapshot& now) {
  const std::string& id = now.notice_id;
  if (id.empty()) return {};
  if (id == urnet::SidecarRemovedDeletionsNoticeDeleted) return Loc("removed_deletions_deleted");
  if (id == urnet::SidecarRemovedDeletionsNoticeDeletedPart) return Loc("removed_deletions_deleted_part");
  if (id == urnet::SidecarRemovedDeletionsNoticeKept) return Loc("removed_deletions_kept");
  if (id == urnet::SidecarRemovedDeletionsNoticeChanged) return Loc("removed_deletions_changed");
  if (id == urnet::SidecarRemovedDeletionsNoticeRefused) return NotDeletedWords(now.notice_error_id);
  return Loc("connections_check");
}

class RemovedDeletionsScreen final : public ControllerScreen<RemovedDeletions, RemovedDeletionsSnapshot> {
 public:
  explicit RemovedDeletionsScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("removed_deletions_title")) {
    Open(OpenRemovedDeletions);
  }

 protected:
  void Draw(const RemovedDeletionsSnapshot* snapshot) override {
    std::vector<kit::Item> items;
    if (snapshot) {
      if (const hstring notice = Notice(*snapshot); !notice.empty()) {
        items.push_back(MessageItem("notice", notice, kit::Action{.label = Loc("dismiss"), .run = [this] {
                                                                    Act([](const RemovedDeletions& c) { c.dismissNotice(); });
                                                                  }}));
      }
    }
    items.push_back(ReadItem(snapshot, {.empty = std::wstring(Loc("settings_approvals_empty")),
                                        .failed = std::wstring(Loc("removed_deletions_failed"))}));
    if (snapshot && HasContent(*snapshot)) {
      items.push_back({.key = "intro", .part = kit::Note{Loc("removed_deletions_intro")}});
      for (const Deletion& row : ValuesOf(snapshot->rows)) AddEntry(items, *snapshot, row);
    }
    Show(std::move(items));
  }

 private:
  // One removed device: how much, what the logins are called, and the two answers. Neither
  // is pushed on the person, and each is for this device alone.
  void AddEntry(std::vector<kit::Item>& items, const RemovedDeletionsSnapshot& now, const Deletion& row) {
    const std::string& key = row.key;
    const hstring name = row.device_name.empty() ? FactsLine({Loc("remote_harnesses_unnamed"), NameText(row.short_id)})
                                                 : NameText(row.device_name);
    items.push_back({.key = key + "-title", .part = kit::SectionTitle{name}});
    kit::Group counts;
    const auto add = [&](const hstring& title, int64_t count) {
      if (count <= 0) return;
      counts.rows.push_back({.key = key + "-count-" + std::to_string(counts.rows.size()),
                             .title = title,
                             .end = kit::End::Value(CountText(count))});
    };
    add(Loc("burner_logins"), row.login_count);
    add(Loc("programs_count_messages"), row.message_count);
    if (!counts.rows.empty()) items.push_back({.key = key + "-counts", .part = std::move(counts)});
    std::wstring names;
    const auto line = [&names](const hstring& text) { names += (names.empty() ? L"" : L"\n") + std::wstring(text); };
    for (const std::string& login : ValuesOf(row.login_names)) line(NameText(login));
    if (0 < row.login_more_count) line(SayCount("bridge_holds_more", row.login_more_count, std::wstring{CountText(row.login_more_count)}));
    if (!names.empty()) items.push_back({.key = key + "-names", .part = kit::Words{hstring{names}}});

    const bool free = now.act_id.empty();
    const auto acts = [&](const char* id) { return now.act_key == key && now.act_id == id; };
    items.push_back({.key = key + "-answers",
                     .part = kit::Actions{
                         .actions = {{.label = Loc("removed_deletions_delete"),
                                      .run = [this, key, review = row.review] { AskToDelete(key, review); },
                                      .enabled = free,
                                      .busy = acts(urnet::SidecarRemovedDeletionsActDelete)},
                                     {.label = Loc("removed_deletions_keep"),
                                      .run =
                                          [this, key, review = row.review] {
                                            Act([key, review](const RemovedDeletions& c) { c.keep(key, review); });
                                          },
                                      .enabled = free,
                                      .busy = acts(urnet::SidecarRemovedDeletionsActKeep)}},
                         .equal = true}});
    if (acts(urnet::SidecarRemovedDeletionsActDelete)) {
      // ur asks for the unlock on this computer. An ask of the app's is one it can't put
      items.push_back({.key = key + "-waits",
                       .part = kit::Note{Loc(now.unlock_number == 0 ? "ur_unlock_dialog" : "sidecar_state_unavailable")}});
    }
  }

  // `review` is what the person has before them: ur deletes nothing if that has changed.
  void AskToDelete(const std::string& key, const std::string& review) {
    Ask({.title = Loc("removed_deletions_delete_title"),
         .text = Loc("removed_deletions_delete_body"),
         .action = {.label = Loc("removed_deletions_delete"),
                    .run =
                        [this, key, review] {
                          Act([key, review](const RemovedDeletions& c) { c.delete_(key, review); });
                        },
                    .danger = true}});
  }
};

}  // namespace

RemovedDeletions OpenRemovedDeletions(const urnet::Sidecar& sidecar, const urnet::Api& api) {
  return sidecar.openRemovedDeletionsViewController(api);
}

std::optional<kit::Row> RemovedDeletionsRow(const std::optional<RemovedDeletionsSnapshot>& now,
                                            std::function<void()> open) {
  if (!Waits(now)) return std::nullopt;
  return kit::Row{.key = kRemovedDeletions,
                  .title = Loc("removed_deletions_title"),
                  .whole = true,
                  .end = kit::End::Go(),
                  .press = std::move(open)};
}

void AddRemovedDeletionsRow(std::vector<kit::Item>& items, const std::optional<RemovedDeletionsSnapshot>& now,
                            std::function<void()> open, std::function<void()> retry) {
  if (std::optional<kit::Row> row = RemovedDeletionsRow(now, open)) {
    items.push_back({.key = kRemovedDeletions, .part = kit::Group{{std::move(*row)}}});
  } else if (now && now->read && now->read->state == urnet::SidecarReadFailed) {
    items.push_back({.key = kRemovedDeletions,
                     .part = kit::Group{{{.key = kRemovedDeletions,
                                          .title = Loc("removed_deletions_title"),
                                          .whole = true,
                                          .supporting = Loc("removed_deletions_failed"),
                                          .end = kit::End::Act({.label = Loc("try_again"), .run = std::move(retry)})}}}});
  }
}

RemovedDeletionsSnapshot SampleRemovedDeletions() {
  RemovedDeletionsSnapshot now;
  now.read = SampleRead("content");
  Deletion phone;
  phone.key = "1";
  phone.device_name = "old-phone";
  phone.login_count = 23;
  phone.message_count = 140;
  phone.login_names = urnet::StringList{"trains.example", "shop.example", "a-very-long-name-for-a-library.example"};
  phone.login_more_count = 20;
  phone.review = "r1";
  Deletion unnamed;
  unnamed.key = "2";
  unnamed.short_id = "3f2a91c0";
  unnamed.message_count = 2;
  unnamed.review = "r2";
  now.rows = urnet::SidecarRemovedDeletionList{phone, unnamed};
  return now;
}

void AddRemovedDeletionsPage(Areas& areas) {
  areas.AddScreen(kRemovedDeletions, MakesScreen<RemovedDeletionsScreen>());
  const auto add = [&areas](const char* name, const RemovedDeletionsSnapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<RemovedDeletionsScreen>(sample),
                            .at = {{kRemovedDeletions, ""}}});
  };
  RemovedDeletionsSnapshot now = SampleRemovedDeletions();
  add("removed-deletions", now);
  RemovedDeletionsSnapshot deleting = now;
  deleting.act_id = urnet::SidecarRemovedDeletionsActDelete;
  deleting.act_key = "1";
  add("removed-deletions-waiting", deleting);
  now.notice_id = urnet::SidecarRemovedDeletionsNoticeChanged;
  now.notice_name = "old-phone";
  add("removed-deletions-changed", now);
  RemovedDeletionsSnapshot failed;
  failed.read = SampleRead("failed", "none", true);
  add("removed-deletions-failed", failed);
}

}  // namespace urnw::sidecar::settings
