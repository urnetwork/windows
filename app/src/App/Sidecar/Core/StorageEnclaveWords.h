// What the line of a storage in an enclave of the person's own says while that enclave is
// locked, doesn't answer or has to be left by a day (sidecar_storage_enclave_view_controller.go).
// Which of it is so, and what may be pressed, is the sdk's to say.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// What a line's words name: nothing, the cloud, or the cloud and the last day.
enum class EnclaveNames { Nothing, Cloud, CloudAndDay };
struct StorageEnclaveLine {
  // null: there is nothing to say
  const char* key = nullptr;
  EnclaveNames names = EnclaveNames::Cloud;
};

inline constexpr const char* kStorageEnclaveMoveOut = "enclave_reopen_move_out";

constexpr StorageEnclaveLine StorageEnclaveLineOf(std::string_view state) {
  if (state == "locked") return {"enclave_reopen_locked"};
  if (state == "locked_elsewhere") return {"enclave_reopen_locked_elsewhere", EnclaveNames::Nothing};
  if (state == "opening") return {"enclave_reopen_opening"};
  if (state == "ready") return {"enclave_reopen_ready"};
  if (state == "silent") return {"enclave_reopen_silent"};
  if (state == "ending") return {"enclave_reopen_ending", EnclaveNames::CloudAndDay};
  if (state == "move_out") return {kStorageEnclaveMoveOut, EnclaveNames::CloudAndDay};
  if (state == "ended") return {"enclave_reopen_ended", EnclaveNames::CloudAndDay};
  return {};
}

// Why the last try didn't open it. Null for one that isn't of the storage: the machines' page
// has the words for those.
constexpr const char* StorageEnclaveErrorKey(std::string_view error) {
  if (error == "enclave_store_older") return "enclave_reopen_error_older";
  if (error == "enclave_store_other") return "enclave_reopen_error_other";
  if (error == "enclave_store_signer") return "enclave_reopen_error_signer";
  if (error == "enclave_store_moved") return "enclave_reopen_error_moved";
  if (error == "enclave_store_done" || error == "enclave_store_late") return "enclave_reopen_error_again";
  if (error == "CLOUD_OTHER_HOLDER") return "storage_other_holder_kept";
  if (error == "CLOUD_EVIDENCE") return "enclave_reopen_error_evidence";
  return nullptr;
}

}  // namespace urnw::sidecar
