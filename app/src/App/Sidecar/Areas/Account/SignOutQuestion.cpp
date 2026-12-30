// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/SignOutQuestion.h"

#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/InboxKeys.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::account {
namespace {

using kit::hstring;
using pages::Loc;
using Snapshot = urnet::SidecarSignOutSnapshot;

hstring CountOf(const char* key, int64_t count) { return count <= 0 ? hstring{} : SayCount(key, count, count); }

// One paragraph each, less the empty ones. A yes is given to all of them.
void AddLines(SheetParts& parts, std::initializer_list<hstring> lines) {
  for (const hstring& line : lines) {
    if (line.empty()) continue;
    parts.items.push_back(WordsItem("line-" + std::to_string(parts.items.size()), line));
    parts.asked += winrt::to_string(line) + "\n";
  }
}

void AddLinks(SheetParts& parts, std::vector<kit::Action> links) {
  for (kit::Action& link : links) link.plain = true;
  if (!links.empty()) parts.items.push_back({.key = "links", .part = kit::Actions{.actions = std::move(links)}});
}

// "nas · sam-phone · 1 more device"
std::wstring Others(const Snapshot& now) {
  std::vector<hstring> others;
  for (const std::string& name : ValuesOf(now.other_names)) others.push_back(NameText(name));
  others.push_back(CountOf("sign_out_storage_more_devices", now.more_device_count));
  others.push_back(CountOf("sign_out_storage_more_people", now.more_person_count));
  return InSentence(FactsLine(others));
}

hstring WhereItStays(const Snapshot& now) {
  if (!now.where) return {};
  if (now.where->id == urnet::SidecarStorageWhereHosted) return Loc("sign_out_storage_hosted");
  if (now.where->holder_name.empty()) return {};
  return Say("sign_out_storage_elsewhere", InSentence(now.where->holder_name));
}

// What the deletion takes. Of a computer that was removed from its network the word is its
// own records', or our servers' alone, which may be wrong.
hstring WhoseStorage(const Snapshot& now) {
  if (!now.removed) return Loc("sign_out_storage_own");
  return Loc(now.removed_by_servers ? "sign_out_storage_removed_servers" : "sign_out_storage_removed");
}

// "Sign out?", with what goes. On the person's only device the recovery code comes first,
// and signing out stands over it.
void AddAsk(SheetParts& parts, const Snapshot& now, const SignOutActs& acts) {
  AddLines(parts, {now.last_device ? Loc("sign_out_last_device") : Loc("sign_out_device_leaves"),
                   CountOf("sign_out_unsaved", now.unsaved_session_count),
                   now.unsaved_id == urnet::SidecarSignOutUnsavedUnknown || 0 < now.unread_session_count
                       ? Loc("sign_out_unsaved_unknown")
                       : hstring{},
                   CountOf("sign_out_unsaved_changes", now.unsaved_change_count),
                   // also beside a count: there may be more
                   now.changes_unread ? Loc("sign_out_unsaved_changes_unknown") : hstring{},
                   WhereItStays(now)});
  // what nobody could open any more. The yes of the page stands for these too
  if (now.losses_unread) AddLines(parts, {Loc("sign_out_lost_unread")});
  AddInboxKeysLosses(parts.items, now.lost_inboxes, Loc("other_device_lose"));
  for (const auto& loss : ValuesOf(now.lost_inboxes)) {
    parts.asked += winrt::to_string(InboxKeysName(loss.kind_id, loss.name)) + "\n" +
                   winrt::to_string(InboxKeysText(loss.kind_id, loss.keys_id)) + "\n";
  }
  // what no other device has: saved first, or let go with a yes
  std::vector<kit::Action> links;
  if (acts.unsavedWork && (0 < now.unsaved_session_count || 0 < now.unread_session_count)) {
    links.push_back({.label = Loc("kept_title"), .run = acts.unsavedWork});
  }
  kit::Action signOut{.label = Loc("sign_out"), .run = acts.signOut, .danger = true, .agrees = true};
  if (!now.last_device || !acts.recoveryCode) {
    AddLinks(parts, std::move(links));
    parts.action = std::move(signOut);
    return;
  }
  // under all the lines, so whoever comes to it has passed them
  signOut.agrees = false;
  links.push_back(std::move(signOut));
  AddLinks(parts, std::move(links));
  parts.asked.clear();
  parts.action = {.label = Loc("recovery_code_create"), .run = acts.recoveryCode};
}

// It didn't go through, or can't now.
void AddFailed(SheetParts& parts, const Snapshot& now, const SignOutActs& acts) {
  const std::string& error = now.error_id;
  kit::Action leave{.label = Loc("sign_out_leave"), .run = acts.leave};
  if (error == urnet::SidecarSignOutOffline) {
    AddLines(parts, {Loc("sign_out_offline")});
  } else if (error == urnet::SidecarSignOutLocked) {
    AddLines(parts, {Loc("sign_out_unlock_first"), Loc("sign_out_device_stays"), Loc("sign_out_found_again")});
  } else if (error == urnet::SidecarSignOutNotHere) {
    // the person's own ur runs the services: this computer stays in its network with it
    AddLines(parts, {Say("sign_out_own_ur", InSentence("ur logout"))});
  } else if (error == urnet::SidecarSignOutNotOpen || error == urnet::SidecarSignOutStartOver) {
    AddLines(parts, {Loc("sign_out_device_stays"), Loc("sign_out_found_again")});
  } else {
    // the services don't answer, so nobody can say what stays, or the sign-out failed
    AddLines(parts, {error == urnet::SidecarSignOutNoAnswer ? Loc("sign_out_no_answer") : Loc("sign_out_failed")});
    AddLinks(parts, {std::move(leave)});
    leave = {.label = Loc("try_again"), .run = acts.tryAgain};
  }
  parts.action = std::move(leave);
}

}  // namespace

