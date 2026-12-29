// See StorageEnclave.h.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Storage/StorageEnclave.h"

#include <string>
#include <utility>

#include "Sidecar/Areas/Compute/CloudWords.h"
#include "Sidecar/Areas/Storage/Storage.h"
#include "Sidecar/Core/StorageEnclaveWords.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::storage {
namespace {

using kit::hstring;

static_assert(EnclaveLineWordsOf(urnet::SidecarStorageEnclaveLocked) != nullptr);
static_assert(EnclaveLineWordsOf(urnet::SidecarStorageEnclaveLockedElsewhere) != nullptr);
static_assert(EnclaveLineWordsOf(urnet::SidecarStorageEnclaveOpening) != nullptr);
static_assert(EnclaveLineWordsOf(urnet::SidecarStorageEnclaveReady) != nullptr);
static_assert(EnclaveLineWordsOf(urnet::SidecarStorageEnclaveSilent) != nullptr);
static_assert(EnclaveLineWordsOf(urnet::SidecarStorageEnclaveEnding) != nullptr);
static_assert(EnclaveLineWordsOf(urnet::SidecarStorageEnclaveMoveOut) != nullptr);
static_assert(EnclaveLineWordsOf(urnet::SidecarStorageEnclaveEnded) != nullptr);
static_assert(EnclaveErrorWordOf(urnet::SidecarStorageEnclaveErrorOlder) != nullptr);
static_assert(EnclaveErrorWordOf(urnet::SidecarStorageEnclaveErrorOther) != nullptr);
static_assert(EnclaveErrorWordOf(urnet::SidecarStorageEnclaveErrorSigner) != nullptr);
static_assert(EnclaveErrorWordOf(urnet::SidecarStorageEnclaveErrorMoved) != nullptr);
static_assert(EnclaveErrorWordOf(urnet::SidecarStorageEnclaveErrorDone) != nullptr);
static_assert(EnclaveErrorWordOf(urnet::SidecarStorageEnclaveErrorLate) != nullptr);
static_assert(EnclaveErrorWordOf(urnet::SidecarCloudErrorEvidence) != nullptr);

hstring Sentence(const std::string& stateId, const EnclaveSnapshot& now) {
  const EnclaveLineWords* const words = EnclaveLineWordsOf(stateId);
  if (!words) return {};
  if (words->names == EnclaveNames::Nothing) return Loc(words->word);
  if (now.cloud_id.empty()) return {};
  const std::wstring cloud = InSentence(compute::CloudName(now.cloud_id));
  if (words->names == EnclaveNames::Cloud) return Say(words->word, cloud);
  if (now.ends_at_millis == 0) return {};
  return Say(words->word, cloud, InSentence(DayText(now.ends_at_millis)));
}

// The app's own words, never those that came with it.
hstring ErrorWords(const EnclaveSnapshot& now) {
  if (const char* const word = EnclaveErrorWordOf(now.error_id)) return Loc(word);
  return compute::CloudErrorWords(now.error_id, {}, now.cloud_id);
}

// What stands under the state's sentence.
hstring Details(const EnclaveSnapshot& now) {
  hstring details;
  const auto add = [&details](const hstring& words) {
    if (!words.empty()) details = details.empty() ? words : details + L"\n" + words;
  };
  if (now.also_move_out) add(Sentence(urnet::SidecarStorageEnclaveMoveOut, now));
  if (!now.error_id.empty()) add(ErrorWords(now));
  if (!now.sign_in_page_id.empty()) add(Loc("sign_in_finish_in_browser"));
  return details;
}

void AddAct(std::vector<kit::Action>& actions, const EnclaveSnapshot& now, EnclaveActs& acts) {
  const auto run = [act = acts.act](auto call) -> std::function<void()> {
    return [act, call] {
      if (act) act(call);
    };
  };
  switch (EnclaveActOf({.stateId = now.state_id,
                        .canUnlock = now.can_unlock,
                        .isUnlocking = now.is_unlocking,
                        .needsSignIn = now.needs_sign_in,
                        .isSigningIn = !now.sign_in_page_id.empty(),
                        .alsoMoveOut = now.also_move_out})) {
    case EnclaveAct::None:
      return;
    case EnclaveAct::Unlock:
      if (!acts.offersUnlock) return;
      actions.push_back({.label = Loc("enclave_reopen_unlock"),
                         .run = run([](const EnclaveController& c) { c.unlock(); }),
                         .enabled = now.can_unlock,
                         .busy = now.is_unlocking});
      return;
    case EnclaveAct::Update:
      actions.push_back({.label = Loc("enclave_reopen_update"),
                         .run = run([](const EnclaveController& c) { c.unlock(); }),
                         .enabled = now.can_unlock,
                         .busy = now.is_unlocking});
      return;
    case EnclaveAct::SignIn:
      actions.push_back({.label = Say("enclave_reopen_sign_in", InSentence(compute::CloudName(now.cloud_id))),
                         .run = run([](const EnclaveController& c) { c.signIn(); })});
      return;
    case EnclaveAct::CancelSignIn:
      actions.push_back({.label = Loc("cancel"), .run = run([](const EnclaveController& c) { c.cancelSignIn(); })});
      return;
    case EnclaveAct::Move:
      if (acts.move) actions.push_back({.label = Loc("storage_move_title"), .run = std::move(acts.move)});
      return;
  }
}

}  // namespace

EnclaveController OpenEnclave(const urnet::Sidecar& sidecar, const urnet::Api& api) {
  return sidecar.openStorageEnclaveViewController(api);
}

EnclaveActs ActsOf(EnclaveHolder* holder) {
  if (!holder) return {};
  return {.act = [holder](std::function<void(const EnclaveController&)> action) { holder->Act(std::move(action)); }};
}

void AddEnclave(std::vector<kit::Item>& items, const ScreenContext& context, const EnclaveSnapshot* now,
                EnclaveActs acts) {
  if (!now) return;
  const hstring title = Sentence(now->state_id, *now);
  if (title.empty()) return;
  kit::Attention card{.title = title, .text = Details(*now)};
  AddAct(card.actions, *now, acts);
  if (!now->machine_key.empty()) {
    card.actions.push_back({.label = Loc("cloud_machines_title"),
                            .run = [context, key = now->machine_key] {
                              context.follow(Section::Account, {{"CL10", key}});
                            },
                            .plain = true});
  }
  items.push_back({.key = "enclave", .part = std::move(card)});
}

}  // namespace urnw::sidecar::storage
