// The one-tap Top 200 claim of the signed-in network: the sdk's controller
// (urnet::SnFleetClaimViewController), one for each sign-in, kept while the app
// runs. It renews the spot and signs this device's own binding whether or not a
// window shows, so it belongs to the sign-in and not to a page.
//
// AppController opens it at sign-in and closes it at sign-out. SdkHost hands it
// the session's device as that comes and goes: with none the claim runs on, and
// this device's row waits. Every call returns at once; a change reaches the one
// listener on an sdk thread (SetListener, which marshals).
//
// The store it claims from is BittensorKeyStore.h's. Nothing here logs an
// address, a message or a signature.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <mutex>
#include <optional>
#include <string>

#include "Sdk.h"
#include "Top200ClaimPresentation.h"

namespace urnw {

class Top200Claim {
 public:
  // The one of the process, never destroyed: the sdk may call back at any time.
  static Top200Claim& Shared();

  // A fresh controller on `space`, in place of an earlier one. False if the sdk
  // opened none.
  bool Open(urnet::NetworkSpace const& space);
  void Close();
  bool IsOpen();

  // The session's device, from when it is made until just before it closes:
  // `device` must stay valid until ClearDevice.
  void SetDevice(urnet::Device const& device);
  void ClearDevice();

  // Runs on an sdk thread, or inside a call here. Null for none.
  void SetListener(std::function<void()> listener);

  // Nothing while signed out.
  std::optional<top200claim::Snapshot> Snapshot();

  // What shows the claim: the Top 200 screen, and the Earnings tile that offers
  // or shows one. The sdk reads the claim for either.
  enum class Viewer { Screen, Tile };
  void SetShowing(Viewer viewer, bool showing);

  void CheckNow();
  void Tap();
  void SubmitWalletSignature(std::string const& signature);
  void Leave();
  void Rejoin();

 private:
  Top200Claim() = default;
  // Both with mutex_ held. RunLocked runs `call` on the controller, if one is
  // open; `what` names it in the log.
  void CloseLocked();
  template <class Call>
  void RunLocked(const char* what, Call&& call);

  std::mutex mutex_;
  std::optional<urnet::SnFleetClaimViewController> controller_;
  std::optional<urnet::Sub> sub_;
  urnet::Device const* device_ = nullptr;  // SdkHost's, set and cleared by it
  bool screenShowing_ = false;
  bool tileShowing_ = false;
};

}  // namespace urnw
