// What the pages of a machine in the person's own cloud offer after a refusal
// (sidecar_cloud_setup_view_controller.go, sidecar_cloud_machines_view_controller.go).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

// Whether an act on a machine was refused for want of a sign-in (SidecarCloudError*): its
// way on is Sign in here, and not the same act again.
inline bool CloudAsksSignIn(std::string_view errorId) {
  return errorId == "CLOUD_SIGN_IN" || errorId == "CLOUD_ACCESS_REMOVED" || errorId == "CLOUD_SIGN_IN_ENDED" ||
         errorId == "CLOUD_OTHER_ACCOUNT";
}
// Whether the refusal says more than that beside the button: that nothing was lost, or that
// the sign-in was to another account.
inline bool CloudSaysWhySignIn(std::string_view errorId) {
  return errorId == "CLOUD_SIGN_IN_ENDED" || errorId == "CLOUD_OTHER_ACCOUNT";
}

// The foot of a machine's making.
struct CloudMakingFoot {
  // the cloud's page is open: it can be left, and nothing else is there
  bool cancels = false;
  // the label of what goes on with it, null for none
  const char* again = nullptr;
  bool deletes = false;
};
inline CloudMakingFoot CloudMakingFootOf(bool signingIn, bool failed, bool canTryAgain, bool signsInFirst) {
  if (signingIn) return {.cancels = true};
  if (!failed) return {};
  return {.again = canTryAgain ? (signsInFirst ? "cloud_step_account" : "try_again") : nullptr, .deletes = true};
}

}  // namespace urnw::sidecar
