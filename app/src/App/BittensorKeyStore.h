// The payout key's store on Windows: the sdk's BittensorLocalKeyStore (sdk
// bittensor_local_key_flow.go, apple/BTEASY.md Storage and Porting), and the
// sdk's flow made over it.
//
// One item per network id, in %LOCALAPPDATA% (this user, this machine, never a
// roaming profile), beside the sdk's storage rather than in it, so a sign-out
// leaves it and the key comes back when that network signs in again. The phrase
// is protected with DPAPI for the current user; the address beside it is no
// secret. The file layout is BittensorKeyStoreFormat.h's.
//
// This file holds no decisions: the sdk writes and reads back before it signs,
// and checks a deletion by reading again. Nothing here logs a phrase, an
// address or a note: a failure says only which call failed.
//
// The same store holds the key of the network's Top 200 spot (the sdk's
// SnFleetClaimStore), an item of its own with the phrase's protection. It
// survives a sign-out and a deleted recovery phrase, and goes with the account.
//
// The store is one object for the life of the process, and the sdk reaches it
// through plain functions with no per-flow state, so a goroutine of a flow that
// is already closed can never call into freed memory. The same goes for the
// listeners of the flow and of the two controllers over this store: one
// process-wide hook each (SetBittensorKeyFlowListener, SetTop200ClaimListener,
// SetBittensorConvertListener).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <mutex>
#include <string>

#include "Sdk.h"

namespace urnw {

class BittensorKeyStore {
 public:
  // The one store, for the life of the process.
  static BittensorKeyStore& Shared();

  // The sdk's BittensorLocalKeyStore. Any thread.
  // Adds the network's item; never replaces one. False if one is there or the
  // store refused.
  bool AddKey(std::string const& networkId, std::string const& mnemonic, std::string const& address);
  // The item's phrase: "" with no item, urnet::BittensorLocalKeyStoreUnavailable
  // when the store can't answer.
  std::string KeyPhrase(std::string const& networkId);
  // The item's address, without unprotecting the phrase; "" and unavailable as above.
  std::string KeyAddress(std::string const& networkId);
  // Removes the item. No item is not a refusal.
  bool DeleteKey(std::string const& networkId);
  // The sdk's SnFleetClaimStore, beside KeyPhrase. Any thread. The seed of the
  // network's spot key: "" only when there is certainly none, unavailable for
  // every failure, since "" makes a new key.
  std::string HotkeySeed(std::string const& networkId);
  // True once this seed is in the store and read back; never replaces another.
  bool SaveHotkeySeed(std::string const& networkId, std::string const& seedHex);
  // Removes it, with the account only. No item is not a refusal.
  bool DeleteHotkeySeed(std::string const& networkId);
  // The non-secret notes the sdk keeps by network id; "" for none, and a value
  // of "" removes one. On disk when WriteNote returns. The pending conversion
  // reads as unavailable when the notes can't be read (kNotePendingConvert).
  std::string ReadNote(std::string const& networkId, std::string const& name);
  void WriteNote(std::string const& networkId, std::string const& name, std::string const& value);

 private:
  BittensorKeyStore() = default;
  std::mutex mutex_;
};

// The sdk's flow for `networkId` over the shared store (sdk
// NewBittensorLocalKeyFlow). `api` null makes a flow that only asks, as the
// sign-out and account deletion warnings do: it signs nothing.
urnet::BittensorLocalKeyFlow NewBittensorKeyFlow(urnet::Api const* api, std::string const& networkId);

// The flow's changes reach `listener`, on whichever thread the sdk publishes
// on, until the Sub is closed. One listener for the process: the Earnings page
// sets it with its own marshal to the UI thread (SetBittensorKeyFlowListener),
// and a change from a flow it has already closed only makes it read its
// current one again.
void SetBittensorKeyFlowListener(std::function<void()> listener);
urnet::Sub ListenToBittensorKeyFlow(urnet::BittensorLocalKeyFlow const& flow);

// The sdk's one-tap Top 200 claim over the shared store, on the network space,
// so it runs with no device too (Top200Claim.h keeps the one of the sign-in),
// and its changes, as the flow's above.
urnet::SnFleetClaimViewController NewTop200ClaimController(urnet::NetworkSpace const& space);
void SetTop200ClaimListener(std::function<void()> listener);
urnet::Sub ListenToTop200Claim(urnet::SnFleetClaimViewController const& controller);

// Convert to TAO over the shared store, open while its sheet is
// (BittensorConvertSheet.h), and its changes.
urnet::BittensorConvertViewController NewBittensorConvertController(urnet::NetworkSpace const& space);
void SetBittensorConvertListener(std::function<void()> listener);
urnet::Sub ListenToBittensorConvert(urnet::BittensorConvertViewController const& controller);

// The network has a key on this device whose phrase is not known to be saved
// (sdk NeedsBackup): Sign out and Delete account warn on it. False for none, an
// empty id, or a store that can't answer.
bool BittensorKeyNeedsBackup(std::string const& networkId);

// After an account deletion: the key and the sdk's notes go (sdk ForgetNetwork),
// and the spot's key with them. False if either could not be shown gone.
bool ForgetBittensorKey(std::string const& networkId);

}  // namespace urnw
