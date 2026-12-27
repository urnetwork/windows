// The sign-ins at other companies that go with the account, in the question before it is
// deleted: they are ended first, while this computer still can (DESIGN.md 7.5). One that
// its company did not end is named, and the deletion waits until the person tries again
// or goes on without it. Nothing stands here where the Sidecar isn't open.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>

#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar {
class SidecarHost;
}

namespace urnw::sidecar::account {

class AccountSignInsPart : public std::enable_shared_from_this<AccountSignInsPart> {
 public:
  // `changed`: whether the deletion may be asked for is another answer now. `deleteAnyway`:
  // the person goes on without those that still stand.
  static std::shared_ptr<AccountSignInsPart> Make(const SidecarHost& host, std::function<void()> changed,
                                                  std::function<void()> deleteAnyway);
  kit::FrameworkElement root() const;
  // Whether the question's button works, as far as these go.
  bool CanDelete() const;
  // The rest of the question is answered, so that Delete anyway can be pressed too.
  void SetArmed(bool armed);
  // Ends them, and says once whether the account may be deleted now. Nothing is deleted
  // without that answer, and it doesn't come once this is gone.
  void End(bool anyway, std::function<void(bool mayDelete)> then);

 private:
  using Controller = urnet::SidecarAccountSignInsViewController;
  using Snapshot = urnet::SidecarAccountSignInsSnapshot;

  AccountSignInsPart(const Loops& loops, std::function<void()> changed, std::function<void()> deleteAnyway);
  void Draw();

  const Post main_;
  const std::function<void()> changed_;
  const std::function<void()> deleteAnyway_;
  const std::shared_ptr<kit::Column> column_;
  // a Sidecar is open, which may hold some
  bool reads_ = false;
  // and closed since: nobody can say what stands, or end it
  bool gone_ = false;
  bool armed_ = false;
  // last, so it closes before what it draws on
  ControllerHolder<Controller, Snapshot> holder_;
};

}  // namespace urnw::sidecar::account
