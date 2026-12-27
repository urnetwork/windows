// The person's account, or a team they were in, was deleted, and this computer still has
// its data and keys: what is left, what goes with it that is saved nowhere else, and the
// erase. It stands in the sign-in page's place, and asks no second question: the page
// itself says what goes.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/DeletedNetworkScreen.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::account {
namespace {

using Snapshot = urnet::SidecarDeletedNetworkSnapshot;
using kit::hstring;
using pages::Loc;

// Whose it was, where this computer knows.
hstring TitleWords(const std::string& kindId) {
  if (kindId == urnet::SidecarDeletedNetworkAccount) return Loc("deleted_network_account");
  if (kindId == urnet::SidecarDeletedNetworkTeam) return Loc("deleted_network_team");
  return Loc("deleted_network_either");
}

// The changes made here that no storage has. Both may be said: there may be more than were
// counted.
void AddUnsavedChanges(std::vector<hstring>& lines, const Snapshot& now) {
  if (0 < now.unsaved_change_count) {
    lines.push_back(SayCount("deleted_network_unsaved_changes", now.unsaved_change_count, now.unsaved_change_count));
  }
  if (now.changes_unread) lines.push_back(Loc("deleted_network_unsaved_changes_unknown"));
}

// What goes that is saved nowhere else. Where that couldn't be told it says so, never that
// there is nothing.
std::vector<hstring> UnsavedWords(const Snapshot& now) {
  if (now.unsaved_id == urnet::SidecarDeletedNetworkUnsavedReading) return {Loc("deleted_network_checking")};
  std::vector<hstring> lines;
  if (now.unsaved_id != urnet::SidecarDeletedNetworkUnsavedKnown) {
    lines.push_back(Loc("deleted_network_unchecked"));
    AddUnsavedChanges(lines, now);
    return lines;
  }
  if (0 < now.unsaved_session_count) {
    lines.push_back(SayCount("deleted_network_unsaved", now.unsaved_session_count, now.unsaved_session_count));
  }
  if (0 < now.unread_session_count) {
    lines.push_back(SayCount("deleted_network_unread", now.unread_session_count, now.unread_session_count));
  }
  AddUnsavedChanges(lines, now);
  return lines;
}

std::vector<hstring> LinesOf(const Snapshot& now) {
  if (now.state_id == urnet::SidecarDeletedNetworkErasing) return {Loc("deleted_network_erasing")};
  if (now.state_id == urnet::SidecarDeletedNetworkFailed) return {Loc("deleted_network_failed")};
  if (now.state_id == urnet::SidecarDeletedNetworkWaits) return {Loc("deleted_network_waits")};
  if (now.state_id == urnet::SidecarDeletedNetworkErased) return {Loc("deleted_network_erased")};
  std::vector<hstring> lines{Loc("deleted_network_body")};
  for (hstring& line : UnsavedWords(now)) lines.push_back(std::move(line));
  return lines;
}

// ---- to look at with no account ------------------------------------------------

Snapshot Sample(const char* stateId) {
  Snapshot now;
  now.version = 1;
  now.state_id = stateId;
  now.kind_id = urnet::SidecarDeletedNetworkAccount;
  now.key = "1";
  now.network_name = "north-harbor";
  now.unsaved_id = urnet::SidecarDeletedNetworkUnsavedNone;
  return now;
}

}  // namespace

DeletedNetworkScreen::DeletedNetworkScreen(const ScreenContext& context, Acts acts)
    : Screen(context, Loc("app_name")), acts_(std::move(acts)) {
  ShowsWithoutSidecar();
}

void DeletedNetworkScreen::Draw(const Snapshot& now) {
  SetTitle(now.network_name.empty() ? Loc("app_name") : NameText(now.network_name));
  std::vector<kit::Item> items;
  items.push_back({.key = "title", .part = kit::Words{TitleWords(now.kind_id), kit::WordsUse::Heading}});
  int at = 0;
  for (const hstring& line : LinesOf(now)) {
    items.push_back({.key = "line-" + std::to_string(at++), .part = kit::Words{line}});
  }
  Show(std::move(items));
  page().SetFoot(FootOf(now));
}

std::vector<kit::Action> DeletedNetworkScreen::FootOf(const Snapshot& now) const {
  const auto with = [key = now.key](const std::function<void(const std::string&)>& act) {
    return [act, key] {
      if (act) act(key);
    };
  };
  if (now.state_id == urnet::SidecarDeletedNetworkErasing) return {};
  if (now.state_id == urnet::SidecarDeletedNetworkErased) {
    return {{.label = Loc("done"), .run = with(acts_.dismiss)}};
  }
  if (now.state_id == urnet::SidecarDeletedNetworkWaits) {
    return {{.label = Loc("not_now"), .run = with(acts_.dismiss), .plain = true}};
  }
  const bool again = now.state_id == urnet::SidecarDeletedNetworkFailed;
  return {{.label = again ? Loc("try_again") : Loc("deleted_network_erase"),
           .run = with(acts_.erase),
           .danger = true,
           .enabled = now.can_erase},
          {.label = Loc("not_now"), .run = with(acts_.dismiss)}};
}

void AddDeletedNetwork(Areas& areas) {
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name,
                     {.section = Section::Account, .detail = MakesSample<DeletedNetworkScreen>(std::move(sample))});
  };
  Snapshot offer = Sample(urnet::SidecarDeletedNetworkOffer);
  offer.unsaved_id = urnet::SidecarDeletedNetworkUnsavedKnown;
  offer.unsaved_session_count = 3;
  offer.unread_session_count = 1;
  offer.unsaved_change_count = 5;
  offer.can_erase = true;
  add("deleted-network", std::move(offer));
  Snapshot checking = Sample(urnet::SidecarDeletedNetworkOffer);
  checking.kind_id = urnet::SidecarDeletedNetworkTeam;
  checking.unsaved_id = urnet::SidecarDeletedNetworkUnsavedReading;
  add("deleted-network-checking", std::move(checking));
  Snapshot unknown = Sample(urnet::SidecarDeletedNetworkOffer);
  unknown.kind_id = urnet::SidecarDeletedNetworkEither;
  unknown.network_name.clear();
  unknown.unsaved_id = urnet::SidecarDeletedNetworkUnsavedUnknown;
  unknown.changes_unread = true;
  unknown.can_erase = true;
  add("deleted-network-unknown", std::move(unknown));
  add("deleted-network-erasing", Sample(urnet::SidecarDeletedNetworkErasing));
  Snapshot failed = Sample(urnet::SidecarDeletedNetworkFailed);
  failed.can_erase = true;
  add("deleted-network-failed", std::move(failed));
  add("deleted-network-waits", Sample(urnet::SidecarDeletedNetworkWaits));
  add("deleted-network-erased", Sample(urnet::SidecarDeletedNetworkErased));
}

}  // namespace urnw::sidecar::account
