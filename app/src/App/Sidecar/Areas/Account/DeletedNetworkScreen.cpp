// The person's account, or a team they were in, was deleted, and this computer still has
// its data and keys: what is left, what goes with it that is saved nowhere else, and the
// erase. It stands in the sign-in page's place, and asks no second question: the page
// itself says what goes.
//
// No sidecar is there once the sign-in ended, so the page is given its controller's opener.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarDeletedNetworkViewController;
using Snapshot = urnet::SidecarDeletedNetworkSnapshot;
using kit::hstring;
using pages::Loc;

// Whose it was, where this computer knows.
hstring TitleWords(const std::string& kindId) {
  if (kindId == urnet::SidecarDeletedNetworkAccount) return Loc("deleted_network_account");
  if (kindId == urnet::SidecarDeletedNetworkTeam) return Loc("deleted_network_team");
  return Loc("deleted_network_either");
}

// What goes that is saved nowhere else. Where that couldn't be told it says so, never that
// there is nothing.
std::vector<hstring> UnsavedWords(const Snapshot& now) {
  if (now.unsaved_id == urnet::SidecarDeletedNetworkUnsavedReading) return {Loc("deleted_network_checking")};
  if (now.unsaved_id != urnet::SidecarDeletedNetworkUnsavedKnown) return {Loc("deleted_network_unchecked")};
  std::vector<hstring> lines;
  if (0 < now.unsaved_session_count) {
    lines.push_back(SayCount("deleted_network_unsaved", now.unsaved_session_count, now.unsaved_session_count));
  }
  if (0 < now.unread_session_count) {
    lines.push_back(SayCount("deleted_network_unread", now.unread_session_count, now.unread_session_count));
  }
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

class DeletedNetworkScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit DeletedNetworkScreen(const ScreenContext& context) : ControllerScreen(context, Loc("app_name")) {
    ShowsWithoutSidecar();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (!snapshot || snapshot->state_id == urnet::SidecarDeletedNetworkNone) {
      // nothing to say: the sign-in page is what shows
      page().SetFoot({});
      Show({});
      return;
    }
    SetTitle(snapshot->network_name.empty() ? Loc("app_name") : NameText(snapshot->network_name));
    std::vector<kit::Item> items;
    items.push_back({.key = "title", .part = kit::Words{TitleWords(snapshot->kind_id), kit::WordsUse::Heading}});
    int at = 0;
    for (const hstring& line : LinesOf(*snapshot)) {
      items.push_back({.key = "line-" + std::to_string(at++), .part = kit::Words{line}});
    }
    Show(std::move(items));
    page().SetFoot(FootOf(*snapshot));
  }

 private:
  std::vector<kit::Action> FootOf(const Snapshot& now) {
    // the press means the network that the person read about, whichever stands here by then
    const auto dismiss = [this, key = now.key] { Act([key](const Controller& c) { c.dismiss(key); }); };
    if (now.state_id == urnet::SidecarDeletedNetworkErasing) return {};
    if (now.state_id == urnet::SidecarDeletedNetworkErased) return {{.label = Loc("done"), .run = dismiss}};
    if (now.state_id == urnet::SidecarDeletedNetworkWaits) {
      return {{.label = Loc("not_now"), .run = dismiss, .plain = true}};
    }
    const bool again = now.state_id == urnet::SidecarDeletedNetworkFailed;
    return {{.label = again ? Loc("try_again") : Loc("deleted_network_erase"),
             .run = [this, key = now.key] { Act([key](const Controller& c) { c.erase(key); }); },
             .danger = true,
             .enabled = now.can_erase},
            {.label = Loc("not_now"), .run = dismiss}};
  }
};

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

// TODO(windows-missing): the page over the sign-in page, once the sdk opens its controller
// for a computer where nobody is signed in.
void AddDeletedNetwork(Areas& areas) {
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name,
                     {.section = Section::Account, .detail = MakesSample<DeletedNetworkScreen>(std::move(sample))});
  };
  Snapshot offer = Sample(urnet::SidecarDeletedNetworkOffer);
  offer.unsaved_id = urnet::SidecarDeletedNetworkUnsavedKnown;
  offer.unsaved_session_count = 3;
  offer.unread_session_count = 1;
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
