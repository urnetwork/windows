// Which sign-in services the sign-in screen (LoginPage) offers, and which of
// them the server switched off for now. The sdk decides all of it
// (sign_in_methods_view_controller.go): the rows are there at once, the server
// is asked once the screen shows, and no row comes, goes or moves while it does.
// The app draws the rows (SsoStack.h, SsoButton.h) and says what to do when a
// service that is off is clicked. Settings' Add sign-in method sheet asks
// nothing: it offers the sdk's default stack, and the server refuses a service
// that is off with words the sheet shows.
//
// UI thread only; its calls return at once, the sdk asks on a thread of its own.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include <urnetwork_sdk.hpp>

#include "SsoStack.h"

namespace urnw {

class SdkHost;

class SignInMethods {
 public:
  SignInMethods() = default;
  ~SignInMethods() { Close(); }
  SignInMethods(const SignInMethods&) = delete;
  SignInMethods& operator=(const SignInMethods&) = delete;

  // The screen is about to show, on the network space in use: Rows() is complete
  // when this returns, with nothing asked. The same space again changes nothing;
  // another one, of a network server that was changed, closes what was open and
  // opens that server's. `changed` is told of every change, on an sdk thread.
  void Follow(SdkHost& sdk, std::function<void()> changed);

  // The screen shows: the sdk asks the server, once for each opening.
  void Start();

  // The rows to draw, in the stack's order. With no controller they are the
  // sdk's default stack, none of them off: the server refuses a service that is.
  std::vector<sso::Row> Rows() const;

  // the server switched the service off: a click on it starts no sign-in
  bool Off(sso::Provider provider) const { return sso::IsOff(Rows(), provider); }

  // The screen is gone.
  void Close();

 private:
  std::uint64_t space_ = 0;
  std::optional<urnet::SignInMethodsViewController> vc_;
  std::optional<urnet::Sub> sub_;
};

}  // namespace urnw