SheetParts SignOutSheet(const Snapshot& now, const SignOutActs& acts) {
  const std::string& step = now.step_id;
  SheetParts parts{.title = Loc("sign_out_title")};
  if (step == urnet::SidecarSignOutStepAsk) {
    AddAsk(parts, now, acts);
  } else if (step == urnet::SidecarSignOutStepStorage) {
    parts.title = Loc("sign_out_storage_title");
    AddLines(parts, {WhoseStorage(now),
                     FactsLine({CountOf("sign_out_storage_folders", now.folder_count),
                                CountOf("sign_out_storage_mailboxes", now.mailbox_count),
                                CountOf("sign_out_storage_vaults", now.vault_count),
                                0 < now.byte_count ? SizeText(now.byte_count) : hstring{}})});
    if (now.removed) {
      if (const std::wstring others = Others(now); !others.empty()) {
        AddLines(parts, {Say("sign_out_storage_removed_others", others)});
      }
      if (acts.storage) AddLinks(parts, {{.label = Loc("storage_export"), .run = acts.storage}});
    }
    parts.action = {.label = Loc("sign_out_storage_delete"), .run = acts.deleteStorage, .danger = true, .agrees = true};
  } else if (step == urnet::SidecarSignOutStepShared) {
    AddLines(parts, {Say("sign_out_storage_shared", Others(now)), Loc("sign_out_storage_shared_reach")});
    if (acts.devices) AddLinks(parts, {{.label = Loc("devices"), .run = acts.devices}});
    parts.action = {.label = Loc("sign_out_leave"), .run = acts.leave};
  } else if (step == urnet::SidecarSignOutStepMoving) {
    AddLines(parts, {Loc("sign_out_storage_moving"), Loc("sign_out_found_again")});
    parts.action = {.label = Loc("sign_out_leave"), .run = acts.leave};
  } else if (step == urnet::SidecarSignOutStepUnreadable) {
    AddLines(parts, {Loc("sign_out_storage_unreadable")});
    AddLinks(parts, {{.label = Loc("try_again"), .run = acts.tryAgain}});
    parts.action = {.label = Loc("sign_out_leave"), .run = acts.leaveStorage};
  } else if (step == urnet::SidecarSignOutStepFailed) {
    AddFailed(parts, now, acts);
  } else {
    // it finds out what goes, or the sign-out is on its way and can't be taken back
    const bool leaves = step == urnet::SidecarSignOutStepSigningOut;
    if (!leaves) parts.items.push_back({.key = "reading", .part = kit::Read{.skeletonRowCount = 1}});
    parts.action = {.label = Loc("sign_out"), .danger = true, .enabled = leaves, .busy = leaves};
    parts.canLeave = !leaves;
  }
  return parts;
}

