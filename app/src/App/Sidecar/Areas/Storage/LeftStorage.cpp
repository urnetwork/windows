// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Storage/LeftStorage.h"

#include <utility>

#include "Sidecar/Areas/Storage/Storage.h"

namespace urnw::sidecar::storage {
namespace {

using kit::hstring;

bool IsOldDevices(const KeptStorage& storage) { return storage.reason_id == urnet::SidecarKeptStorageStartOver; }

hstring TitleOf(const KeptStorage& storage) {
  // the newer of the two, so to its person it is no old device's
  if (storage.set_aside) return Loc("storage_aside_row");
  return IsOldDevices(storage) ? Loc("storage_old_row") : Loc("storage_left_row");
}

// Why the last try to delete it changed nothing.
hstring ErrorWords(const std::string& id) {
  if (id.empty()) return {};
  if (id == urnet::SidecarKeptStorageShared) return Loc("storage_kept_shared");
  if (id == urnet::SidecarKeptStorageUnread) return Loc("storage_kept_unread");
  return Loc("storage_act_refused");
}

kit::Row RowOf(const KeptStorage& storage, const LeftStorageActs& acts) {
  kit::Row row{.key = storage.key,
               .title = TitleOf(storage),
               // another person's says when it was used last, the others when this device left them
               .supporting = FactsLine({storage.last_used_at_millis != 0
                                            ? Say("sessions_last_used", InSentence(DayText(storage.last_used_at_millis)))
                                        : storage.kept_at_millis != 0 ? DayText(storage.kept_at_millis)
                                                                      : hstring{},
                                        0 < storage.byte_count ? SizeText(storage.byte_count) : hstring{},
                                        ErrorWords(storage.error_id)})};
  if (storage.deleting) {
    row.end = kit::End::Busy(Loc("delete"));
    return row;
  }
  std::vector<kit::Action> actions;
  if (storage.can_use && !storage.old_sidecar_id.empty()) {
    actions.push_back({.label = Loc("storage_use"), .run = [use = acts.use, id = storage.old_sidecar_id] { use(id); }});
  }
  if (storage.can_delete) {
    actions.push_back({.label = Loc("delete"), .run = [ask = acts.ask, storage] { ask(storage); }, .danger = true});
  }
  if (actions.size() == 1) {
    row.end = kit::End::Act(std::move(actions.front()));
  } else if (!actions.empty()) {
    row.end = kit::End::Menu(std::move(actions));
  }
  return row;
}

}  // namespace

void AddLeftStorage(std::vector<kit::Item>& items, const std::optional<KeptSnapshot>& kept,
                    const LeftStorageActs& acts) {
  if (!kept || ValuesOf(kept->rows).empty()) return;
  // another person's stand on a card of their own, so that what is said of them is of no
  // other row
  std::vector<kit::Row> own;
  std::vector<kit::Row> theirs;
  bool startedOver = false;
  for (const KeptStorage& storage : ValuesOf(kept->rows)) {
    const bool another = storage.reason_id == urnet::SidecarKeptStorageLeftSignedIn;
    startedOver = startedOver || (IsOldDevices(storage) && !storage.set_aside && storage.can_delete);
    (another ? theirs : own).push_back(RowOf(storage, acts));
  }
  items.push_back({.key = kLeftStorage, .part = kit::SectionTitle{Loc("storage_on_this_device")}});
  if (!own.empty()) items.push_back({.key = "left", .part = kit::Group{std::move(own)}});
  // why there are two storages here; it says that the old one can be deleted
  if (startedOver) items.push_back({.key = "left-own", .part = kit::Note{Loc("storage_start_own")}});
  if (theirs.empty()) return;
  items.push_back({.key = "left-theirs", .part = kit::Group{std::move(theirs)}});
  items.push_back({.key = "left-person", .part = kit::Note{Loc("storage_left_person")}});
}

kit::Question LeftStorageQuestion(const KeptStorage& storage, std::function<void()> deletes) {
  hstring text = IsOldDevices(storage) ? Loc("storage_old_delete_body") : Loc("storage_left_delete_body");
  if (storage.set_aside) text = Say("storage_aside_delete_body", InSentence(DayText(storage.kept_at_millis)));
  if (storage.can_use) {
    text = text + L"\n\n" + (storage.set_aside ? Loc("storage_aside_delete_final") : Loc("storage_old_delete_final"));
  }
  return {.title = Loc("storage_left_delete_title"),
          .text = text,
          .action = {.label = Loc("delete"), .run = std::move(deletes), .danger = true}};
}

KeptSnapshot SampleLeftStorage() {
  const auto sample = [](const char* id, const char* reason, int64_t byteCount) {
    KeptStorage storage;
    storage.key = id;
    storage.reason_id = reason;
    storage.byte_count = byteCount;
    storage.can_delete = storage.reason_id != urnet::SidecarKeptStorageLeftSignedIn;
    (storage.can_delete ? storage.kept_at_millis : storage.last_used_at_millis) = 1'766'000'000'000;
    return storage;
  };
  KeptSnapshot kept;
  kept.rows = urnet::SidecarKeptStorageRowList{sample("a", urnet::SidecarKeptStorageStartOver, 3'400'000'000),
                                               sample("b", urnet::SidecarKeptStorageStartOver, 210'000'000),
                                               sample("c", urnet::SidecarKeptStorageSignOut, 0),
                                               sample("d", urnet::SidecarKeptStorageLeftSignedIn, 120'000'000)};
  for (const size_t mine : {size_t{0}, size_t{1}}) {
    kept.rows->at(mine).can_use = true;
    kept.rows->at(mine).old_sidecar_id = "0190a1f2-88f1-7a4f-9d10-2f6c1b7e0004";
  }
  kept.rows->at(1).set_aside = true;
  kept.rows->at(2).error_id = urnet::SidecarKeptStorageUnread;
  return kept;
}

}  // namespace urnw::sidecar::storage
