// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Storage/StorageEnclave.h"

#include <utility>

#include "Sidecar/Areas/Compute/CloudWords.h"
#include "Sidecar/Areas/Storage/Storage.h"
#include "Sidecar/Core/StorageEnclaveWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::storage {
namespace {

using kit::hstring;

// the pure table goes by the sdk's own ids
static_assert(!StorageEnclaveLineOf(urnet::SidecarStorageEnclaveNone).key);
static_assert(StorageEnclaveLineOf(urnet::SidecarStorageEnclaveLocked).key);
static_assert(StorageEnclaveLineOf(urnet::SidecarStorageEnclaveLockedElsewhere).names == EnclaveNames::Nothing);
static_assert(StorageEnclaveLineOf(urnet::SidecarStorageEnclaveOpening).key);
static_assert(StorageEnclaveLineOf(urnet::SidecarStorageEnclaveReady).key);
static_assert(StorageEnclaveLineOf(urnet::SidecarStorageEnclaveSilent).key);
static_assert(StorageEnclaveLineOf(urnet::SidecarStorageEnclaveEnding).names == EnclaveNames::CloudAndDay);
static_assert(StorageEnclaveLineOf(urnet::SidecarStorageEnclaveMoveOut).key == kStorageEnclaveMoveOut);
static_assert(StorageEnclaveLineOf(urnet::SidecarStorageEnclaveEnded).names == EnclaveNames::CloudAndDay);
static_assert(StorageEnclaveErrorKey(urnet::SidecarStorageEnclaveErrorOlder));
static_assert(StorageEnclaveErrorKey(urnet::SidecarStorageEnclaveErrorOther));
static_assert(StorageEnclaveErrorKey(urnet::SidecarStorageEnclaveErrorSigner));
static_assert(StorageEnclaveErrorKey(urnet::SidecarStorageEnclaveErrorMoved));
static_assert(StorageEnclaveErrorKey(urnet::SidecarStorageEnclaveErrorDone));
static_assert(StorageEnclaveErrorKey(urnet::SidecarStorageEnclaveErrorLate));
static_assert(StorageEnclaveErrorKey(urnet::SidecarStorageEnclaveErrorOtherHolder));
static_assert(StorageEnclaveErrorKey(urnet::SidecarCloudErrorEvidence));

// "" where the sentence needs a cloud or a day that this device doesn't know.
hstring LineWords(const StorageEnclaveLine& line, const EnclaveSnapshot& now) {
  if (line.names == EnclaveNames::Nothing) return Loc(line.key);
  if (now.cloud_id.empty() || (line.names == EnclaveNames::CloudAndDay && now.ends_at_millis == 0)) return {};
  const std::wstring cloud = InSentence(compute::CloudName(now.cloud_id));
  if (line.names == EnclaveNames::Cloud) return Say(line.key, cloud);
  return Say(line.key, cloud, InSentence(DayText(now.ends_at_millis)));
}

// What was said with the error is never shown.
hstring ErrorWords(const EnclaveSnapshot& now) {
  if (now.error_id.empty()) return {};
  // while the question is open it says more than this would
  if (now.other_holder && now.error_id == urnet::SidecarStorageEnclaveErrorOtherHolder) return {};
  if (const char* const key = StorageEnclaveErrorKey(now.error_id)) return Loc(key);
  return compute::CloudErrorWords(now.error_id, {}, now.cloud_id);
}

kit::Action MoveAction(const EnclaveActs& acts) { return {.label = Loc("storage_move_title"), .run = acts.move}; }

}  // namespace

EnclaveController OpenEnclave(const urnet::Sidecar& sidecar, const urnet::Api& api) {
  return sidecar.openStorageEnclaveViewController(api);
}

EnclaveActs EnclaveActsOf(EnclaveHolder* holder, std::function<void()> move,
                          std::function<void(const std::string& key)> machine) {
  const auto act = [holder](std::function<void(const EnclaveController&)> run) -> std::function<void()> {
    return [holder, run = std::move(run)] {
      if (holder) holder->Act(run);
    };
  };
  return {.unlock = act([](const EnclaveController& c) { c.unlock(); }),
          .signIn = act([](const EnclaveController& c) { c.signIn(); }),
          .cancelSignIn = act([](const EnclaveController& c) { c.cancelSignIn(); }),
          .move = std::move(move),
          .machine = std::move(machine)};
}