// ---- to look at with no account ------------------------------------------------

namespace {

class SignOutPreview final : public Screen {
 public:
  SignOutPreview(const ScreenContext& context, const Snapshot& sample) : Screen(context, Loc("account")) {
    ShowsWithoutSidecar();
    const SignOutActs pages{
        .recoveryCode = [] {}, .devices = [] {}, .unsavedWork = [] {}, .storage = [] {}};
    sheet_.Show(root(), context, SignOutSheet(sample, pages), {});
  }

 private:
  SheetSlot sheet_;
};

Snapshot Sample(const char* step) {
  Snapshot now;
  now.step_id = step;
  now.unsaved_id = urnet::SidecarSignOutUnsavedKnown;
  return now;
}

Snapshot SampleFailed(const char* error) {
  Snapshot now = Sample(urnet::SidecarSignOutStepFailed);
  now.error_id = error;
  return now;
}

}  // namespace

void AddSignOutSamples(Areas& areas) {
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = [sample = std::move(sample)](const ScreenContext& context) {
                              return std::make_shared<SignOutPreview>(context, sample);
                            }});
  };
  Snapshot ask = Sample(urnet::SidecarSignOutStepAsk);
  ask.unsaved_session_count = 2;
  ask.unread_session_count = 1;
  ask.unsaved_change_count = 3;
  ask.changes_unread = true;
  ask.where = urnet::SidecarStorageWhere{};
  ask.where->id = urnet::SidecarStorageWhereIndexer;
  ask.where->holder_name = "nas";
  add("sign-out", ask);
  Snapshot loses = ask;
  loses.losses_unread = true;
  urnet::SidecarInboxKeysLoss inbox;
  inbox.kind_id = urnet::SidecarInboxKindAdmin;
  inbox.keys_id = urnet::SidecarInboxKeysUnhanded;
  loses.lost_inboxes = urnet::SidecarInboxKeysLossList{std::move(inbox)};
  add("sign-out-loses", std::move(loses));
  ask.last_device = true;
  ask.where->id = urnet::SidecarStorageWhereHosted;
  add("sign-out-last-device", std::move(ask));
  Snapshot storage = Sample(urnet::SidecarSignOutStepStorage);
  storage.folder_count = 12;
  storage.mailbox_count = 2;
  storage.vault_count = 1;
  storage.byte_count = 3'400'000'000;
  add("sign-out-storage", storage);
  storage.removed = true;
  storage.other_names = urnet::StringList{"nas", "sam-phone"};
  add("sign-out-storage-removed", storage);
  storage.removed_by_servers = true;
  add("sign-out-storage-removed-servers", std::move(storage));
  Snapshot shared = Sample(urnet::SidecarSignOutStepShared);
  shared.other_names = urnet::StringList{"nas", "sam-phone", "a-laptop-with-a-long-name-from-the-office"};
  shared.more_device_count = 1;
  shared.more_person_count = 2;
  add("sign-out-shared", std::move(shared));
  add("sign-out-unreadable", Sample(urnet::SidecarSignOutStepUnreadable));
  add("sign-out-offline", SampleFailed(urnet::SidecarSignOutOffline));
  add("sign-out-failed", SampleFailed("internal"));
  add("sign-out-own-ur", SampleFailed(urnet::SidecarSignOutNotHere));
  add("sign-out-no-answer", SampleFailed(urnet::SidecarSignOutNoAnswer));
  add("sign-out-leaving", Sample(urnet::SidecarSignOutStepSigningOut));
}

}  // namespace urnw::sidecar::account
