// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "SignInMethods.h"

#include <exception>
#include <utility>

#include "Log.h"
#include "SdkHost.h"

namespace urnw {

void SignInMethods::Follow(SdkHost& sdk, std::function<void()> changed) {
  if (!sdk.spaceReady() || sdk.space().handle() == space_) return;
  Close();
  // whatever comes of it: a controller that did not open is not tried on every
  // push, and the default stack shows
  space_ = sdk.space().handle();
  try {
    urnet::SignInMethodsViewController vc =
        sdk.space().openSignInMethodsViewController(sso::BuildMethods());
    if (!vc) {
      LogWarn("sign-in methods: the sdk opened no controller");
      return;
    }
    sub_.emplace(vc.addSignInMethodsListener(
        [changed = std::move(changed)](std::optional<urnet::SignInMethodsSnapshot>) { changed(); }));
    vc_.emplace(std::move(vc));
  } catch (const std::exception& e) {
    LogWarn("sign-in methods: opening the controller failed: {}", e.what());
  }
}

void SignInMethods::Start() {
  if (!vc_) return;
  try {
    vc_->start();
  } catch (const std::exception& e) {
    LogWarn("sign-in methods: the server was not asked: {}", e.what());
  }
}

std::vector<sso::Row> SignInMethods::Rows() const {
  if (vc_) {
    try {
      const std::optional<urnet::SignInMethodsSnapshot> snapshot = vc_->getSnapshot();
      if (snapshot && snapshot->Rows) return sso::StackRows(*snapshot->Rows);
    } catch (const std::exception& e) {
      LogWarn("sign-in methods: the rows did not read: {}", e.what());
    }
  }
  std::vector<sso::Row> rows;
  for (sso::Provider provider : SdkHost::SignInStack()) rows.push_back({provider, false});
  return rows;
}

void SignInMethods::Close() {
  sub_.reset();
  space_ = 0;
  if (!vc_) return;
  try {
    vc_->close();
  } catch (const std::exception& e) {
    LogWarn("sign-in methods: closing the controller failed: {}", e.what());
  }
  vc_.reset();
}

}  // namespace urnw
