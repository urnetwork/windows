// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Burner/LoginEnd.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/ModelWords.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

using End = urnet::SidecarMailLoginEnd;

// One of the three: what it will do, that it does it, and that it is done or why not. One
// with nothing to do has no line.
void AddStep(std::vector<kit::Row>& rows, const char* key, const std::string& state, const hstring& todo,
             const char* done, const char* failed) {
  if (state == urnet::SidecarMailEndSkipped) return;
  kit::Row row{.key = key, .title = todo, .whole = true};
  if (state == urnet::SidecarMailEndWorking) {
    row.end = kit::End::Busy(todo);
  } else if (state == urnet::SidecarMailEndDone) {
    row.title = Loc(done);
    row.end = kit::End::Choice(true);
  } else if (state == urnet::SidecarMailEndFailed) {
    row.supporting = Loc(failed);
  }
  rows.push_back(std::move(row));
}

void AddWhatItDoes(std::vector<kit::Item>& items, const End& end, const LoginEndActs& acts) {
  const hstring address = AddressText(end.address);
  const std::wstring site = InSentence(end.site.empty() ? address : NameText(end.site));
  std::vector<kit::Row> steps;
  AddStep(steps, "unsubscribe", end.unsubscribe, Say("burner_end_unsubscribe", site), "burner_cleanup_unsubscribed",
          EndUnsubscribeKey(end.unsubscribe_reason_id));
  AddStep(steps, "burn", end.burn, Say("burner_end_burn", InSentence(address)), "burner_end_burned",
          "burner_end_burn_failed");
  AddStep(steps, "delete", end.delete_, Loc("burner_end_delete"), "burner_end_deleted", "burner_end_delete_failed");
  if (!steps.empty()) items.push_back({.key = "steps", .part = kit::Group{std::move(steps)}});
  std::vector<hstring> kept;
  for (const std::string& login : ValuesOf(end.kept_for)) kept.push_back(NameText(login));
  if (!kept.empty()) {
    items.push_back({.key = "kept",
                     .part = kit::Note{Say("burner_end_kept", InSentence(address), InSentence(hstring{bot::NamesIn(kept)}))}});
  }
  if (end.burn != urnet::SidecarMailEndSkipped) {
    items.push_back({.key = "bounces", .part = kit::Note{Loc("burner_address_bounces")}});
  }
  // the site keeps its own account of the person, which nobody but them can end
  kit::Row account{.key = "account", .title = Say("burner_end_account", site), .whole = true};
  if (!end.site_url.empty()) {
    account.end = kit::End::Act(
        {.label = Loc("burner_end_open"), .run = [open = acts.openSite, url = end.site_url] { open(url); }});
  }
  items.push_back({.key = "account", .part = kit::Group{{std::move(account)}}});
}

bool HasFailedStep(const End& end) {
  for (const std::string* state : {&end.unsubscribe, &end.burn, &end.delete_}) {
    if (*state == urnet::SidecarMailEndFailed) return true;
  }
  return false;
}

}  // namespace

SheetParts LoginEndSheet(const End& end, bool asksHere, const LoginEndActs& acts) {
  SheetParts sheet{.title = end.site.empty() ? Loc("burner_login_done")
                                             : Say("burner_login_done_title", InSentence(end.site))};
  ReadWords words;
  words.empty = Localized("burner_category_login_unavailable");
  words.failed = Localized("load_failed");
  const ReadView view = ViewOfRead(end.read, words);
  const bool shown = view.body == ReadBody::Content;
  sheet.items.push_back({.key = "read",
                         .part = kit::Read{.view = view, .skeletonRowCount = 3, .retry = acts.review, .inCard = true}});
  if (shown) AddWhatItDoes(sheet.items, end, acts);
  if (asksHere) {
    AddSaid(sheet.foot, "unlock", Loc("sidecar_state_unavailable"), kit::Tone::Caution);
  } else if (!HasFailedStep(end)) {
    AddSaid(sheet.foot, "said", CategoryTaskText(end.task), kit::Tone::Caution);
  }
  const bool running = IsRunning(end.task);
  if (end.task && end.task->state == urnet::SidecarMailTaskDone) {
    sheet.action = {.label = Loc("done"), .run = acts.close};
    sheet.leave = sheet.action.label;
    return sheet;
  }
  const bool again = end.task && !end.task->state.empty() && !running;
  sheet.action = {.label = Loc(again                                         ? "try_again"
                               : end.burn == urnet::SidecarMailEndSkipped ? "burner_end_confirm_kept"
                                                                          : "burner_end_confirm"),
                  .run = [act = acts.end, version = end.version] { act(version); },
                  .danger = true,
                  .enabled = running || (shown && end.can_end && !asksHere),
                  .busy = running};
  return sheet;
}

void AddTrash(std::vector<kit::Item>& items, const std::vector<urnet::SidecarMailTrashedLogin>& logins, bool open,
              bool working, const TrashActs& acts) {
  if (logins.empty()) return;
  std::vector<kit::Row> rows;
  rows.push_back(FoldRow("in-trash",
                         FactsLine({Loc("burner_in_trash"), CountText(static_cast<int64_t>(logins.size()))}), open,
                         acts.toggle));
  for (const urnet::SidecarMailTrashedLogin& login : logins) {
    if (!open) break;
    const hstring name = NameText(login.name);
    const hstring address = AddressText(login.address);
    rows.push_back({.key = "trash:" + login.key,
                    .title = name.empty() ? address : name,
                    .supporting = FactsLine({name.empty() ? hstring{} : address,
                                             Say("burner_login_trash_ends", InSentence(DayText(login.ends_millis)))}),
                    .end = kit::End::Act({.label = Loc("burner_put_back"),
                                          .run = [putBack = acts.putBack, key = login.key] { putBack(key); },
                                          .enabled = login.can_put_back && !working})});
  }
  items.push_back({.key = "trash", .part = kit::Group{std::move(rows)}});
}

}  // namespace urnw::sidecar::burner
