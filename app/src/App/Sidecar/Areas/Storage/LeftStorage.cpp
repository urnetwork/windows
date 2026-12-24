// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Storage/LeftStorage.h"

#include <utility>

#include "Sidecar/Areas/Storage/Storage.h"

namespace urnw::sidecar::storage {
namespace {

using kit::hstring;

bool IsOldDevices(const KeptStorage& storage) { return storage.reason_id == urnet::SidecarKeptStorageStartOver; }

kit::Row RowOf(const KeptStorage& storage, const std::function<void(const KeptStorage& storage)>& ask) {
  kit::Row row{.key = storage.key,
               .title = IsOldDevices(storage) ? Loc("storage_old_row") : Loc("storage_left_row"),
               // another person's says when it was used last, the others when this device left them
               .supporting = FactsLine({storage.last_used_at_millis != 0
                                            ? Say("sessions_last_used", InSentence(DayText(storage.last_used_at_millis)))
                                            : DayText(storage.kept_at_millis),
                                        0 < storage.byte_count ? SizeText(storage.byte_count) : hstring{},
                                        storage.error_id.empty() ? hstring{} : Loc("storage_act_refused")})};
  if (storage.deleting) {
    row.end = kit::End::Busy(Loc("delete"));
  } else if (storage.can_delete) {
    row.end = kit::End::Act({.label = Loc("delete"), .run = [ask, storage] { ask(storage); }, .danger = true});
  }
  return row;
}

}  // namespace

void AddLeftStorage(std::vector<kit::Item>& items, const std::optional<KeptSnapshot>& kept,
                    const std::function<void(const KeptStorage& storage)>& ask) {
  if (!kept || ValuesOf(kept->rows).empty()) return;
  // another person's stand on a card of their own, so that what is said of them is of no
  // other row
  std::vector<kit::Row> own;
  std::vector<kit::Row> theirs;
  bool startedOver = false;
  for (const KeptStorage& storage : ValuesOf(kept->rows)) {
    const bool another = storage.reason_id == urnet::SidecarKeptStorageLeftSignedIn;
    startedOver = startedOver || (IsOldDevices(storage) && storage.can_delete);
    (another ? theirs : own).push_back(RowOf(storage, ask));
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
  if (storage.can_use) text = text + L"\n\n" + Loc("storage_old_delete_final");
  return {.title = Loc("storage_left_delete_title"),
          .text = text,
          .action = {.label = Loc("delete"), .run = std::move(deletes), .danger = true}};
}

KeptSnapshot SampleLeftStorage() {
  const auto sample = [](const char* key, const char* reason, int64_t byteCount) {
    KeptStorage storage;
    storage.key = key;
    storage.reason_id = reason;
    storage.byte_count = byteCount;
    storage.can_delete = storage.reason_id != urnet::SidecarKeptStorageLeftSignedIn;
    (storage.can_delete ? storage.kept_at_millis : storage.last_used_at_millis) = 1'766'000'000'000;
    return storage;
  };
  KeptSnapshot kept;
  kept.rows = urnet::SidecarKeptStorageRowList{sample("a", urnet::SidecarKeptStorageStartOver, 3'400'000'000),
                                               sample("b", urnet::SidecarKeptStorageSignOut, 0),
                                               sample("c", urnet::SidecarKeptStorageLeftSignedIn, 120'000'000)};
  // as the core has it: nothing removes one old device yet
  kept.rows->at(0).can_delete = false;
  kept.rows->at(0).can_use = true;
  kept.rows->at(1).error_id = "refused";
  return kept;
}

}  // namespace urnw::sidecar::storage
