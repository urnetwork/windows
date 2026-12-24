// ST18: the devices this one pairs with while each keeps its own storage, and the
// number two of them compare.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Areas/Storage/Storage.h"

namespace urnw::sidecar::storage {
namespace {

using Controller = urnet::SidecarStoragePairingViewController;
using Snapshot = urnet::SidecarStoragePairingSnapshot;
using Device = urnet::SidecarStoragePairingRow;
using kit::hstring;

hstring DeviceName(const std::string& name) {
  return name.empty() ? Loc("remote_harnesses_unnamed") : NameText(name);
}

hstring GroupTitle(const Device& device) {
  if (device.group_id == urnet::SidecarPairingGroupWaiting) return Loc("bot_work_waiting");
  if (device.group_id == urnet::SidecarPairingGroupPaired) return Loc("storage_pair_paired");
  if (device.group_id == urnet::SidecarPairingGroupCandidate) return Loc("storage_pair_nearby");
  if (device.group_id == urnet::SidecarPairingGroupEnded) return Loc("storage_pair_ended");
  return {};
}

hstring StateWords(const Device& device) {
  if (device.ending_waits) return Loc("storage_pair_wait");
  if (device.state_id == "incoming") return Loc("storage_pair_asks");
  if (device.group_id == urnet::SidecarPairingGroupWaiting && device.action_id.empty()) {
    return Loc("storage_pair_wait");
  }
  if (device.receives_mail) return Loc("storage_pair_mail");
  return {};
}

hstring CannotPair(const std::string& reason) {
  if (reason == urnet::SidecarPairingReasonIndexer) return Loc("storage_pair_replaced");
  if (reason == urnet::SidecarPairingReasonHosted) return Say("storage_hosted_line");
  return Loc("storage_unread");
}

class StoragePairScreen final : public ListScreen<Controller, Snapshot, Device> {
 public:
  explicit StoragePairScreen(const ScreenContext& context)
      : ListScreen(context, Loc("storage_pair_title"), Loc("storage_unread"),
                   {.row = [this](const Device& device) { return RowOf(device); },
                    .group = [](const Device& device) { return device.group_id; },
                    .title = GroupTitle}) {
    // Burner's, where an indexer is set up: one storage in pairing's place
    page().SetMenu({{.label = Loc("storage_pair_choose"),
                     .run = [this] { this->context().follow(Section::Burner, {{"B10", ""}}); }}});
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openStoragePairingViewController(api);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    const std::string acting = snapshot ? snapshot->acting_key : std::string();
    const bool marks = acting != acting_;
    acting_ = acting;
    std::vector<kit::Item> head;
    if (snapshot) {
      // on the open number, where there is one
      if (!snapshot->number) AddActNotice(head, *snapshot);
      head.push_back({.key = "intro",
                      .part = kit::Note{snapshot->can_pair ? Loc("storage_pair_intro")
                                                           : CannotPair(snapshot->reason_id)}});
      if (snapshot->open) head.push_back({.key = "open", .part = kit::Note{Loc("storage_pair_open")}});
    }
    if (!snapshot || snapshot->can_pair) {
      head.push_back(ReadItem(snapshot, {.empty = std::wstring(Loc("storage_pair_none")),
                                         .failed = std::wstring(Loc("storage_unread"))}));
    }
    ShowList(snapshot, std::move(head));
    if (marks) list().Redraw();
    if (snapshot && snapshot->number) {
      ShowNumber(*snapshot, *snapshot->number);
      return;
    }
    CloseInner();
    // a number that is opened again is read again
    compared_ = nullptr;
    if (snapshot && snapshot->can_pair && !snapshot->open) {
      page().SetFoot({{.label = Loc("storage_pair_start"),
                       .run = [this] { Act([](const Controller& c) { c.openPairing(); }); },
                       .busy = snapshot->opening}});
    } else {
      page().SetFoot({});
    }
  }

 private:
  void AddActNotice(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    AddNotice(items, snapshot.notice_id, snapshot.notice_text,
              [this] { Act([](const Controller& c) { c.dismissNotice(); }); });
  }

  kit::Row RowOf(const Device& device) {
    const hstring name = DeviceName(device.device_name);
    const std::string key = device.key;
    kit::Row row{
        .key = key, .title = name, .supporting = FactsLine({StateWords(device), AgoText(device.since_millis)})};
    if (key == acting_) {
      row.end = kit::End::Busy(name);
    } else if (device.action_id == urnet::SidecarPairingActionOffer) {
      row.end = kit::End::Act({.label = Loc("storage_pair_act"),
                               .run = [this, key] { Act([key](const Controller& c) { c.offer(key); }); }});
    } else if (device.action_id == urnet::SidecarPairingActionCompare) {
      row.end = kit::End::Act({.label = Loc("storage_pair_compare"),
                               .run = [this, key] { Act([key](const Controller& c) { c.compare(key); }); }});
    } else if (device.action_id == urnet::SidecarPairingActionUnpair) {
      row.end = kit::End::Act({.label = Loc("storage_pair_unpair"),
                               .run = [this, key, name] { AskUnpair(key, name); },
                               .danger = true});
    }
    return row;
  }