void AddEnclave(std::vector<kit::Item>& items, const EnclaveSnapshot* now, const EnclaveActs& acts) {
  if (!now) return;
  const StorageEnclaveLine line = StorageEnclaveLineOf(now->state_id);
  if (!line.key) return;
  const hstring words = LineWords(line, *now);
  if (words.empty()) return;
  const bool paged = now->sign_in_page_id != urnet::SidecarSignInPageNone;

  std::vector<kit::Action> actions;
  if (paged) {
    actions.push_back({.label = Loc("cancel"), .run = acts.cancelSignIn});
  } else if (now->needs_sign_in) {
    actions.push_back({.label = Say("enclave_reopen_sign_in", InSentence(compute::CloudName(now->cloud_id))),
                       .run = acts.signIn});
  } else if (acts.unlock && (now->can_unlock || now->is_unlocking)) {
    const bool updates = now->state_id == urnet::SidecarStorageEnclaveEnding;
    actions.push_back({.label = Loc(updates ? "enclave_reopen_update" : "enclave_reopen_unlock"),
                       .run = acts.unlock,
                       .enabled = now->can_unlock && !now->is_unlocking,
                       .busy = now->is_unlocking});
  }
  if (acts.move && now->state_id == urnet::SidecarStorageEnclaveMoveOut) actions.push_back(MoveAction(acts));
  if (!now->machine_key.empty()) {
    actions.push_back({.label = Loc("cloud_machines_title"),
                       .run = [open = acts.machine, key = now->machine_key] { open(key); },
                       .plain = true});
  }

  if (now->state_id == urnet::SidecarStorageEnclaveOpening) {
    // it goes on by itself
    items.push_back({.key = "enclave",
                     .part = kit::Group{{{.key = "enclave",
                                          .title = words,
                                          .whole = true,
                                          .end = kit::End::Busy(Loc("cloud_state_starting")),
                                          .says = words}}}});
    if (!actions.empty()) items.push_back({.key = "enclave-acts", .part = kit::Actions{std::move(actions)}});
  } else {
    items.push_back({.key = "enclave", .part = kit::Attention{.title = words, .actions = std::move(actions)}});
  }
  if (paged) {
    const bool opened = now->sign_in_page_id != urnet::SidecarSignInPageNotOpened;
    AddSaid(items, "enclave-sign-in", Loc(opened ? "sign_in_finish_in_browser" : "cloud_error_no_browser"),
            kit::Tone::Neutral);
  }
  if (const hstring error = ErrorWords(*now); !error.empty()) {
    AddSaid(items, "enclave-error", error, kit::Tone::Danger);
  }
  // the storage is lost with that day, so this stands under whatever else is said of it
  if (now->also_move_out) {
    kit::Attention moves{.title = LineWords(StorageEnclaveLineOf(urnet::SidecarStorageEnclaveMoveOut), *now)};
    if (moves.title.empty()) return;
    if (acts.move) moves.actions.push_back(MoveAction(acts));
    items.push_back({.key = "enclave-move-out", .part = std::move(moves)});
  }
}

bool AskOtherHolder(SheetSlot& slot, std::string& asked, const kit::FrameworkElement& over,
                    const ScreenContext& context, const std::optional<urnet::SidecarStorageOtherHolder>& holder,
                    bool busy, std::function<void(const std::string& key)> confirm, std::function<void()> keep) {
  if (!holder) {
    if (!std::exchange(asked, {}).empty()) slot.Close();
    return false;
  }
  // another device is another question
  if (asked != holder->key) {
    slot.Close();
    asked = holder->key;
  }
  const std::wstring name = holder->name.empty()
                                ? InSentence(Say("storage_other_holder_unnamed", InSentence(holder->short_id)))
                                : InSentence(holder->name);
  SheetParts parts{.title = Say("storage_other_holder_title", name)};
  parts.items.push_back(
      {.key = "body",
       .part = kit::Words{holder->since_millis == 0
                              ? Say("storage_other_holder_body_undated", name)
                              : Say("storage_other_holder_body", name, InSentence(DayText(holder->since_millis)))}});
  parts.items.push_back({.key = "loss", .part = kit::Words{Loc("storage_other_holder_loss")}});
  // Keep has the focus: the sheet holds what agrees until it was read
  parts.action = {.label = Loc("storage_other_holder_confirm"),
                  .run = [confirm = std::move(confirm), key = holder->key] { confirm(key); },
                  .danger = true,
                  .enabled = !busy,
                  .busy = busy,
                  .agrees = true};
  parts.asked = holder->key;
  parts.leave = Loc("storage_other_holder_keep");
  parts.canLeave = !busy;
  slot.Show(over, context, std::move(parts), std::move(keep));
  return true;
}

void EnclaveHolderAsk::Draw(const kit::FrameworkElement& over, const ScreenContext& context, const EnclaveSnapshot* now,
                            EnclaveHolder* holder) {
  const std::optional<urnet::SidecarStorageOtherHolder> other =
      now ? now->other_holder : std::optional<urnet::SidecarStorageOtherHolder>{};
  AskOtherHolder(
      slot, asked, over, context, other, false,
      [holder](const std::string& key) {
        if (holder) holder->Act([key](const EnclaveController& c) { c.confirmHolderLost(key); });
      },
      [holder] {
        if (holder) holder->Act([](const EnclaveController& c) { c.cancelHolderLost(); });
      });
}

EnclaveSnapshot SampleEnclave(const char* stateId) {
  EnclaveSnapshot now;
  now.version = 1;
  now.state_id = stateId;
  now.cloud_id = urnet::SidecarCloudAmazon;
  now.machine_key = "sample";
  now.ends_at_millis = 1'768'000'000'000;
  const std::string state = stateId;
  now.can_unlock = state == urnet::SidecarStorageEnclaveLocked || state == urnet::SidecarStorageEnclaveReady ||
                   state == urnet::SidecarStorageEnclaveSilent || state == urnet::SidecarStorageEnclaveEnding;
  return now;
}

}  // namespace urnw::sidecar::storage
