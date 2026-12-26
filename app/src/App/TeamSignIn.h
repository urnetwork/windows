// The sign-in through a Team's own identity provider: the sdk's controller with the
// system's browser, and the return of the provider's page (sdk
// team_login_view_controller.go). One for the app's process, since the return can come to
// another window, or to the app started anew: what redeems it is kept until then in a file
// that Windows protects for this user (Paths.h TeamSignInFile), and is gone once it was.
//
// The provider's page opens in the browser alone, never in a view of the app: any Team
// chooses that page. No address, code or token of it is written to the log.
//
// UI thread only, but for TakesOwn.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "SdkHost.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "TeamSignInFlow.h"
#include "urnetwork_sdk.hpp"

namespace urnw {

class TeamSignIn {
 public:
  using Done = std::function<void(AuthResult)>;
  struct Seams {
    // SdkHost::OpenTeamLogin, off the UI thread
    std::function<urnet::TeamLoginViewController()> open;
    // SdkHost::BeginTeamSignIn: the sign-in's epoch, so that a sign-out ends it
    std::function<uint64_t()> begin;
    // SdkHost::FinishSignIn: signs in with a credential, as after any other sign-in
    std::function<void(const std::string& byJwt, uint64_t epoch, Done done)> signIn;
    // SdkHost::RefuseSignIn: one that waited for the link was none any more
    std::function<void(uint64_t epoch, Done done)> refuse;
    // in the system's browser, off the UI thread; false where it didn't open
    std::function<bool(const std::string& url)> browse;
    // what the screen shows changed
    std::function<void()> changed;
    // what came of a sign-in with the Team's credential on this device
    Done ended;
  };

  TeamSignIn(sidecar::Loops loops, Seams seams);
  TeamSignIn(const TeamSignIn&) = delete;
  TeamSignIn& operator=(const TeamSignIn&) = delete;

  // The sign-in screen is there, or it went because somebody is signed in: then nothing
  // of an attempt stays.
  void SetScreen(bool there);
  // Another server: its Api is another, and nothing of the last one's stays.
  void Restart();
  // The app ends. What is kept is for its next start.
  void End();

  // The address was entered, or the person pressed the button.
  void Look(const std::string& email);
  void Open();
  // They left the browser or the link. A sign-in of their own that waits goes on.
  void Leave();
  // The app was opened with `url`, which urnet::isTeamSignInReturnUrl says is a return.
  // `signInScreen`: the screen is there, or comes as nobody is signed in.
  void Return(const std::string& url, bool signInScreen);

  // Any thread. The person signed in to their own account, or made one, on the sign-in
  // screen: true where that is to be linked first, and then `done` hears later. Never for
  // one that came from outside: a code, a link, a switch of networks.
  bool TakesOwn(const std::string& byJwt, uint64_t epoch, const Done& done);

  teamsignin::View view() const { return flow_.view(); }

 private:
  using Controller = urnet::TeamLoginViewController;
  using Snapshot = urnet::TeamLoginSnapshot;
  struct Own {
    std::string byJwt;
    uint64_t epoch = 0;
    Done done;
  };

  void OpenController();
  void Close(bool drops);
  void Hear(const Snapshot* snapshot);
  void OnOwn(Own own);
  void OnTaken(const std::string& byJwt);
  std::optional<Own> TakeOwn();
  // `then` on the UI thread, while this is there.
  sidecar::Post Main() const;

  const sidecar::Loops loops_;
  const Seams seams_;
  teamsignin::Flow flow_;
  bool open_ = false;
  // the sign-in that the button or a return began
  uint64_t epoch_ = 0;
  std::optional<Own> own_;
  // Flow::TakesOwn, for the sdk's threads
  std::atomic<bool> linking_{false};
  const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
  // last: it closes while what it draws still stands
  sidecar::ControllerHolder<Controller, Snapshot> holder_;
};

}  // namespace urnw
