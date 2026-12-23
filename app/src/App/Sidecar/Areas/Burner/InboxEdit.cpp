// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Burner/InboxEdit.h"

#include <utility>

#include "PageContext.h"

namespace urnw::sidecar::burner {

using pages::Loc;

void InboxEditSheet::Open() {
  held_ = {};
  held_.read = urnet::SidecarReadState{};
  held_.read->state = urnet::SidecarReadLoading;
  asks_ = false;
  open_ = true;
  Redraw();
}

void InboxEditSheet::Draw(const InboxEditSnapshot* snapshot) {
  held_ = snapshot ? *snapshot : InboxEditSnapshot{};
  if (!open_) return;
  if (held_.deleted) {
    End(true);
    return;
  }
  const bool done = held_.task && held_.task->state == urnet::SidecarMailTaskDone;
  if (done && held_.act == urnet::SidecarMailInboxActSave) {
    End(false);
    return;
  }
  Redraw();
}

void InboxEditSheet::End(bool deleted) {
  open_ = false;
  shows_ = Shows::None;
  sheet_.Close([closed = acts_.closed, deleted] { closed(deleted); });
}

void InboxEditSheet::Redraw() {
  const Shows shows = asks_ ? Shows::Question : Shows::Fields;
  if (std::exchange(shows_, shows) != shows) sheet_.Close();
  asks_ ? DrawQuestion() : DrawFields();
}

void InboxEditSheet::DrawFields() {
  const bool enabled = held_.can_edit && !IsRunning(held_.task);
  const bool saving = held_.act == urnet::SidecarMailInboxActSave && IsRunning(held_.task);
  ReadWords words;
  words.empty = Localized("burner_unavailable");
  words.failed = Localized("load_failed");
  const ReadView view = ReadViewOf(held_.read.value_or(urnet::SidecarReadState{}), words, Localized("sidecar_state_unavailable"),
                                   Localized("sidecar_state_locked"));
  std::vector<kit::Item> items;
  items.push_back(
      {.key = "read",
       .part = kit::Read{.view = view,
                         .skeletonRowCount = 2,
                         .retry = [act = acts_.act] { act([](const InboxEdit& edit) { edit.refresh(); }); },
                         .inCard = true}});
  if (view.body != ReadBody::Content) {
    sheet_.Show(over_, context_, Loc("burner_edit_inbox"), std::move(items), {}, [this] { End(false); });
    return;
  }
  items.push_back({.key = "address", .part = kit::Note{AddressText(held_.address)}});
  items.push_back({.key = "name",
                   .part = kit::Field{.label = Loc("burner_inbox_name"),
                                      .text = winrt::to_hstring(held_.name),
                                      .fill = held_.fill_number,
                                      .enabled = enabled,
                                      .edited = [act = acts_.act](std::string name) {
                                        act([name](const InboxEdit& edit) { edit.editName(name); });
                                      }}});
  std::vector<kit::Row> rows;
  rows.push_back({.key = "in-all",
                  .title = Loc("burner_inbox_in_all"),
                  .end = kit::End::Switch(held_.in_all_inboxes,
                                          [act = acts_.act](bool all) {
                                            act([all](const InboxEdit& edit) { edit.setInAllInboxes(all); });
                                          }),
                  .enabled = enabled});
  items.push_back({.key = "settings", .part = kit::Group{std::move(rows)}});
  if (held_.can_delete) {
    items.push_back({.key = "delete", .part = kit::Actions{{{.label = Loc("burner_inbox_delete"),
                                                             .run =
                                                                 [this] {
                                                                   asks_ = true;
                                                                   Redraw();
                                                                 },
                                                             .danger = true,
                                                             .enabled = !IsRunning(held_.task)}}}});
  }
  if (held_.act == urnet::SidecarMailInboxActSave) {
    AddSaid(items, "said",
            TaskText(
                held_.task, [](std::string_view) { return "models_change_failed"; }, "burner_group_write_unknown"),
            kit::Tone::Caution);
  }
  sheet_.Show(over_, context_, Loc("burner_edit_inbox"), std::move(items),
              {.label = Loc("save"),
               .run = [act = acts_.act] { act([](const InboxEdit& edit) { edit.save(); }); },
               .enabled = held_.can_save || saving,
               .busy = saving},
              [this] { End(false); });
}

// The same sheet, since the window shows one at a time: what goes and what stays, for
// the address that was shown.
void InboxEditSheet::DrawQuestion() {
  const bool running = held_.act == urnet::SidecarMailInboxActDelete && IsRunning(held_.task);
  std::vector<kit::Item> items;
  items.push_back({.key = "line",
                   .part = kit::Words{Say("burner_inbox_delete_line", std::wstring{AddressText(held_.address)})}});
  if (held_.only) items.push_back({.key = "only", .part = kit::Words{Loc("burner_inbox_delete_only")}});
  if (held_.act == urnet::SidecarMailInboxActDelete) {
    AddSaid(items, "said", ChangeTaskText(held_.task), kit::Tone::Caution);
  }
  sheet_.Show(over_, context_, Loc("burner_inbox_delete"), std::move(items),
              {.label = Loc("burner_inbox_delete"),
               .run = [act = acts_.act, address = held_.address] {
                 act([address](const InboxEdit& edit) { edit.delete_(address); });
               },
               .danger = true,
               .enabled = held_.can_delete || running,
               .busy = running},
              [this] {
                // back to the fields, which keep what was typed
                asks_ = false;
                Redraw();
              });
}

}  // namespace urnw::sidecar::burner
