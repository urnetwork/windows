// What the pages for lost keys and for the way back to an old device both say of a try
// with a recovery code or a pass.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <cstdint>
#include <string_view>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotWords.h"

namespace urnw::sidecar::account {

// Why what was typed opened nothing.
inline kit::hstring KeyOpenErrorWords(std::string_view id, int64_t wordPosition) {
  using pages::Loc;
  if (id.empty()) return {};
  if (0 < wordPosition) return Say("recovery_code_word", wordPosition);
  if (id == urnet::SidecarCodeRecoveryWords) return Loc("recovery_code_length");
  if (id == urnet::SidecarCodeRecoveryChecksum) return Loc("recovery_code_checksum");
  if (id == urnet::SidecarCodeRecoveryUnlockWrongCode) return Loc("recovery_code_wrong");
  if (id == urnet::SidecarCodeLostKeysWrongPass || id == urnet::SidecarCodeTakeBackWrongPass) {
    return Loc("take_back_wrong_pass");
  }
  if (id == urnet::SidecarErrorOtherMember) return Loc("sidecar_state_other_sign_in");
  return Loc("lost_keys_open_failed");
}

// After too many tries nothing is tried for a while, not the right one either. "" for no wait.
inline kit::hstring KeyWaitWords(int64_t retryAfterSeconds) {
  if (retryAfterSeconds == 0) return {};
  const int64_t at = std::chrono::duration_cast<std::chrono::milliseconds>(
                         (std::chrono::system_clock::now() + std::chrono::seconds(retryAfterSeconds)).time_since_epoch())
                         .count();
  return Say("recovery_code_too_many", InSentence(bot::ClockText(at)));
}

}  // namespace urnw::sidecar::account
