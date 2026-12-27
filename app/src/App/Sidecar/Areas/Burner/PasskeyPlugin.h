// Passkeys in Windows: Windows 11 asks Burner for a passkey in any program and browser, once
// the person turned it on in Windows' own settings (DESIGN.md §15.8). Windows calls the app
// over COM, starts it for that where it isn't running, and signs what it asks. Here the
// request is taken apart and the answer put together, both by webauthn.dll; whether it is
// Windows' own, which passkey it is and what the person is asked are the sdk's
// (SidecarWindowsPasskeys), and the daemon's prompt asks them to unlock this computer.
//
// Only a program with a package identity can be asked, so without the identity package
// (installer/identity) there is nothing of this in the app. While the person has it turned on,
// Windows also has the list of their accounts, without anything secret, kept like the logins;
// it goes when they sign out or turn it off.
//
// One for as long as the app runs. UI thread only; what Windows calls and what waits runs on
// threads of its own. Nothing here logs a site, an account or an id.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>

#include "Sidecar/Areas/Burner/PasskeyPluginRules.h"
#include "Sidecar/Host/SidecarHost.h"

namespace urnw::sidecar::burner {

class PasskeyPlugin {
 public:
  explicit PasskeyPlugin(SidecarHost& host);
  ~PasskeyPlugin();
  PasskeyPlugin(const PasskeyPlugin&) = delete;
  PasskeyPlugin& operator=(const PasskeyPlugin&) = delete;

  // The app's own; null before it is there, once the app ends, and in a program without a
  // package identity.
  static PasskeyPlugin* Current();
  static bool IsPackaged();

  // The host's state or its sidecar changed.
  void OnHost();

  passkeys::Standing standing() const { return standing_; }
  void Look();
  // `changed` runs once it stands otherwise, for the page that is in sight: one that closes
  // takes only its own away.
  void SetOnChanged(const void* page, std::function<void()> changed);
  // Adds Burner to Windows' passkey managers, where it isn't one, and opens the page of
  // Windows' settings where the person switches it on. Only as they press it.
  void TurnOn();

  // What the thread found, on the UI thread.
  void Took(passkeys::Standing standing, bool openSettings);

  struct State;

 private:
  SidecarHost& host_;
  passkeys::Standing standing_ = passkeys::Standing::Unknown;
  const void* page_ = nullptr;
  std::function<void()> changed_;
  // what Windows' calls and the thread share, which may outlive this
  std::shared_ptr<State> state_;
};

}  // namespace urnw::sidecar::burner
