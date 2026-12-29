// What the line about the network's storage in an enclave in the person's own cloud says, and
// the one button that it has (owner decision 1620): its cloud restarts such a computer by
// itself, and its disk stays locked until a device of the Owner's opens it. The sdk decides
// the state (sidecar_storage_enclave_view_controller.go); these are its words by their keys.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// What a sentence names: a cloud, and a day.
enum class EnclaveNames { Nothing, Cloud, CloudAndDay };

struct EnclaveLineWords {
  std::string_view id;
  const char* word;
  EnclaveNames names = EnclaveNames::Cloud;
};

// Every state that says something.
inline constexpr EnclaveLineWords kEnclaveLineWords[] = {
    {"locked", "enclave_reopen_locked"},
    {"locked_elsewhere", "enclave_reopen_locked_elsewhere", EnclaveNames::Nothing},
    {"opening", "enclave_reopen_opening"},
    {"ready", "enclave_reopen_ready"},
    {"silent", "enclave_reopen_silent"},
    {"ending", "enclave_reopen_ending", EnclaveNames::CloudAndDay},
    {"move_out", "enclave_reopen_move_out", EnclaveNames::CloudAndDay},
    {"ended", "enclave_reopen_ended", EnclaveNames::CloudAndDay},
};

constexpr const EnclaveLineWords* EnclaveLineWordsOf(std::string_view id) {
  for (const EnclaveLineWords& words : kEnclaveLineWords) {
    if (words.id == id) return &words;
  }
  return nullptr;
}

// Why the last try didn't open it; null for one that the cloud's pages have words for.
struct EnclaveErrorWords {
  std::string_view id;
  const char* word;
};
inline constexpr EnclaveErrorWords kEnclaveErrorWords[] = {
    {"enclave_store_older", "enclave_reopen_error_older"},
    {"enclave_store_other", "enclave_reopen_error_other"},
    {"enclave_store_signer", "enclave_reopen_error_signer"},
    {"enclave_store_moved", "enclave_reopen_error_moved"},
    {"enclave_store_done", "enclave_reopen_error_again"},
    {"enclave_store_late", "enclave_reopen_error_again"},
    {"CLOUD_EVIDENCE", "enclave_reopen_error_evidence"},
};

constexpr const char* EnclaveErrorWordOf(std::string_view id) {
  for (const EnclaveErrorWords& words : kEnclaveErrorWords) {
    if (words.id == id) return words.word;
  }
  return nullptr;
}

enum class EnclaveAct { None, Unlock, Update, SignIn, CancelSignIn, Move };

struct EnclaveStanding {
  std::string_view stateId;
  bool canUnlock = false;
  // the press is on its way, or waits for the person at this computer
  bool isUnlocking = false;
  bool needsSignIn = false;
  // the person's own browser has the cloud's page
  bool isSigningIn = false;
  // that it has to be moved out stands under the state's own line too
  bool alsoMoveOut = false;
};

// The one button of the line.
constexpr EnclaveAct EnclaveActOf(const EnclaveStanding& now) {
  if (now.stateId.empty()) return EnclaveAct::None;
  if (now.isSigningIn) return EnclaveAct::CancelSignIn;
  if (now.needsSignIn) return EnclaveAct::SignIn;
  if (now.canUnlock || now.isUnlocking) return now.stateId == "ending" ? EnclaveAct::Update : EnclaveAct::Unlock;
  return now.stateId == "move_out" || now.alsoMoveOut ? EnclaveAct::Move : EnclaveAct::None;
}

}  // namespace urnw::sidecar