  void AskUnpair(const std::string& key, const hstring& name) {
    Ask({.title = Say("storage_pair_unpair_title", InSentence(name)),
         .text = Loc("storage_pair_unpair_body"),
         .action = {.label = Loc("storage_pair_unpair"),
                    // a pairing that ended by itself meanwhile takes no act: the
                    // controller knows the key no more
                    .run = [this, key] { Act([key](const Controller& c) { c.unpair(key); }); },
                    .danger = true}});
  }

  // The number both devices show. Only the person can say that they are the same, and only
  // once the whole of it was in view; that they aren't, at once.
  void ShowNumber(const Snapshot& snapshot, const urnet::SidecarStoragePairingNumber& number) {
    const bool confirming = snapshot.acting_key == number.key;
    if (!compared_ || comparedKey_ != number.key) {
      comparedKey_ = number.key;
      compared_ =
          settings::AskedPage::Make([this](std::vector<kit::Action> foot) { inner().SetFoot(std::move(foot)); });
    }
    OpenInner(number.key, Loc("storage_pair_compare"), [this] { Act([](const Controller& c) { c.closeNumber(); }); },
              compared_->root());
    std::vector<kit::Item> items;
    AddActNotice(items, snapshot);
    items.push_back(
        {.key = "check", .part = kit::Note{Say("storage_pair_check", InSentence(DeviceName(number.device_name)))}});
    items.push_back(
        {.key = "number", .part = kit::Words{winrt::to_hstring(number.number_text), kit::WordsUse::Code}});
    const auto confirm = [this, version = number.version](bool matches) {
      return [this, version, matches] {
        Act([version, matches](const Controller& c) { c.confirm(version, matches); });
      };
    };
    compared_->Show(std::move(items), {.request = AskedBy(number, {"version"})},
                    {{.label = Loc("storage_pair_match"), .run = confirm(true), .busy = confirming, .agrees = true},
                     {.label = Loc("storage_pair_mismatch"), .run = confirm(false), .enabled = !confirming}});
  }

  std::string acting_;
  // of the number that is compared
  std::string comparedKey_;
  std::shared_ptr<settings::AskedPage> compared_;
};

// ---- previews ------------------------------------------------------------------

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.can_pair = true;
  urnet::SidecarStoragePairingRowList rows;
  const auto add = [&rows](const char* row, const char* group, const char* name, const char* state,
                           const char* action) -> Device& {
    Device device;
    device.key = row;
    device.group_id = group;
    device.device_name = name;
    device.state_id = state;
    device.action_id = action;
    device.since_millis = 1'766'000'000'000;
    rows.push_back(device);
    return rows.back();
  };
  add("1", urnet::SidecarPairingGroupWaiting, "sam-phone", "incoming", urnet::SidecarPairingActionCompare);
  add("2", urnet::SidecarPairingGroupWaiting, "studio", "offered", "");
  add("3", urnet::SidecarPairingGroupPaired, "nas", "paired", urnet::SidecarPairingActionUnpair).receives_mail = true;
  add("4", urnet::SidecarPairingGroupPaired, "", "paired", urnet::SidecarPairingActionUnpair);
  add("5", urnet::SidecarPairingGroupCandidate, "travel-laptop-with-a-long-name-from-the-office", "",
      urnet::SidecarPairingActionOffer);
  SampleRows(snapshot.list, snapshot.rows, std::move(rows));
  return snapshot;
}

void AddSamples(Areas& areas) {
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account, .detail = MakesSample<StoragePairScreen>(sample)});
  };
  add("pair", Sample());
  Snapshot number = Sample();
  number.number = urnet::SidecarStoragePairingNumber{};
  number.number->version = 4;
  number.number->key = "1";
  number.number->device_name = "sam-phone";
  number.number->number_text = "04271 55830 19962 70418\n88105 32764 90031 45527\n61390 07745 22816 53904";
  add("pair-number", number);
  Snapshot none;
  none.read = SampleRead("empty");
  none.can_pair = true;
  add("pair-none", none);
  Snapshot off;
  off.read = SampleRead("empty");
  off.reason_id = urnet::SidecarPairingReasonIndexer;
  add("pair-replaced", off);
}

}  // namespace

void AddPairedDevices(Areas& areas) {
  areas.AddScreen("ST18", MakesScreen<StoragePairScreen>());
  AddSamples(areas);
}

}  // namespace urnw::sidecar::storage
